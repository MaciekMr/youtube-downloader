#pragma once

#include <string>
#include <vector>

namespace http {

struct UrlHostPath {
    std::string host = "www.youtube.com";
    int port = 443;
    std::string path = "/";
};

// Split an absolute http(s) URL into host, port and request path.
// The sync client sends the request target verbatim, so absolute URLs
// (e.g. googlevideo.com stream links) must be resolved against their own host.
bool split_absolute_url(const std::string& url, UrlHostPath& out);

struct Header {
    std::string name;
    std::string value;
};

struct Request {
    std::string host = "www.youtube.com";
    int port = 443;
    std::string method = "GET";
    std::string target = "/";
    std::string body;
    std::vector<Header> headers;
    bool follow_location = true;
    int connect_timeout_seconds = 15;
    int read_timeout_seconds = 30;
    // 200 by default; extra codes are accepted when present (e.g. 206 for streams).
    std::vector<int> accepted_status = {200};
};

struct Response {
    int status = 0;
    std::string body;
    std::string headers; // raw response headers, "Name: value" per line (for diagnostics)
};

// Synchronous HTTPS GET/POST over Boost.Beast + Boost.Asio with OpenSSL.
// Follows 301/302/303/307/308 redirects (max 10) when request.follow_location
// is set and sends Connection: close. Throws std::runtime_error on timeouts
// and unaccepted HTTP statuses, boost::system::system_error on I/O errors.
// NOTE: server certificates are currently NOT verified.
Response https_request(const Request& request);

} // namespace http
