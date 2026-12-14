#pragma once

#include <string>
#include <vector>

namespace ytdl {

struct Track {
    std::string title;
    std::string author;
    std::string audio_url;
};

class Downloader {
public:
    explicit Downloader(std::string instance = "https://yewtu.be");

    Track fetch_track(const std::string& youtube_url) const;

    int download_local(const std::string& youtube_url,
                       const std::string& output_directory,
                       const std::string& format,
                       const std::string& bitrate,
                       const std::string& yt_dlp_path,
                       const std::string& ffmpeg_path,
                       std::string& final_path) const;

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
