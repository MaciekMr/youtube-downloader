#include "AudioConverter.hpp"

#include "util/Shell.hpp"
#include "util/Text.hpp"

#include <stdexcept>

namespace ytdl {

AudioConverter::AudioConverter(std::string ffmpeg_path) : ffmpeg_path_(std::move(ffmpeg_path)) {
    if (ffmpeg_path_.empty()) ffmpeg_path_ = "ffmpeg";
}

std::string AudioConverter::codec_for_format(const std::string& format) {
    if (format == "mp3") return "libmp3lame";
    if (format == "m4a" || format == "aac") return "aac";
    if (format == "opus") return "libopus";
    if (format == "flac") return "flac";
    if (format == "wav") return "pcm_s16le";
    throw std::runtime_error("Nieobsługiwany format: " + format);
}

std::string AudioConverter::convert(const std::string& input_path,
                                    const std::string& output_path,
                                    const std::string& format,
                                    const std::string& bitrate) const {
    const std::string codec = codec_for_format(format);

    const std::string command = util::shell_quote(ffmpeg_path_)
        + " -y -hide_banner -loglevel info -stats -stats_period 0.5 -i "
        + util::shell_quote(input_path)
        + " -vn -c:a " + codec
        + " -b:a " + util::normalize_bitrate(bitrate)
        + " " + util::shell_quote(output_path);

    if (util::run_command(command) != 0) {
        throw std::runtime_error("Konwersja audio nieudana");
    }
    return output_path;
}

} // namespace ytdl
