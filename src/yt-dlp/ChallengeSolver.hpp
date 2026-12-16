#pragma once

#include <map>
#include <string>
#include <vector>

namespace ytdl {

// Challenges to solve against one player script.
struct SolverRequest {
    std::vector<std::string> n;     // `n` parameter values taken from stream URLs
    std::vector<std::string> sig;   // test strings used to learn the signature permutation

    bool empty() const { return n.empty() && sig.empty(); }
};

// Solutions, keyed by the challenge string they belong to.
struct SolverResult {
    std::map<std::string, std::string> n;
    std::map<std::string, std::string> sig;
};

// Runs the yt-dlp-ejs solver (third_party/yt-dlp-ejs) inside an embedded QuickJS
// engine. The solver parses YouTube's player script, finds its `n` and signature
// functions and evaluates them.
class ChallengeSolver {
public:
    // Throws std::runtime_error when the player cannot be analysed, a function
    // cannot be extracted or evaluation fails.
    SolverResult solve(const std::string& player_js, const SolverRequest& request) const;
};

} // namespace ytdl
