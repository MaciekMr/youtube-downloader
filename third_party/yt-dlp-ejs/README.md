# yt-dlp-ejs solver scripts

`yt.solver.lib.min.js` and `yt.solver.core.min.js` are copied unchanged from the
`yt-dlp-ejs` 0.9.0 PyPI package (https://github.com/yt-dlp/ejs, Unlicense).
They solve YouTube's `sig` and `n` challenges and are executed by the embedded
QuickJS engine (see `src/yt-dlp/ChallengeSolver.cpp`). The library script bundles
`astring` (MIT) and `meriyah` (ISC); their notices are in the file headers.

To update: download a newer `yt_dlp_ejs` wheel, replace both files, keep the
`yt.solver.*` names. yt-dlp pins the same script version, so check its release
notes for a matching version before bumping.
