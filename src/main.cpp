#include "Downloader.hpp"
#include "yt-dlp/AudioConverter.hpp"
#include "yt-dlp/SolverSelfTest.hpp"
#include "yt-dlp/YtDl.hpp"
#include "yt-dlp/VideoConverter.hpp"
#include "util/Text.hpp"
#include "gui/Gui.hpp"
#include "server/WebServer.hpp"

#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <unordered_set>
#ifdef YTDL_GUI_APPLICATION
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <shellapi.h>
#include <vector>
#endif

void print_usage(const char* program) {
    std::cout << "Uzycie: " << program
              << " --url <URL> [--video [--resolution best|2160p|1440p|1080p|720p|480p]]"
                 " [--format mp3|m4a|aac|opus|flac|wav]"
                 " [--bitrate 192k] [--output <folder>] [--mode local|invidious|direct]"
                 " [--yt-dlp <path>] [--ffmpeg <path>] [--instance <URL>]"
                 " [--extract-audio mp3|m4a|aac|opus|flac|wav]"
                 " [--cookies <plik cookies.txt>] [--cookies-from-browser <przegladarka>]\n"
              << "Samokontrola solvera JS (tryb direct): " << program << " --check-solver\n"
              << "Tryby: invidious (domyślny), local (yt-dlp), direct (własna implementacja)\n"
              << "Domyslnie pobierane jest audio; --video zapisuje MP4/HEVC (hevc_nvenc, awaryjnie libx265).\n"
              << "Przy --video rozdzielczosc domyslnie best; --bitrate ustawia bitrate audio AAC.\n"
              << "--extract-audio <format> wyodrębnia audio (ffmpeg) z pobranego pliku mp4.\n"
              << "Przyklad: " << program
              << " --url \"https://youtu.be/ID\" --format mp3 --bitrate 192k\n"
              << "Wideo: " << program
              << " --video --resolution 1080p --url \"https://youtu.be/ID\"\n"
              << "Direct: " << program
              << " --mode direct --url \"https://youtu.be/ID\" --format mp3\n"
              << "Filmy z ograniczeniem wieku (tryb local): podaj ciasteczka z przegladarki\n"
              << "  --cookies-from-browser firefox (albo chrome, edge, ...) lub --cookies plik_cookies.txt\n"
              << "Odtwarzacz bez reklam na telewizorze: " << program
              << " --serve [--port 8080]\n"
              << "  Uruchamia wbudowany serwer z odtwarzaczem - otworz adres w przegladarce TV\n"
              << "  (np. http://<ip-komputera>:8080/) i wklej link do YouTube albo ID wideo.\n";
}

std::string find_adjacent_tool(const char* argv0, const char* name) {
    const std::filesystem::path executable = std::filesystem::absolute(argv0);
    const std::filesystem::path adjacent = executable.parent_path() / name;
    if (std::filesystem::exists(adjacent)) return adjacent.string();
    return name;
}

std::optional<int> parse_resolution(const std::string& resolution) {
    if (resolution == "best") return std::nullopt;
    if (resolution == "2160p") return 2160;
    if (resolution == "1440p") return 1440;
    if (resolution == "1080p") return 1080;
    if (resolution == "720p") return 720;
    if (resolution == "480p") return 480;
    return -1;
}

std::string video_output_path(const std::string& output_directory, const std::string& name) {
    const std::filesystem::path directory = ytdl::util::path_from_utf8(output_directory);
    std::filesystem::create_directories(directory);
    const std::string filename = ytdl::Downloader::sanitize_filename(name) + ".mp4";
    return ytdl::util::path_to_utf8(directory / ytdl::util::path_from_utf8(filename));
}

// Wyodrębnia ścieżkę audio z gotowego pliku mp4 (ffmpeg na pliku lokalnym,
// bez drugiego pobierania ze źródła). Zwraca ścieżkę zapisanego pliku audio.
std::string extract_audio_from_video(const std::string& mp4_path, const std::string& output,
                                     const std::string& format, const std::string& bitrate,
                                     const std::string& ffmpeg_path) {
    const std::filesystem::path mp4 = ytdl::util::path_from_utf8(mp4_path);
    const std::string audio_name = ytdl::util::path_to_utf8(mp4.stem()) + "." + format;
    const std::string audio_path = ytdl::util::path_to_utf8(
        ytdl::util::path_from_utf8(output) / ytdl::util::path_from_utf8(audio_name));
    std::cout << "Wyodrębnianie audio (" << format << ") z pliku mp4...\n";
    ytdl::AudioConverter(ffmpeg_path.empty() ? "ffmpeg" : ffmpeg_path)
        .convert(mp4_path, audio_path, format, bitrate);
    return audio_path;
}

