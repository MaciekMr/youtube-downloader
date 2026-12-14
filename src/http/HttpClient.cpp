#include "HttpClient.hpp"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>

#include <openssl/ssl.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <regex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace http {

bool split_absolute_url(const std::string& url, UrlHostPath& out) {
    static const std::regex re(R"(^(https?)://([^/?#\s]+)([/?#].*)?$)");
    std::smatch match;
    if (!std::regex_match(url, match, re)) return false;

    const std::string scheme = match[1].str();
    const std::string host_port = match[2].str();
    out.path = match[3].matched ? match[3].str() : "/";
    out.port = (scheme == "https") ? 443 : 80;

    // Ignore a colon inside a bracketed IPv6 literal
    size_t colon = std::string::npos;
    for (size_t i = host_port.size(); i-- > 0;) {
        if (host_port[i] == ':') { colon = i; break; }
        if (host_port[i] == ']') { colon = std::string::npos; break; }
    }
    if (colon != std::string::npos) {
        out.host = host_port.substr(0, colon);
        try {
            out.port = std::stoi(host_port.substr(colon + 1));
        } catch (...) {
            return false;
        }
    } else {
        out.host = host_port;
    }
    if (out.host.empty()) return false;
    return true;
}

namespace {

namespace beast = boost::beast;
namespace asio = boost::asio;
namespace asio_ssl = boost::asio::ssl;
namespace beast_http = boost::beast::http;
using tcp = asio::ip::tcp;
using ssl_stream = asio_ssl::stream<tcp::socket>;

// A watchdog io_context + thread that closes the socket after a deadline,
// so blocking sync connect/read/write calls cannot hang forever.
class Watchdog {
public:
    Watchdog(ssl_stream& stream, std::chrono::seconds deadline)
        : stream_(stream), timer_(ioc_) {
        timer_.expires_after(deadline);
        timer_.async_wait([this](const boost::system::error_code& ec) {
            if (ec) return; // cancelled - the operation finished in time
            expired_ = true;
            // shutdown() reliably wakes a thread blocked in a sync read/connect;
            // close() alone does not on every platform.
            boost::system::error_code ignored;
            stream_.lowest_layer().shutdown(tcp::socket::shutdown_both, ignored);
            stream_.lowest_layer().close(ignored);
        });
        thread_ = std::thread([this] { ioc_.run(); });
    }

    ~Watchdog() {
        asio::post(ioc_, [this] { timer_.cancel(); });
        thread_.join();
    }

    Watchdog(const Watchdog&) = delete;
    Watchdog& operator=(const Watchdog&) = delete;

