#pragma once

#include <string>
#include <vector>

namespace ytdl {

struct Track {
    std::string title;
    std::string author;
    std::string audio_url;
};

struct VideoTrack {
    std::string title;
    std::string author;
    std::string video_url;
    std::string audio_url;
    bool video_has_audio = false;
};

// Uwierzytelnianie yt-dlp (np. filmy z ograniczeniem wieku).
struct Cookies {
    std::string file;     // sciezka do pliku Netscape cookies.txt
    std::string browser;  // nazwa przegladarki (+ opcjonalnie :sciezka_profilu)
};

class Downloader {
public:
    explicit Downloader(std::string instance = "https://yewtu.be");

    Track fetch_track(const std::string& youtube_url) const;
    VideoTrack fetch_video_track(const std::string& youtube_url,
                                 int max_height = 0) const;

    int download_local(const std::string& youtube_url,
                       const std::string& output_directory,
                       const std::string& format,
                       const std::string& bitrate,
                       const std::string& yt_dlp_path,
                       const std::string& ffmpeg_path,
                       const Cookies& cookies,
                       std::string& final_path) const;
    int download_local_video(const std::string& youtube_url,
                             const std::string& output_directory,
                             int max_height,
                             const std::string& yt_dlp_path,
                             const std::string& ffmpeg_path,
                             const Cookies& cookies,
                             std::string& source_path) const;

    static std::string extract_video_id(const std::string& youtube_url);

    static std::string sanitize_filename(const std::string& name);

    int convert_audio(const Track& track,
                      const std::string& output_directory,
                      const std::string& format,
                      const std::string& bitrate,
                      std::string& final_path) const;

private:
    std::string instance_;
    std::string http_get(const std::string& host,
                         const std::string& port,
                         const std::string& target) const;
};

} // namespace ytdl
