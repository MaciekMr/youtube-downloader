#pragma once

#include <string>

namespace ytdl {

class VideoConverter {
public:
    explicit VideoConverter(std::string ffmpeg_path = "ffmpeg");

    // Encodes the video to HEVC and audio to AAC in an MP4 container.
    // If audio_input is empty, audio is taken from video_input when present.
    // Remote inputs receive YouTube-compatible request headers.
    std::string convert(const std::string& video_input,
                        const std::string& audio_input,
                        const std::string& output_path,
                        bool remote_inputs = false,
                        const std::string& audio_bitrate = "192k") const;

private:
    int encode(const std::string& video_input,
               const std::string& audio_input,
               const std::string& output_path,
               bool remote_inputs,
               const std::string& audio_bitrate,
               bool use_nvenc) const;

    std::string ffmpeg_path_;
};

} // namespace ytdl
