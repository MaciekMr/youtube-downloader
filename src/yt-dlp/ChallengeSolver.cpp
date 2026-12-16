#include "ChallengeSolver.hpp"

#include "js/EmbeddedSolver.hpp"
#include "js/JsEngine.hpp"
#include "util/Log.hpp"

#include <nlohmann/json.hpp>

#include <stdexcept>

namespace ytdl {

using json = nlohmann::json;

namespace {

// The solver expects a few things a browser/Node would provide. This mirrors the
// wrapper that yt-dlp puts around the scripts (yt_dlp/extractor/youtube/jsc/_builtin/ejs.py).
constexpr const char* kShim = R"JS(
if (typeof globalThis.console === "undefined") {
  globalThis.console = { log() {}, info() {}, warn() {}, error() {}, debug() {} };
}
function require(name) {
  const result = (lib?.lib ?? lib)[name];
  if (!result) {
    throw `Missing library: ${name}`;
  }
  return result;
}
if (typeof structuredClone !== "function") {
  globalThis.structuredClone = function (x) { return JSON.parse(JSON.stringify(x)); };
}
)JS";

constexpr const char* kInvoke = R"JS(
JSON.stringify(jsc.default({
  type: "player",
  player: globalThis.__ytdl_player,
  requests: JSON.parse(globalThis.__ytdl_requests),
}));
)JS";

json build_requests(const SolverRequest& request, std::vector<std::string>& request_types) {
    json requests = json::array();
    if (!request.n.empty()) {
        requests.push_back({{"type", "n"}, {"challenges", request.n}});
        request_types.push_back("n");
    }
    if (!request.sig.empty()) {
        requests.push_back({{"type", "sig"}, {"challenges", request.sig}});
        request_types.push_back("sig");
    }
    return requests;
}

} // namespace

SolverResult ChallengeSolver::solve(const std::string& player_js, const SolverRequest& request) const {
    SolverResult result;
    if (request.empty()) return result;

    std::vector<std::string> request_types;
    const json requests = build_requests(request, request_types);

    util::debug_log("rozwiazywanie wyzwan JS (QuickJS): n=" + std::to_string(request.n.size())
                    + ", sig=" + std::to_string(request.sig.size())
                    + ", odtwarzacz " + std::to_string(player_js.size() / 1024) + " KB");

    js::JsEngine engine;
    engine.set_global_string("__ytdl_player", player_js);
    engine.set_global_string("__ytdl_requests", requests.dump());

    std::string output;
    try {
        engine.eval(std::string(embedded::solver_lib_script()), "yt.solver.lib.min.js");
        engine.eval(kShim, "shim.js");
        engine.eval(std::string(embedded::solver_core_script()), "yt.solver.core.min.js");
        output = engine.eval(kInvoke, "invoke.js");
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("Solver JS: ") + e.what());
    }

    json parsed;
    try {
        parsed = json::parse(output);
    } catch (const json::exception& e) {
        throw std::runtime_error(std::string("Solver JS zwrocil niepoprawny JSON: ") + e.what());
    }

    if (parsed.value("type", "") == "error") {
        throw std::runtime_error("Solver JS: " + parsed.value("error", std::string("nieznany blad")));
    }

    const auto responses = parsed.find("responses");
    if (responses == parsed.end() || !responses->is_array() || responses->size() != request_types.size()) {
        throw std::runtime_error("Solver JS zwrocil nieoczekiwana liczbe odpowiedzi");
    }

    for (size_t i = 0; i < request_types.size(); ++i) {
        const json& response = (*responses)[i];
        if (response.value("type", "") != "result") {
            throw std::runtime_error("Solver JS (" + request_types[i] + "): "
                                     + response.value("error", std::string("nieznany blad")));
        }
        auto& target = request_types[i] == "n" ? result.n : result.sig;
        for (const auto& [challenge, solution] : response["data"].items()) {
            if (solution.is_string()) target[challenge] = solution.get<std::string>();
        }
    }
    return result;
}

} // namespace ytdl
