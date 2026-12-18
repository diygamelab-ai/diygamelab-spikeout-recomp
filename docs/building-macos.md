# Build the DIY Game Lab edition on Apple Silicon

## In-game menu text and order

English is the default. **Language / 語言** is the first row of the pause menu
and switches between English and Traditional Chinese immediately. The choice is
saved in `settings.ini` as `menu_language = en` or `zh-Hant`. If no translation
is available for a label, the English text is shown.

Keep **Open Bot** first in **Bot settings**. Place **Train Bots** immediately
after **Select all my Bots**, before **Back**.

## Network Play release gate

Every DIY candidate must use the network protocol of the currently
published versions. Record the exact published DIY and upstream versions,
their executable paths or release tags, and their protocol numbers for
every candidate. The current baseline is DIY 0.2.95 and upstream 0.2.1,
both protocol 16. Check the candidate and the published DIY executable with
`--protocol-info`. When an upstream executable predates that option,
use its `--version` and read `kProtocol` at the exact official release
tag in `src/net/session.hpp`. The protocol regression in `tests/test_net.cpp`
checks the recorded published baseline. Update it with the release decision
when the published compatibility baseline changes.

Use the actual published executables to verify room discovery, joining
and playing in both host directions. Include joining a game in progress
and compare the overlapping network recordings for synchronized play.
Record any untested network paths separately. A source build from a
newer upstream commit is a supplementary test. If protocol numbers differ
or a published build fails to join or stay synchronized, stop the
candidate before packaging. Defer any upstream patch that requires an
unreleased protocol or a different shared game state. A protocol change
requires an explicit release decision covering the published peers.

Install the Xcode Command Line Tools and use Homebrew to install Git, CMake, Ninja and OpenSSL. Run the following from the repository root. Keep the bundled SDL enabled because it provides the controller path used by the four-window launcher. The first build can take longer while dependencies and LLVM are built.

```sh
brew install git cmake ninja openssl@3
set -e
version=$(sed -n 's/^    VERSION \([0-9]*\.[0-9]*\.[0-9]*\)$/\1/p' CMakeLists.txt)
test -n "$version"
build_dir=out/macos-build
openssl_dir=$(brew --prefix openssl@3)

cmake -S . -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_DISABLE_FIND_PACKAGE_SDL3=ON \
    -DCMAKE_DISABLE_FIND_PACKAGE_CURL=ON \
    -DSPIKEOUT_LLVM_JIT=ON -DSPIKEOUT_VERSION="$version" \
    -DOPENSSL_USE_STATIC_LIBS=ON -DOPENSSL_ROOT_DIR="$openssl_dir"
cmake --build "$build_dir" --target spikeout-jit

OPENSSL_LICENSE="$openssl_dir/LICENSE.txt" SPIKEOUT_LOCAL_MULTIPLAYER=1 \
    bash tools/package-release.sh "$version" macos-arm64 \
    "$build_dir/spikeout-jit" "$build_dir" "out/diygamelab-$version"
unzip -t "out/diygamelab-$version/diygamelab-spikeout-recomp-${version}-macos-arm64.zip"
```

The ZIP includes the app and its multiplayer launcher. The packaging script verifies the app's icon, dependencies and signature. It makes a separate debug-symbols ZIP for maintainers. Supply your own `spikeofe.zip` on first launch.
