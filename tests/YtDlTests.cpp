// Offline unit tests for the pieces of the "direct" mode (no network needed).
#include "AudioFormatSelector.hpp"
#include "ChallengeSolver.hpp"
#include "PlayerJsLocator.hpp"
#include "PlayerResponseParser.hpp"
#include "StreamUrlResolver.hpp"
#include "UrlUtils.hpp"
#include "http/HttpClient.hpp"
#include "js/JsEngine.hpp"
#include "util/Shell.hpp"
#include "util/Text.hpp"

#include <chrono>
#include <filesystem>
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

    // The embedded stream URL keeps its own '&' separated parameters, the
    // signature stays encrypted (it is solved later with the player script).
    const auto cipher = ytdl::url::parse_cipher(
        "s=SIG&sp=sig&url=https%3A%2F%2Fexample.com%2Fv%3Fa%3D1%26b%3D2");
    CHECK(cipher.url == "https://example.com/v?a=1&b=2");
    CHECK(cipher.signature == "SIG");
    CHECK(cipher.signature_param == "sig");

    const auto plain = ytdl::url::parse_cipher("url=https%3A%2F%2Fexample.com%2Fv");
    CHECK(plain.url == "https://example.com/v");
    CHECK(plain.signature.empty());
    CHECK(plain.signature_param == "signature");
    CHECK(throws([] { ytdl::url::parse_cipher("s=only"); }));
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

    // signatureCipher: the URL comes out clean, the signature stays separate
    const auto ciphered = ytdl::AudioFormatSelector::select_best(
        R"({"streamingData":{"adaptiveFormats":[{"itag":251,"mimeType":"audio/webm","bitrate":1,)"
        R"("signatureCipher":"s=ABC&sp=sig&url=https%3A%2F%2Fa.example%2Fv%3Fn%3Dxyz"}]}})");
    CHECK(ciphered.url == "https://a.example/v?n=xyz");
    CHECK(ciphered.signature == "ABC");
    CHECK(ciphered.signatureParam == "sig");

    // SABR-only response: formats exist but none carries a URL.
    CHECK(throws([] {
        ytdl::AudioFormatSelector::select_best(
            R"({"streamingData":{"adaptiveFormats":[{"itag":1,"mimeType":"audio/webm","bitrate":1}]}})");
    }));
    CHECK(throws([] { ytdl::AudioFormatSelector::select_best("{}"); }));

    const std::string video_player = R"({"streamingData":{"adaptiveFormats":[
        {"itag":249,"mimeType":"audio/webm; codecs=\"opus\"","bitrate":50000,"url":"https://a.example/audio"},
        {"itag":230,"mimeType":"video/webm; codecs=\"vp9\"","bitrate":800000,"width":640,"height":360,"url":"https://a.example/360"},
        {"itag":232,"mimeType":"video/webm; codecs=\"vp9\"","bitrate":2200000,"width":1280,"height":720,"url":"https://a.example/720"},
        {"itag":401,"mimeType":"video/mp4; codecs=\"av01.0.12M.08\"","bitrate":4500000,"width":1920,"height":1080,"url":"https://a.example/1080"}
    ]}})";
    const auto best_video = ytdl::AudioFormatSelector::select_best_video(video_player);
    CHECK(best_video.itag == "401");
    CHECK(best_video.height == 1080);
    CHECK(!best_video.has_audio);
    CHECK(ytdl::AudioFormatSelector::select_best_video(video_player, 720).height == 720);
    CHECK(ytdl::AudioFormatSelector::select_best_video(video_player, 480).height == 360);
    CHECK(ytdl::AudioFormatSelector::select_best_video(video_player, 240).height == 360);
    const auto muxed_video = ytdl::AudioFormatSelector::select_best_video(
        R"({"streamingData":{"formats":[{"itag":18,"mimeType":"video/mp4; codecs=\"avc1.42001E, mp4a.40.2\"","bitrate":500000,"width":640,"height":360,"url":"https://a.example/muxed"}]}})");
    CHECK(muxed_video.has_audio);
    CHECK(throws([] { ytdl::AudioFormatSelector::select_best_video(
        R"({"streamingData":{"adaptiveFormats":[{"mimeType":"audio/webm","url":"https://a.example/audio"}]}})"); }));
}

void test_player_js_locator() {
    using ytdl::PlayerJsLocator;
    const std::string html =
        R"(<script>ytcfg.set({"VISITOR_DATA":"CgtWaXNpdG9y","other":1});)"
        R"(var x={"jsUrl":"\/s\/player\/abcdef12\/player_ias.vflset\/en_US\/base.js"};</script>)";
    CHECK(PlayerJsLocator::find_player_path(html) == "/s/player/abcdef12/player_ias.vflset/en_US/base.js");
    CHECK(PlayerJsLocator::extract_visitor_data(html) == "CgtWaXNpdG9y");
    CHECK(PlayerJsLocator::find_player_path("<html></html>").empty());

    // ytcfg strings are JS-escaped: \x3d, \u003d, \/ and \" must be decoded
    CHECK(PlayerJsLocator::extract_visitor_data(R"({"VISITOR_DATA":"CgtB\x3d\x3d"})") == "CgtB==");
    CHECK(PlayerJsLocator::extract_visitor_data(R"({"VISITOR_DATA":"a\u003db\/c"})") == "a=b/c");
    CHECK(PlayerJsLocator::extract_visitor_data(R"({"visitorData":"fallback"})") == "fallback");
    CHECK(PlayerJsLocator::extract_visitor_data("<html></html>").empty());
    CHECK(PlayerJsLocator::find_player_path(R"({"jsUrl":"/not/a/player.js"})").empty());

    CHECK(PlayerJsLocator::tv_player_path("/s/player/abcdef12/player_ias.vflset/en_US/base.js")
          == "/s/player/abcdef12/player_ias_tcl.vflset/en_US/base.js");
    CHECK(PlayerJsLocator::tv_player_path("/s/player/75013312/player_ias.vflset/en_US/base.js")
          == "/s/player/75013312/tv-player-ias-tcl.vflset/tv-player-ias-tcl.js");
    CHECK(PlayerJsLocator::tv_player_path("/nothing").empty());

    CHECK(PlayerJsLocator::extract_signature_timestamp("a={signatureTimestamp:20512,b:1}") == "20512");
    CHECK(PlayerJsLocator::extract_signature_timestamp("x={sts : 750133120012}") .empty());   // too long
    CHECK(PlayerJsLocator::extract_signature_timestamp("var ssts=12345; q={sts:20999}") == "20999");
    CHECK(PlayerJsLocator::extract_signature_timestamp("nothing here").empty());
}

void test_stream_url_resolver() {
    using ytdl::StreamUrlResolver;

    ytdl::AudioFormat plain;
    plain.url = "https://v.example/videoplayback?itag=251&n=abc_DEF&c=TVHTML5";
    CHECK(StreamUrlResolver::n_parameter(plain.url) == "abc_DEF");
    CHECK(StreamUrlResolver::n_parameter("https://v.example/videoplayback?itag=251").empty());
    CHECK(StreamUrlResolver::n_parameter("https://v.example/videoplayback?xn=1&itag=251").empty());

    auto request = StreamUrlResolver::challenges_for(plain);
    CHECK(request.n.size() == 1 && request.n[0] == "abc_DEF");
    CHECK(request.sig.empty());

    ytdl::SolverResult solved;
    solved.n["abc_DEF"] = "new value/1";
    CHECK(StreamUrlResolver::apply(plain, solved) == "https://v.example/videoplayback?itag=251&n=new%20value%2F1&c=TVHTML5");
    CHECK(throws([&] { StreamUrlResolver::apply(plain, ytdl::SolverResult{}); }));

    // nothing to solve
    ytdl::AudioFormat clean;
    clean.url = "https://v.example/videoplayback?itag=251";
    CHECK(StreamUrlResolver::challenges_for(clean).empty());

    // signature: the solver output is the permutation, applied to the real signature
    ytdl::AudioFormat ciphered;
    ciphered.url = "https://v.example/videoplayback?itag=251";
    ciphered.signature = "abcde";
    ciphered.signatureParam = "sig";
    request = StreamUrlResolver::challenges_for(ciphered);
    CHECK(request.sig.size() == 1);
    CHECK(request.sig[0] == std::string("\x00\x01\x02\x03\x04", 5));

    ytdl::SolverResult permuted;
    permuted.sig[request.sig[0]] = std::string("\x04\x02\x00\x01\x03", 5);   // "ecabd"
    CHECK(StreamUrlResolver::apply(ciphered, permuted) == "https://v.example/videoplayback?itag=251&sig=ecabd");
    CHECK(throws([&] { StreamUrlResolver::apply(ciphered, ytdl::SolverResult{}); }));

    // a shorter permutation is valid (positions may be dropped)...
    ytdl::SolverResult shorter;
    shorter.sig[request.sig[0]] = std::string("\x04\x00", 2);
    CHECK(StreamUrlResolver::apply(ciphered, shorter) == "https://v.example/videoplayback?itag=251&sig=ea");

    // ...but it must not point outside the signature
    ytdl::SolverResult out_of_range;
    out_of_range.sig[request.sig[0]] = std::string("\x00\x09", 2);
    CHECK(throws([&] { StreamUrlResolver::apply(ciphered, out_of_range); }));
}

void test_js_engine() {
    ytdl::js::JsEngine engine;
    CHECK(engine.eval("1 + 2") == "3");
    CHECK(engine.eval("var counter = 40; counter + 2") == "42");
    CHECK(engine.eval("counter") == "40");          // the global scope is shared between evals

    engine.set_global_string("input", "h\xC3\xA9llo");   // UTF-8 "héllo"
    CHECK(engine.eval("input.length") == "5");
    CHECK(engine.eval("JSON.stringify({a: [1, 2]})") == "{\"a\":[1,2]}");

    CHECK(throws([&] { engine.eval("throw new Error('boom')"); }));
    CHECK(throws([&] { engine.eval("this is not javascript"); }));

    bool timed_out = false;
    try {
        ytdl::js::JsEngine slow;
        slow.set_time_limit(std::chrono::milliseconds(200));
        slow.eval("for (;;) {}");
    } catch (const std::exception& e) {
        timed_out = std::string(e.what()).find("limit czasu") != std::string::npos;
    }
    CHECK(timed_out);
}

void test_challenge_solver() {
    // The solver scripts must load and run inside QuickJS. A script that is not a
    // YouTube player has no n / sig functions, which the solver reports as an error.
    ytdl::ChallengeSolver solver;
    ytdl::SolverRequest request;
    request.n.push_back("abc");

    std::string message;
    CHECK(throws([&] { solver.solve("var unrelated = 1;", request); }));
    try {
        solver.solve("var unrelated = 1;", request);
    } catch (const std::exception& e) {
        message = e.what();
    }
    std::cerr << "solver error on a non-player script: " << message.substr(0, 200) << "\n";
    CHECK(message.find("Solver JS") != std::string::npos);
    CHECK(message.find("is not defined") == std::string::npos);   // i.e. lib/core loaded fine

    CHECK(solver.solve("var unrelated = 1;", ytdl::SolverRequest{}).n.empty());   // nothing requested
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
    const std::string unicode_filename = "The Art of Voice \xE2\x80\x93 Audiophile Singers & Iconic Tracks.webm";
    CHECK(ytdl::util::shell_quote(unicode_filename) == "\"" + unicode_filename + "\"");
    CHECK(ytdl::util::path_to_utf8(ytdl::util::path_from_utf8(unicode_filename)) == unicode_filename);
}

void test_shell_command_quoting(const char* executable) {
    const std::string argument = "The Art of Voice & Iconic Tracks.webm";
    const std::string command = ytdl::util::shell_quote(
        ytdl::util::path_to_utf8(std::filesystem::absolute(
            ytdl::util::path_from_utf8(executable))))
        + " --shell-quote-test " + ytdl::util::shell_quote(argument);
    CHECK(ytdl::util::run_command(command) == 0);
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

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--shell-quote-test") {
        return std::string(argv[2]) == "The Art of Voice & Iconic Tracks.webm" ? 0 : 1;
    }

    test_url_utils();
    test_json_extraction();
    test_video_info();
    test_format_selection();
    test_player_js_locator();
    test_stream_url_resolver();
    test_js_engine();
    test_challenge_solver();
    test_text_utils();
    test_shell_command_quoting(argv[0]);
    test_split_absolute_url();

    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "Wszystkie testy przeszly.\n";
    return 0;
}
