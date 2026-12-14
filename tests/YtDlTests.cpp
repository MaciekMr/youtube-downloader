// Offline unit tests for the pieces of the "direct" mode (no network needed).
#include "AudioFormatSelector.hpp"
#include "PlayerResponseParser.hpp"
#include "UrlUtils.hpp"
#include "http/HttpClient.hpp"
#include "util/Shell.hpp"
#include "util/Text.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

int failures = 0;

#define CHECK(expr)                                                                 \
    do {                                                                            \
        if (!(expr)) {                                                              \
            ++failures;                                                             \
            std::cerr << __FILE__ << ':' << __LINE__ << ": CHECK failed: " #expr "\n"; \
        }                                                                           \
    } while (false)

template <typename Fn>
bool throws(Fn&& fn) {
    try {
        fn();
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

void test_url_utils() {
    CHECK(ytdl::url::decode("a%20b+c%2F") == "a b c/");
    CHECK(ytdl::url::decode("100%") == "100%");   // incomplete escape is kept verbatim
    CHECK(ytdl::url::decode("%zz") == "%zz");

    const auto params = ytdl::url::parse_query("k=v&x=a%26b&empty=");
    CHECK(params.at("k") == "v");
    CHECK(params.at("x") == "a&b");
    CHECK(params.at("empty").empty());

    // The embedded stream URL keeps its own '&' separated parameters.
    CHECK(ytdl::url::stream_url_from_cipher(
              "s=SIG&sp=sig&url=https%3A%2F%2Fexample.com%2Fv%3Fa%3D1%26b%3D2")
          == "https://example.com/v?a=1&b=2&sig=SIG");
    CHECK(ytdl::url::stream_url_from_cipher("url=https%3A%2F%2Fexample.com%2Fv") == "https://example.com/v");
    CHECK(throws([] { ytdl::url::stream_url_from_cipher("s=only"); }));

    // A decipher callback transforms the signature; throwing decipher falls back to raw.
    CHECK(ytdl::url::stream_url_from_cipher(
              "s=SIG&url=https%3A%2F%2Fexample.com%2Fv",
              [](const std::string& sig) { return sig + "_D"; })
          == "https://example.com/v?sig=SIG_D");
    CHECK(ytdl::url::stream_url_from_cipher(
              "s=SIG&url=https%3A%2F%2Fexample.com%2Fv",
              [](const std::string&) -> std::string { throw std::runtime_error("boom"); })
          == "https://example.com/v?sig=SIG");
    // `sp` (signature parameter) is not passed through the decipher.
    CHECK(ytdl::url::stream_url_from_cipher(
              "sp=sig&s=SIG&url=https%3A%2F%2Fexample.com%2Fv",
              [](const std::string& sig) { return sig + "_D"; })
          == "https://example.com/v?sig=SIG");
}

void test_json_extraction() {
    const std::string html =
        R"(<script>var ytInitialPlayerResponse = {"a":{"b":"}\"{"},"c":1};var other = {};</script>)";
    CHECK(ytdl::PlayerResponseParser::extract_json_object(html, "ytInitialPlayerResponse")
          == R"({"a":{"b":"}\"{"},"c":1})");
    CHECK(throws([] { ytdl::PlayerResponseParser::extract_json_object("<html>", "ytInitialPlayerResponse"); }));
    CHECK(throws([] { ytdl::PlayerResponseParser::extract_json_object("ytInitialPlayerResponse = {\"a\":", "ytInitialPlayerResponse"); }));
}

void test_video_info() {
    const auto info = ytdl::PlayerResponseParser::parse_video_info(
        R"({"videoDetails":{"videoId":"dQw4w9WgXcQ","title":"T","author":"A","channelId":"C","lengthSeconds":"212"}})");
    CHECK(info.id == "dQw4w9WgXcQ");
    CHECK(info.title == "T");
    CHECK(info.author == "A");
    CHECK(info.authorId == "C");
    CHECK(info.lengthSeconds == 212);

    CHECK(throws([] { ytdl::PlayerResponseParser::parse_video_info("{}"); }));
    CHECK(throws([] { ytdl::PlayerResponseParser::parse_video_info("not json"); }));
}

