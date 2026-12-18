#pragma once

#include "ChallengeSolver.hpp"
#include "YtDlTypes.hpp"

#include <string>

namespace ytdl {

// Turns a stream format from a player response into a downloadable URL by solving
// its `n` parameter and (for signatureCipher formats) its signature.
// The two steps are split so the pure URL handling can be tested without a player.
class StreamUrlResolver {
public:
    // Challenges that must be solved for `format` (empty when the URL is final).
    static SolverRequest challenges_for(const StreamFormat& format);

    // Applies the solutions; throws std::runtime_error when one is missing.
    static std::string apply(const StreamFormat& format, const SolverResult& solved);

    // challenges_for + ChallengeSolver::solve + apply.
    static std::string resolve(const StreamFormat& format, const std::string& player_js,
                               const ChallengeSolver& solver);

    // Value of the `n` query parameter of a URL ("" when absent).
    static std::string n_parameter(const std::string& url);
};

} // namespace ytdl
