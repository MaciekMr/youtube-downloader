#include "SolverSelfTest.hpp"

#include "ChallengeSolver.hpp"

#include <chrono>
#include <exception>
#include <string>
#include <vector>

namespace ytdl {

namespace {

// Player variant "tcl" = what the TV client is served with (see PlayerJsLocator).
// Vectors: yt-dlp/ejs, src/yt/solver/test/tests.ts.
struct Case {
    const char* player_id;
    const char* n_input;
    const char* n_expected;
    const char* sts;          // signatureTimestamp of the player (informational)
    const char* sig_expected_hex;   // result for the probe chr(0)..chr(106)
};

const Case kCases[] = {
    {"509ace55", "rYKKd90cGmViBQaX", "MuJWQLbS_Kvnx-c", "20786001",
     "000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F202122232425262728292A2B2C2D2E2F303132333435363738393A3B3C3D3E3F404142434445464748494A4B4C684E4F505152535455565758595A5B5C5D5E5F6061626364656667"},
    {"6509f6ab", "rYKKd90cGmViBQaX", "bIhakjc3r_LojgU", "20788001",
     "68676665644C6261605F5E5D5C5B5A595857565554535251504F4E4D694B4A494847464544434241403F3E633C3B3A393837363534333231302F2E2D2C2B2A292827262524232221201F1E1D1C1B1A191817161514131211100F0E0D0C0B0A090107060504030208"},
    {"3661b2b3", "rYKKd90cGmViBQaX", "40yTxc5suauj", "20790001",
     "2E0102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F202122232425262728292A2B2C2D002F3031326A3435363738393A3B3C3D3E3F694142434445464748494A4B4C4D4E4F505152535455565758595A5B5C5D5E5F6061626364656667"},
};

constexpr size_t kSigProbeLength = 107;

std::string hex_to_bytes(const std::string& hex) {
    std::string out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        out.push_back(static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16)));
    }
    return out;
}

std::string signature_probe() {
    std::string probe;
    for (size_t i = 0; i < kSigProbeLength; ++i) probe.push_back(static_cast<char>(i));
    return probe;
}

} // namespace

bool SolverSelfTest::run(const YoutubeClient& client, std::ostream& out) {
    const ChallengeSolver solver;
    int passed = 0, failed = 0, skipped = 0;

    for (const Case& test : kCases) {
        const std::string path = std::string("/s/player/") + test.player_id + "/player_ias_tcl.vflset/en_US/base.js";
        out << "Odtwarzacz " << test.player_id << " (sts " << test.sts << "): " << std::flush;

        std::string player_js;
        try {
            player_js = client.download_player_js(path);
        } catch (const std::exception& e) {
            out << "POMINIETY (nie mozna pobrac: " << e.what() << ")\n";
            ++skipped;
            continue;
        }

        const std::string probe = signature_probe();
        SolverRequest request;
        request.n.push_back(test.n_input);
        request.sig.push_back(probe);

        try {
            const auto start = std::chrono::steady_clock::now();
            const SolverResult result = solver.solve(player_js, request);
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - start).count();

            const bool n_ok = result.n.count(test.n_input) && result.n.at(test.n_input) == test.n_expected;
            const bool sig_ok = result.sig.count(probe) && result.sig.at(probe) == hex_to_bytes(test.sig_expected_hex);

            if (n_ok && sig_ok) {
                out << "OK (" << ms << " ms)\n";
                ++passed;
            } else {
                out << "BLAD - n " << (n_ok ? "ok" : "zle") << ", sig " << (sig_ok ? "ok" : "zle");
                if (result.n.count(test.n_input)) out << " (n = " << result.n.at(test.n_input) << ", oczekiwano " << test.n_expected << ")";
                out << "\n";
                ++failed;
            }
        } catch (const std::exception& e) {
            out << "BLAD - " << e.what() << "\n";
            ++failed;
        }
    }

    out << "Wynik: " << passed << " OK, " << failed << " bledow, " << skipped << " pominietych\n";
    return failed == 0 && passed > 0;
}

} // namespace ytdl
