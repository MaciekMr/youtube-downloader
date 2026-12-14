#include "Downloader.hpp"

#undef NDEBUG // keep the asserts alive in Release builds
#include <cassert>
#include <iostream>

int main() {
    assert(ytdl::Downloader::extract_video_id("https://youtu.be/dQw4w9WgXcQ") == "dQw4w9WgXcQ");
    assert(ytdl::Downloader::extract_video_id("https://www.youtube.com/watch?v=dQw4w9WgXcQ&list=test") == "dQw4w9WgXcQ");
    assert(ytdl::Downloader::sanitize_filename("A/B:C") == "A_B_C");
    std::cout << "Wszystkie testy przeszly.\n";
    return 0;
}
