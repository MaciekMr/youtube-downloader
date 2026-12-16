#include "Downloader.hpp"
#include "yt-dlp/SolverSelfTest.hpp"
#include "yt-dlp/YtDl.hpp"
#include "util/Text.hpp"

#include <filesystem>
#include <iostream>
#include <string>
#include <unordered_set>

void print_usage(const char* program) {
    std::cout << "Uzycie: " << program
              << " --url <URL> [--format mp3|m4a|aac|opus|flac|wav]"
                 " [--bitrate 192k] [--output <folder>] [--mode local|invidious|direct]"
                 " [--yt-dlp <path>] [--ffmpeg <path>] [--instance <URL>]\n"
              << "Samokontrola solvera JS (tryb direct): " << program << " --check-solver\n"
              << "Tryby: invidious (domyślny), local (yt-dlp), direct (własna implementacja)\n"
              << "Przyklad: " << program
              << " --url \"https://youtu.be/ID\" --format mp3 --bitrate 192k\n"
              << "Direct: " << program
              << " --mode direct --url \"https://youtu.be/ID\" --format mp3\n";
}

std::string find_adjacent_tool(const char* argv0, const char* name) {
    const std::filesystem::path executable = std::filesystem::absolute(argv0);
    const std::filesystem::path adjacent = executable.parent_path() / name;
    if (std::filesystem::exists(adjacent)) return adjacent.string();
    return name;
}

int main(int argc, char** argv) {
    std::string url;
    std::string format = "mp3";
    std::string bitrate = "192k";
    std::string output = "downloads";
    std::string instance = "https://yewtu.be";
    std::string mode = "invidious"; // invidious, local, direct
    std::string yt_dlp_path;
    std::string ffmpeg_path;
    bool check_solver = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if ((arg == "--url" || arg == "-u") && i + 1 < argc) url = argv[++i];
        else if ((arg == "--format" || arg == "-f") && i + 1 < argc) format = argv[++i];
        else if ((arg == "--bitrate" || arg == "-b") && i + 1 < argc) bitrate = argv[++i];
        else if ((arg == "--output" || arg == "-o") && i + 1 < argc) output = argv[++i];
        else if (arg == "--instance" && i + 1 < argc) instance = argv[++i];
        else if (arg == "--mode" && i + 1 < argc) mode = argv[++i];
        else if (arg == "--yt-dlp" && i + 1 < argc) yt_dlp_path = argv[++i];
        else if (arg == "--ffmpeg" && i + 1 < argc) ffmpeg_path = argv[++i];
        else if (arg == "--check-solver") check_solver = true;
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

    if (url.empty()) { print_usage(argv[0]); return 1; }

    if (mode != "local" && mode != "invidious" && mode != "direct") {
        std::cerr << "Nieprawidlowy tryb. Dostepne: local, invidious, direct\n";
        return 1;
    }

    static const std::unordered_set<std::string> formats{"mp3", "m4a", "aac", "opus", "flac", "wav"};
    if (!formats.contains(format)) {
        std::cerr << "Nieprawidlowy format. Dostepne: mp3, m4a, aac, opus, flac, wav\n";
        return 1;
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

            std::cout << "Pobieranie lokalne przez yt-dlp...\n";
            status = downloader.download_local(url, output, format, bitrate,
                                              yt_dlp_path, ffmpeg_path, final_path);
        } else if (mode == "direct") {
            ytdl::YtDl dl(ffmpeg_path.empty() ? "ffmpeg" : ffmpeg_path);
            std::cout << "Pobieranie informacji o wideo...\n";
            ytdl::VideoInfo info = dl.extract_info(url);
            std::cout << "Utwor: " << info.author << " - " << info.title << '\n';
            std::cout << "Pobieranie audio...\n";
            std::string temp_path = dl.download_audio(url, output);
            std::cout << "Konwersja do " << format << "...\n";
            // Derive final path by changing extension
            const std::filesystem::path temp_p = ytdl::util::path_from_utf8(temp_path);
            const std::string final_name = ytdl::util::path_to_utf8(temp_p.stem()) + "." + format;
            final_path = ytdl::util::path_to_utf8(
                ytdl::util::path_from_utf8(output) / ytdl::util::path_from_utf8(final_name));
            dl.convert_audio(temp_path, final_path, format, bitrate);
            std::error_code remove_error;
            std::filesystem::remove(ytdl::util::path_from_utf8(temp_path), remove_error);
            status = 0;
        } else {
            std::cout << "Wyszukiwanie strumienia audio...\n";
            ytdl::Track track = downloader.fetch_track(url);
            std::cout << "Utwor: " << track.author << " - " << track.title << '\n';
            status = downloader.convert_audio(track, output, format, bitrate, final_path);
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