void test_format_selection() {
    const std::string player = R"({"streamingData":{"adaptiveFormats":[
        {"itag":251,"mimeType":"audio/webm; codecs=\"opus\"","bitrate":50000,"url":"https://a.example/low"},
        {"itag":140,"mimeType":"audio/mp4; codecs=\"mp4a.40.2\"","bitrate":"130000","url":"https://a.example/best"},
        {"itag":137,"mimeType":"video/mp4","bitrate":9999999,"url":"https://a.example/video"},
        {"itag":139,"mimeType":"audio/mp4","bitrate":999999}
    ]}})";
    const auto best = ytdl::AudioFormatSelector::select_best(player);
    CHECK(best.url == "https://a.example/best");
    CHECK(best.itag == "140");
    CHECK(best.bitrate == 130000);
    CHECK(best.ext == "m4a");

    // SABR-only response: formats exist but none carries a URL.
    CHECK(throws([] {
        ytdl::AudioFormatSelector::select_best(
            R"({"streamingData":{"adaptiveFormats":[{"itag":1,"mimeType":"audio/webm","bitrate":1}]}})");
    }));
    CHECK(throws([] { ytdl::AudioFormatSelector::select_best("{}"); }));

    // Cipher-only format with a decipher callback resolves through it.
    const std::string cipher_player = R"({"streamingData":{"adaptiveFormats":[
        {"itag":251,"mimeType":"audio/webm","bitrate":50000,"signatureCipher":
            "s=SIG&sp=sig&url=https%3A%2F%2Fexample.com%2Fc"}
    ]}})";
    const auto deciphered = ytdl::AudioFormatSelector::select_best(
        cipher_player, [](const std::string& sig) { return sig + "_D"; });
    CHECK(deciphered.url == "https://example.com/c?sig=SIG_D");
}

void test_text_utils() {
    CHECK(ytdl::util::extract_video_id("https://youtu.be/dQw4w9WgXcQ") == "dQw4w9WgXcQ");
    CHECK(ytdl::util::extract_video_id("https://www.youtube.com/watch?v=dQw4w9WgXcQ&list=x") == "dQw4w9WgXcQ");
    CHECK(ytdl::util::extract_video_id("https://www.youtube.com/shorts/dQw4w9WgXcQ") == "dQw4w9WgXcQ");
    CHECK(throws([] { ytdl::util::extract_video_id("https://example.com/"); }));

    CHECK(ytdl::util::sanitize_filename("A/B:C") == "A_B_C");
    CHECK(ytdl::util::sanitize_filename("name. ") == "name");
    CHECK(ytdl::util::sanitize_filename("...") == "track");

    CHECK(ytdl::util::normalize_bitrate("192") == "192k");
    CHECK(ytdl::util::normalize_bitrate("192k") == "192k");
    CHECK(ytdl::util::normalize_bitrate("").empty());

    CHECK(ytdl::util::shell_quote("a\"b") == "\"a\\\"b\"");
}

void test_split_absolute_url() {
    http::UrlHostPath parts;
    CHECK(http::split_absolute_url("https://rr1.googlevideo.com/videoplayback?x=1", parts));
    CHECK(parts.host == "rr1.googlevideo.com");
    CHECK(parts.port == 443);
    CHECK(parts.path == "/videoplayback?x=1");

    CHECK(http::split_absolute_url("http://localhost:8080", parts));
    CHECK(parts.host == "localhost");
    CHECK(parts.port == 8080);
    CHECK(parts.path == "/");

    CHECK(!http::split_absolute_url("/relative/path", parts));
}

} // namespace

int main() {
    test_url_utils();
    test_json_extraction();
    test_video_info();
    test_format_selection();
    test_text_utils();
    test_split_absolute_url();

    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "Wszystkie testy przeszly.\n";
    return 0;
}
