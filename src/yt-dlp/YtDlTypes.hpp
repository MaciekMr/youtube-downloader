#pragma once

#include <optional>
#include <string>

namespace ytdl {

struct VideoInfo {
    std::string id;
    std::string title;
    std::string author;
    std::string authorId;
    std::string authorUrl;
    int lengthSeconds = 0;
    std::string thumbnailUrl;
};

struct StreamFormat {
    std::string url;               // may still carry an unsolved `n` parameter
    std::string signature;         // encrypted signature ("s") when the format came as a signatureCipher
    std::string signatureParam;    // query parameter the solved signature goes into ("sp")
    std::string mimeType;
    int bitrate = -1;
    std::string itag;
    std::string ext;
};

struct AudioFormat : StreamFormat {};

struct VideoFormat : StreamFormat {
    int width = 0;
    int height = 0;
    bool has_audio = false;
};

struct DownloadedVideo {
    std::string title;
    std::string video_path;
    std::string audio_path;
};

// Stream URLs ready for direct playback (the web server / TV player), with the
// challenges already applied. `user_agent` must be the one sent with the
// requests - googlevideo validates the client from the `c=` parameter.
struct PlayableStreams {
    std::string title;
    std::string video_url;
    std::string video_mime;       // e.g. "video/mp4"
    std::string video_ext;
    std::optional<AudioFormat> audio;   // absent for video-only sources
    // Resolved URL of the audio stream (empty when the video stream already
    // contains audio, or when there is no separate audio stream at all).
    std::string audio_url;
    std::string user_agent;
    std::string source_label;
};

} // namespace ytdl
