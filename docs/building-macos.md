# Build the DIY Game Lab edition on Apple Silicon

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
unzip -t "out/diygamelab-$version/diygamelab-spikeout-recomp-$version.zip"
```

The ZIP includes the app and its multiplayer launcher. The packaging script verifies the app's icon, dependencies and signature. It makes a separate debug-symbols ZIP for maintainers. Supply your own `spikeofe.zip` on first launch.
