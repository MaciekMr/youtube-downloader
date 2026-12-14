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

struct AudioFormat {
    std::string url;
    std::string mimeType;
    int bitrate = -1;
    std::string itag;
    std::string ext;
};

} // namespace ytdl
