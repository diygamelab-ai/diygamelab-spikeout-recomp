# DIY Game Lab Windows x64 發行包

打包 Windows 候選版之前，按[連線發版驗收](building-macos.md#network-play-release-gate)核對協議，並用當時已公開嘅正式執行檔實測雙向互通。

喺 Windows 10 或 11 x64 解壓發行 ZIP，再開 `spikeout.exe`。首次開啟時揀自己嘅 `spikeofe.zip`。可以將解壓後嘅發行資料夾搬到另一部 PC，遊戲所需嘅程式庫已靜態連結。預設玩家資料會寫入目前 Windows 帳戶嘅 AppData。如要資料跟程式資料夾一齊搬，首次開啟前喺 EXE 旁邊建立空白嘅 `portable.txt`。

雙擊 `Launch Multiplayer.cmd` 開獨立玩家視窗。喺每個視窗按一下各自嘅手掣配對，一邊開附近房，另外嘅視窗加入。Network Play 同 Arcade Link 有空位時都可以用 Bot settings 加隊友。Arcade Link 要開局前加 Bot。真人同 Bot 合計最多四個座位。

## 喺 Windows 建置

建置機用 Git Bash、CMake、Ninja、WinLibs x64 UCRT 嘅 GCC、Python 3 同 LLVM 嘅 `llvm-readobj`。首次會編譯 LLVM，下次可以重用。發行包嘅玩家需要自己嘅 ROM。沿用同一候選版本嘅 DIY 回報加密公鑰，並準備 Windows x64 獨立 FFmpeg 同對應嘅授權及源碼聲明。

```bash
set -e
version=$(sed -n 's/^    VERSION \([0-9]*\.[0-9]*\.[0-9]*\)$/\1/p' CMakeLists.txt)
build="out/windows-build-$version"
: "${SPIKEOUT_MANUAL_REPORT_PUBLIC_KEY:?設定同版 Mac build 使用嘅 DIY 回報加密公鑰}"
: "${FFMPEG_BINARY:?設定 Windows x64 FFmpeg 執行檔路徑}"
: "${FFMPEG_NOTICES:?設定對應 FFmpeg 聲明檔路徑}"
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
    -DCMAKE_DISABLE_FIND_PACKAGE_SDL3=ON -DCMAKE_DISABLE_FIND_PACKAGE_CURL=ON \
    -DSPIKEOUT_FRONTEND=ON -DSPIKEOUT_GPU=ON -DSPIKEOUT_LOBBY=ON \
    -DSPIKEOUT_TEST_COURSE=ON -DSPIKEOUT_LLVM_JIT=ON -DSPIKEOUT_BUILD_TESTS=OFF \
    -DSPIKEOUT_MANUAL_REPORT_PUBLIC_KEY="$SPIKEOUT_MANUAL_REPORT_PUBLIC_KEY" \
    -DSPIKEOUT_VERSION="$version"
cmake --build "$build" --target spikeout-jit
SPIKEOUT_LOCAL_MULTIPLAYER=1 PYTHON=python WINDOWS_READOBJ=llvm-readobj WINDOWS_STRIP=strip \
    FFMPEG_BINARY="$FFMPEG_BINARY" FFMPEG_NOTICES="$FFMPEG_NOTICES" \
    bash tools/package-release.sh "$version" windows-x64 "$build/spikeout-jit.exe" "$build" "out/diygamelab-$version"
```

發行 ZIP 係 `diygamelab-spikeout-recomp-<版本>-windows-x64.zip`。打包會驗證 EXE 架構、圖示、內置版本同 DLL 匯入表。除錯資訊另包。首次於另一部 Windows PC 驗收時，從 ZIP 解壓後開啟程式，選 ROM，確認首次準備完成，再重開一次核對設定及快取。喺 Network Play 同 Arcade Link 開房畫面確認有聖誕關卡選項，並執行包內 `ffmpeg.exe -version`。

交叉編譯時，用 Windows x64 目標嘅 LLVM 18.1.8 靜態庫設定 `LLVM_DIR`，並開啟 `SPIKEOUT_LLVM_SYSTEM`。將建置機上可執行嘅 glslang 同 spirv-cross 路徑分別傳畀 `SPIKEOUT_HOST_GLSLANG` 同 `SPIKEOUT_HOST_SPIRV_CROSS`。用 LLVM-MinGW 時，打包要設 `WINDOWS_CLANG=1`，並指定交叉工具鏈嘅 `llvm-strip` 同 `llvm-readobj`。


圖示原檔係 `assets/icon/diygamelab.png`。更新原檔後，喺 macOS 用裝咗 Pillow 嘅 Python 執行 `python tools/make-icons.py`，重新產生 ICO、ICNS 同核對清單。打包會核對 EXE 嘅遊戲視窗圖示同 Explorer 圖示組。
