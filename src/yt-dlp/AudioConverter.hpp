#pragma once

#include <string>

namespace ytdl {

// Converts a downloaded audio file with ffmpeg.
class AudioConverter {
public:
    // `ffmpeg_path` is either a full path or a bare name resolved through PATH.
    explicit AudioConverter(std::string ffmpeg_path = "ffmpeg");

    // Returns `output_path`. Throws std::runtime_error for an unsupported
    // format or when ffmpeg fails.
    std::string convert(const std::string& input_path,
                        const std::string& output_path,
                        const std::string& format,
                        const std::string& bitrate) const;

private:
    static std::string codec_for_format(const std::string& format);

    std::string ffmpeg_path_;
};

} // namespace ytdl
