#pragma once

#include "YoutubeClient.hpp"

#include <ostream>

namespace ytdl {

// Verifies the whole challenge-solving chain (embedded QuickJS + yt-dlp-ejs) on
// real, publicly served player scripts, against the reference vectors from the
// yt-dlp-ejs test suite (src/yt/solver/test/tests.ts). Needs network access to
// youtube.com. Returns true when every case that could be downloaded passed.
class SolverSelfTest {
public:
    static bool run(const YoutubeClient& client, std::ostream& out);
};

} // namespace ytdl