static int run_application(int argc, char** argv) {
    if (argc == 1) {
        return ytdl::gui::run();
    }
    std::string url;
    std::string format = "mp3";
    std::string bitrate = "192k";
    std::string extract_audio_format;
    std::string output = "downloads";
    std::string instance = "https://yewtu.be";
    std::string mode = "invidious"; // invidious, local, direct
    std::string yt_dlp_path;
    std::string ffmpeg_path;
    std::string cookies_file;
    std::string cookies_browser;
    std::string resolution = "best";
    bool video_mode = false;
    bool resolution_specified = false;
    bool check_solver = false;
    bool serve = false;
    int port = 8080;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if ((arg == "--url" || arg == "-u") && i + 1 < argc) url = argv[++i];
        else if ((arg == "--format" || arg == "-f") && i + 1 < argc) format = argv[++i];
        else if ((arg == "--bitrate" || arg == "-b") && i + 1 < argc) bitrate = argv[++i];
        else if (arg == "--extract-audio" && i + 1 < argc) extract_audio_format = argv[++i];
        else if ((arg == "--output" || arg == "-o") && i + 1 < argc) output = argv[++i];
        else if (arg == "--video") video_mode = true;
        else if (arg == "--resolution" && i + 1 < argc) {
            resolution = argv[++i];
            resolution_specified = true;
        }
        else if (arg == "--instance" && i + 1 < argc) instance = argv[++i];
        else if (arg == "--mode" && i + 1 < argc) mode = argv[++i];
        else if (arg == "--yt-dlp" && i + 1 < argc) yt_dlp_path = argv[++i];
        else if (arg == "--ffmpeg" && i + 1 < argc) ffmpeg_path = argv[++i];
        else if (arg == "--cookies" && i + 1 < argc) cookies_file = argv[++i];
        else if (arg == "--cookies-from-browser" && i + 1 < argc) cookies_browser = argv[++i];
        else if (arg == "--check-solver") check_solver = true;
        else if (arg == "--serve") serve = true;
        else if (arg == "--port" && i + 1 < argc) port = std::stoi(argv[++i]);
        else if (arg == "--help" || arg == "-h") { print_usage(argv[0]); return 0; }
        else { std::cerr << "Nieznany lub niekompletny parametr: " << arg << '\n'; print_usage(argv[0]); return 1; }
    }

    if (check_solver) {
        try {
            const ytdl::YoutubeClient client;
            return ytdl::SolverSelfTest::run(client, std::cout) ? 0 : 1;
        } catch (const std::exception& error) {
            std::cerr << "Blad: " << error.what() << '\n';
            return 1;
        }
    }

    if (serve) return ytdl::server::run_web_server(port);

    if (url.empty()) { print_usage(argv[0]); return 1; }

    if (mode != "local" && mode != "invidious" && mode != "direct") {
        std::cerr << "Nieprawidlowy tryb. Dostepne: local, invidious, direct\n";
        return 1;
    }

    if (resolution_specified && !video_mode) {
        std::cerr << "--resolution wymaga opcji --video\n";
        return 1;
    }
    const std::optional<int> max_height = parse_resolution(resolution);
    if (max_height && *max_height < 0) {
        std::cerr << "Nieprawidlowa rozdzielczosc. Dostepne: best, 2160p, 1440p, 1080p, 720p, 480p\n";
        return 1;
    }

    static const std::unordered_set<std::string> formats{"mp3", "m4a", "aac", "opus", "flac", "wav"};
    if (!video_mode && !formats.contains(format)) {
        std::cerr << "Nieprawidlowy format. Dostepne: mp3, m4a, aac, opus, flac, wav\n";
        return 1;
    }
    if (!extract_audio_format.empty()) {
        if (!video_mode) {
            std::cerr << "--extract-audio wymaga opcji --video\n";
            return 1;
        }
        if (!formats.contains(extract_audio_format)) {
            std::cerr << "Nieprawidlowy format --extract-audio. "
                         "Dostepne: mp3, m4a, aac, opus, flac, wav\n";
            return 1;
        }
    }

    try {
        ytdl::Downloader downloader(instance);
        std::string final_path;
        int status;

        if (mode == "local") {
            if (yt_dlp_path.empty()) {
                yt_dlp_path = find_adjacent_tool(argv[0], "yt-dlp.exe");
            }
            if (ffmpeg_path.empty()) {
                const std::string adjacent_ffmpeg = find_adjacent_tool(argv[0], "ffmpeg.exe");
                if (adjacent_ffmpeg != "ffmpeg.exe") ffmpeg_path = adjacent_ffmpeg;
            }

            ytdl::Cookies cookies;
            if (!cookies_file.empty()) {
                if (!std::filesystem::exists(ytdl::util::path_from_utf8(cookies_file))) {
                    std::cerr << "Nie znaleziono pliku cookies: " << cookies_file << '\n';
                    return 1;
                }
                cookies.file = cookies_file;
            }
            cookies.browser = cookies_browser;

            if (video_mode) {
                std::cout << "Pobieranie wideo lokalnie przez yt-dlp...\n";
                std::string source_path;
                status = downloader.download_local_video(url, output, max_height.value_or(0),
                                                         yt_dlp_path, ffmpeg_path, cookies,
                                                         source_path);
                if (status == 0) {
                    final_path = video_output_path(output, ytdl::Downloader::extract_video_id(url));
                    std::cout << "Konwersja do MP4/HEVC (NVENC, awaryjnie libx265)...\n";
                    ytdl::VideoConverter(ffmpeg_path.empty() ? "ffmpeg" : ffmpeg_path)
                        .convert(source_path, "", final_path, false, bitrate);
                    if (!extract_audio_format.empty()) {
                        extract_audio_from_video(final_path, output, extract_audio_format,
                                                 bitrate, ffmpeg_path);
                    }
                    std::error_code remove_error;
                    std::filesystem::remove(ytdl::util::path_from_utf8(source_path), remove_error);
                }
            } else {
                std::cout << "Pobieranie lokalne przez yt-dlp...\n";
                status = downloader.download_local(url, output, format, bitrate,
                                                  yt_dlp_path, ffmpeg_path, cookies, final_path);
            }
        } else if (mode == "direct") {
            ytdl::YtDl dl(ffmpeg_path.empty() ? "ffmpeg" : ffmpeg_path);
            std::cout << "Pobieranie informacji o wideo...\n";
            ytdl::VideoInfo info = dl.extract_info(url);
            std::cout << "Utwor: " << info.author << " - " << info.title << '\n';
            if (video_mode) {
                std::cout << "Pobieranie strumieni wideo i audio...\n";
                const ytdl::DownloadedVideo downloaded = dl.download_video(url, output, max_height);
                final_path = video_output_path(output, downloaded.title);
                std::cout << "Konwersja do MP4/HEVC (NVENC, awaryjnie libx265)...\n";
                dl.convert_video(downloaded.video_path, downloaded.audio_path, final_path, bitrate);
                if (!extract_audio_format.empty()) {
                    extract_audio_from_video(final_path, output, extract_audio_format,
                                             bitrate, ffmpeg_path);
                }
                std::error_code remove_error;
                std::filesystem::remove(ytdl::util::path_from_utf8(downloaded.video_path), remove_error);
                if (!downloaded.audio_path.empty()) {
                    std::filesystem::remove(ytdl::util::path_from_utf8(downloaded.audio_path), remove_error);
                }
            } else {
                std::cout << "Pobieranie audio...\n";
                std::string temp_path = dl.download_audio(url, output);
                std::cout << "Konwersja do " << format << "...\n";
                const std::filesystem::path temp_p = ytdl::util::path_from_utf8(temp_path);
                const std::string final_name = ytdl::util::path_to_utf8(temp_p.stem()) + "." + format;
                final_path = ytdl::util::path_to_utf8(
                    ytdl::util::path_from_utf8(output) / ytdl::util::path_from_utf8(final_name));
                dl.convert_audio(temp_path, final_path, format, bitrate);
                std::error_code remove_error;
                std::filesystem::remove(ytdl::util::path_from_utf8(temp_path), remove_error);
            }
            status = 0;
        } else {
            if (video_mode) {
                std::cout << "Wyszukiwanie strumieni wideo i audio...\n";
                const ytdl::VideoTrack track = downloader.fetch_video_track(url, max_height.value_or(0));
                std::cout << "Utwor: " << track.author << " - " << track.title << '\n';
                final_path = video_output_path(output, track.title);
                std::cout << "Konwersja do MP4/HEVC (NVENC, awaryjnie libx265)...\n";
                ytdl::VideoConverter(ffmpeg_path.empty() ? "ffmpeg" : ffmpeg_path)
                    .convert(track.video_url, track.audio_url, final_path, true, bitrate);
                if (!extract_audio_format.empty()) {
                    extract_audio_from_video(final_path, output, extract_audio_format,
                                             bitrate, ffmpeg_path);
                }
                status = 0;
            } else {
                std::cout << "Wyszukiwanie strumienia audio...\n";
                ytdl::Track track = downloader.fetch_track(url);
                std::cout << "Utwor: " << track.author << " - " << track.title << '\n';
                status = downloader.convert_audio(track, output, format, bitrate, final_path);
            }
        }

        if (status != 0) {
            std::cerr << "Proces pobierania zakonczyl prace z kodem " << status << '\n';
            return status;
        }

        std::cout << "Zapisano: "
                  << ytdl::util::path_to_utf8(std::filesystem::absolute(
                         ytdl::util::path_from_utf8(final_path))) << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Blad: " << error.what() << '\n';
        return 1;
    }
}

#ifdef YTDL_GUI_APPLICATION
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    int argc = 0;
    LPWSTR* wide_argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!wide_argv) return 1;

    std::vector<std::string> arguments(static_cast<size_t>(argc));
    std::vector<char*> argv(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        const int size = WideCharToMultiByte(CP_UTF8, 0, wide_argv[i], -1,
                                             nullptr, 0, nullptr, nullptr);
        if (size <= 0) {
            LocalFree(wide_argv);
            return 1;
        }
        arguments[static_cast<size_t>(i)].resize(static_cast<size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide_argv[i], -1,
                            arguments[static_cast<size_t>(i)].data(), size,
                            nullptr, nullptr);
        argv[static_cast<size_t>(i)] = arguments[static_cast<size_t>(i)].data();
    }
    LocalFree(wide_argv);
    return run_application(argc, argv.data());
}
#else
int main(int argc, char** argv) {
    return run_application(argc, argv);
}
#endif
