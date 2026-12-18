#include "VideoConverter.hpp"

#include "util/Shell.hpp"
#include "util/Text.hpp"

#include <iostream>
#include <stdexcept>
#include <utility>

namespace ytdl {

VideoConverter::VideoConverter(std::string ffmpeg_path) : ffmpeg_path_(std::move(ffmpeg_path)) {
    if (ffmpeg_path_.empty()) ffmpeg_path_ = "ffmpeg";
}

int VideoConverter::encode(const std::string& video_input,
                           const std::string& audio_input,
                           const std::string& output_path,
                           bool remote_inputs,
                           const std::string& audio_bitrate,
                           bool use_nvenc) const {
    std::string command = util::shell_quote(ffmpeg_path_)
        + " -y -hide_banner -loglevel info -stats -stats_period 0.5";

    const auto append_input = [&](const std::string& input) {
        if (remote_inputs) {
            command += " -user_agent " + util::shell_quote("Mozilla/5.0")
                + " -referer " + util::shell_quote("https://www.youtube.com/");
        }
        command += " -i " + util::shell_quote(input);
    };

    append_input(video_input);
    if (!audio_input.empty()) append_input(audio_input);

    command += " -map 0:v:0";
    command += audio_input.empty() ? " -map 0:a:0?" : " -map 1:a:0?";
    if (use_nvenc) {
        command += " -c:v hevc_nvenc -preset p5 -rc vbr -cq:v 23 -b:v 0";
    } else {
        command += " -c:v libx265 -preset medium -crf 23";
    }
    command += " -c:a aac -b:a " + util::shell_quote(util::normalize_bitrate(audio_bitrate))
        + " -movflags +faststart " + util::shell_quote(output_path);

    return util::run_command(command);
}

std::string VideoConverter::convert(const std::string& video_input,
                                    const std::string& audio_input,
                                    const std::string& output_path,
                                    bool remote_inputs,
                                    const std::string& audio_bitrate) const {
    if (encode(video_input, audio_input, output_path, remote_inputs, audio_bitrate, true) != 0) {
        std::cerr << "Enkoder Nvidia hevc_nvenc niedostepny lub niepowodzenie; "
                     "ponawiam konwersje programowym libx265.\n";
        if (encode(video_input, audio_input, output_path, remote_inputs, audio_bitrate, false) != 0) {
            throw std::runtime_error("Konwersja wideo do HEVC nieudana (hevc_nvenc i libx265)");
        }
    }
    return output_path;
}

} // namespace ytdl
