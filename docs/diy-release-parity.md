# DIY Game Lab release parity

The published 0.2.52 release is the minimum feature baseline for the next DIY Game Lab package. Its source baseline is commit `24e709c`. A descendant commit alone is insufficient: CMake options and bundled tools can remove features from an otherwise valid ZIP.

## Required for the next local integration package

- Build with `-DSPIKEOUT_TEST_COURSE=ON` and an explicit `-DSPIKEOUT_VERSION=<package version>`. Check the resulting `CMakeCache.txt`. The Christmas course, its Network Play `Course` choice, stage assets and minimap are compiled out when this option is OFF. `Christmas Decorations` controls hats only.
- Keep GPU rendering, the internet lobby and LLVM JIT enabled as in the 0.2.52 Mac build.
- Set `SPIKEOUT_MANUAL_REPORT_PUBLIC_KEY` to the DIY support key so a manually saved report can encrypt its chosen replay. The package gate rejects an empty key and a build version different from the ZIP version.
- Bundle the arm64 FFmpeg binary and its `FFMPEG-NOTICES.txt` in the Mac ZIP. The 0.2.52 Mac package included both. `tools/package-release.sh` rejects a DIY arm64 package without them or without the Christmas course.
- Use `-DCMAKE_BUILD_TYPE=RelWithDebInfo` for the Mac build so the separate debug-symbols ZIP contains usable symbols.
- Verify the normalized ZIP file list against the published 0.2.52 Mac ZIP, then check the executable's `--version`, `CFBundleShortVersionString`, arm64 architecture, ZIP integrity, and the extracted App's signature. The current Apple Silicon ZIP name must end in `-macos-arm64.zip`.
- Check the packaged executable for the Christmas course selection and gameplay paths, not just the source tree. Boot the extracted App with a valid ROM. Run the project tests and a Christmas course replay before handing over a candidate.

## Changes since 0.2.52 in the 0.2.83 integration line

- Christmas course live minimap, native Start map, and floating radar.
- Native Mikhail name and portrait art, team name rows, second character selection page, full-body armed idle preview, and selection sounds and announcement.
- Private room code keyboard input (`c5e720a`, integrated by `f73d3a3`).
- Bindable B+C+J lightning control (`9b789cf`).
- Tagged Christmas side gate state to prevent false entry on game opening (`3f47f38`).
- Native Mikhail Continue selection and announcement, ported from the local 0.2.82 worktree.
- Manual report ZIP selection of original or Christmas network replay, with the selected replay encrypted to the DIY support key. A partially written inputs tail is excluded.

An Apple Silicon test package does not establish Windows or Intel Mac behavior. Do not describe the local version number as a public release, or publish any source or package without the user's explicit authorization for that operation and version.
