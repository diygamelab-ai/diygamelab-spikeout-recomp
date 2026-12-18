# Mikhail 選角大頭及入場圖本機工作

## 基底與範圍

本機分支 `codex/mikhail-entry-art-0.2.115` 從 0.2.115／`4d5176b` 建立，冇合入另一條 0.2.116 功能線。遊戲測試包版本為 0.2.117，避免重用已使用版本號。所有內容只留本機，未推送遠端。

用戶確認使用 AI 收緊構圖後嘅頭像，完整頭髮、面部及衫領填滿原有選角卡片。`assets/character-art/mikhail-selection.png` 係已確認原圖；`tools/diy-portrait-header.swift` 生成 `src/games/mikhail_selection_portrait.hpp` 嘅 144×144 ARGB 像素。只喺現有 DIY `native_mikhail_selection_art` 正常選角分支選用，沿用卡片座標、名字、金框及確認閃色。聖誕頭像、Continue、遊戲中 HUD 及原本四名角色維持原有來源。冇更改原作者函式、錄製、協定或遊戲規則。

全身圖用內置 image_gen 修正持劍位置，之後按用戶圈圖將額頭三角殘片補返膚色。全身圖只係本機預覽，未接入入場畫面。原生模型原圖同本輪 AI 圖、提示詞、build/test logs 全部喺 ignored `out/entry-art-preview/`，唔隨遊戲包交付。

## 驗證

- 重新編譯 spikeout-jit、gamerun-jit、spikeout_tests。
- CTest：spikeout_tests、original_recording_boundary，2/2 通過。
- gamerun 實際選角卡片前後截圖：selection-before.png／selection-after.png。
- 正常原版選角頁前後 PNG 逐 byte 相同。
- GPU／software 路徑均執行；21 幀中 4 幀有差異（共 383 pixels），包含既有非同步 3D 預備及轉頁，唔聲稱全部逐像素一致。兩路均無 fault。
- `--protocol-info`：0.2.117 protocol 16。今次未重測跨機／WAN 網絡互通。
- 0.2.117 ZIP 通過 unzip -t，解壓 App 通過 codesign --verify --deep --strict，執行檔版本及 CFBundleShortVersionString 均為 0.2.117。
- 測試程序已正常結束，冇改玩家設定、冇開常駐服務。

成品：`out/diygamelab-0.2.117/diygamelab-spikeout-recomp-0.2.117-macos-arm64.zip`。
