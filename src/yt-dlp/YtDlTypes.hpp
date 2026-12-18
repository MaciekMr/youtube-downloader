#pragma once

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

} // namespace ytdl