    bool expired() const { return expired_; }

private:
    ssl_stream& stream_;
    asio::io_context ioc_;   // must be declared before timer_
    asio::steady_timer timer_;
    std::atomic<bool> expired_{false};
    std::thread thread_;
};

asio_ssl::context& shared_ssl_context() {
    static asio_ssl::context ctx(asio_ssl::context::tls_client);
    return ctx;
}

// Resolve a Location header (absolute URL, protocol-relative, or absolute-path)
// into host/port/target.
bool resolve_location(const std::string& location,
                      const std::string& base_host,
                      int base_port,
                      UrlHostPath& out) {
    if (location.rfind("//", 0) == 0) {
        UrlHostPath protocol_relative;
        if (split_absolute_url("https:" + location, protocol_relative)) {
            out = protocol_relative;
            return true;
        }
        return false;
    }
    if (location.find("://") != std::string::npos) {
        return split_absolute_url(location, out);
    }
    if (!location.empty() && location[0] == '/') {
        out.host = base_host;
        out.port = base_port;
        out.path = location;
        return true;
    }
    return false; // relative path - not supported by these servers
}

bool is_redirect(int status) {
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

std::string lower(std::string value) {
    for (char& c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}

struct RawResponse {
    int status = 0;
    std::string body;
    std::string location;
    std::string headers;
};

// Perform a single request/response exchange on an already connected stream.
RawResponse perform_request(ssl_stream& stream, const Request& request) {
    beast_http::request<beast_http::string_body> req;
    req.method_string(request.method);
    req.target(request.target);
    req.version(11);
    req.set(beast_http::field::host,
            request.port == 443 ? request.host : request.host + ":" + std::to_string(request.port));
    req.set(beast_http::field::connection, "close");
    for (const Header& header : request.headers) {
        req.set(header.name, header.value);
    }
    req.body() = request.body;
    req.prepare_payload();

    Watchdog watchdog(stream, std::chrono::seconds(request.read_timeout_seconds));
    try {
        beast_http::write(stream, req);

        beast::flat_buffer read_buffer;
        beast_http::response_parser<beast_http::string_body> parser;
        parser.header_limit(1024 * 1024); // YouTube sends far more than Beast's default 8 KB of headers (cookies)
        parser.body_limit((std::numeric_limits<std::uint64_t>::max)()); // audio streams exceed Beast's default limit

        boost::system::error_code ec;
        beast_http::read(stream, read_buffer, parser, ec);
        // Servers that close the TLS connection without close_notify while
        // sending a body "until EOF" end up here; put_eof() decides whether
        // the message is actually complete.
        if (ec == asio_ssl::error::stream_truncated) parser.put_eof(ec);
        if (watchdog.expired()) throw boost::system::system_error(ec ? ec : boost::asio::error::timed_out);
        if (ec) throw boost::system::system_error(ec);

        auto res = parser.release();
        RawResponse raw;
        raw.status = static_cast<int>(res.result_int());
        raw.body = std::move(res.body());
        for (const auto& field : res) {
            raw.headers += std::string(field.name_string()) + ": " + std::string(field.value()) + "\n";
        }
        const auto loc = res.find(beast_http::field::location);
        if (loc != res.end()) raw.location = std::string(loc->value());
        return raw;
    } catch (const boost::system::system_error&) {
        if (watchdog.expired()) {
            throw std::runtime_error("Przekroczono limit czasu odpowiedzi serwera " + request.host);
        }
        throw;
    }
}

} // namespace

Response https_request(const Request& request) {
    Request current = request;

    for (int redirects = 0; ; ++redirects) {
        asio::io_context ioc;
        tcp::resolver resolver(ioc);
        const auto endpoints = resolver.resolve(current.host, std::to_string(current.port));

        ssl_stream stream(ioc, shared_ssl_context());

        // SNI so googlevideo.com & co. serve the right certificate
        SSL_set_tlsext_host_name(stream.native_handle(), current.host.c_str());

        {
            Watchdog watchdog(stream, std::chrono::seconds(current.connect_timeout_seconds));
            try {
                asio::connect(stream.next_layer(), endpoints);
                stream.handshake(asio_ssl::stream_base::client);
            } catch (const boost::system::system_error&) {
                if (watchdog.expired()) {
                    throw std::runtime_error("Przekroczono limit czasu laczenia z " + current.host);
                }
                throw;
            }
        }

        RawResponse raw = perform_request(stream, current);

        // Redirect handling
        if (request.follow_location && redirects < 10 && is_redirect(raw.status) && !raw.location.empty()) {
            UrlHostPath next;
            if (resolve_location(raw.location, current.host, current.port, next)) {
                current.host = std::move(next.host);
                current.port = next.port;
                current.target = std::move(next.path);

                // 303 (and 301/302 after POST) turn the follow-up into a GET without body.
                if (raw.status == 303 ||
                    ((raw.status == 301 || raw.status == 302) && current.method == "POST")) {
                    current.method = "GET";
                    current.body.clear();
                    current.headers.erase(
                        std::remove_if(current.headers.begin(), current.headers.end(),
                            [](const Header& h) {
                                const std::string n = lower(h.name);
                                return n == "content-type" || n == "content-length";
                            }),
                        current.headers.end());
                }
                continue;
            }
        }

        // Check accepted status
        const bool ok = std::find(request.accepted_status.begin(), request.accepted_status.end(),
                                  raw.status) != request.accepted_status.end();
        if (!ok) {
            std::cout << "Debug: HTTP " << raw.status << " naglowki:\n" << raw.headers.substr(0, 1500)
                      << "Debug: body:\n" << raw.body.substr(0, 800) << "\n";
            throw std::runtime_error("HTTP " + std::to_string(raw.status));
        }
        return {raw.status, std::move(raw.body), std::move(raw.headers)};
    }
}

} // namespace http
