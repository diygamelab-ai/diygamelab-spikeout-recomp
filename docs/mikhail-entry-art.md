# Mikhail 入場圖、選角及 Continue（本機 0.2.119）

## 基底及交付範圍

分支 `codex/mikhail-entry-art-0.2.115` 從 0.2.115／`4d5176b` 建立，之前提交 `d8818c6` 為 0.2.117 選角預覽。今次版本為 0.2.119，冇合入 0.2.116 功能線。只留本機，未推送、未開 PR、未建立遠端 tag／Release。

- 入場畫面自己係 Mikhail 時，使用已確認嘅修正版全身圖。隊友身份已確認係 Mikhail 時，按原遊戲同局清單、順序、位置及尺寸表顯示已確認大頭照；支援一至三名隊友。
- **用戶於本輪明確接受限制：中途加入者未收到可靠 Mikhail 身份時保留原生隊友圖。** 原有 DIY 只喺關卡快照還原後補齊部分身份，唔能夠靠 White 佔位圖推斷，亦唔將 White 自動當 Mikhail。今次冇加角色身份通訊，冇改原作者同步流程／協定。
- 普通／聖誕選角及死後 Continue 均用同一張無帽大頭照，保留原生金框、名字、確認閃色及時間。活動 3D 模型／遊戲角色聖誕帽不屬靜態照片修改。
- DIY 選角清底保留現有前景，包括原生新玩家加入提示；入場圖片本身在 3D 之上，另從原有文字圖層讀取及保留標題、連線字幕、YOU／隊友標示、載入進度。

## 擁有權界線

修改限於已有 DIY 自訂角色／圖片 patch 區塊及新 DIY 檔案；原作者原有繪圖運算、Network Play 通訊、錄製、遊戲規則均不修改。新增只供畫面使用嘅 observer cache，不寫入 guest 遊戲資料，不改 save／rollback 格式；載入狀態時清除 cache。選角新選擇優先於上一隻角色嘅殘留 actor，避免由 Mikhail 改揀 White 時仍顯示舊全身圖。

`TilegenRenderer::NativeArtPatch` 係既有 DIY 擴充。今次只喺該區增加 preserve_foreground 選項；冇改原作者 tile 解碼、圖層排序或光柵化。

## 資源及重現

- `assets/character-art/mikhail-selection.png`：用戶確認嘅頭部＋衫領透明原圖。
- `assets/character-art/mikhail-entry-fullbody.png`：用戶確認嘅持劍及額頭膚色修正版。
- `tools/diy-portrait-header.swift` 生成 144×144 選角 ARGB header。
- `tools/diy-entry-art-header.swift` 生成入場透明全身及頭像 header。原圖保留，編譯後無須額外安裝素材。
- `src/games/diy_mikhail_entry_art.hpp` 只讀原有同局清單及版面表，再產生 DIY 圖片 patch。
- 原生模型預覽工具 `tools/diy-mikhail-entry-preview.cpp` 留作本機研究；原生 frame dump、ROM、截圖、AI 提示詞及 QA logs 只喺 ignored out/，唔入 Git／發行包。

## 驗證與限制

- 重新編譯 spikeout-jit、gamerun-jit、核心測試及 DIY entry art 測試。
- 回歸涵蓋一／二／三名隊友原生位置、White 佔位圖不冒認、已有 Mikhail actor 身份、選角／Continue 聖誕開關一致、原生前景／broadcast 提示保留、重新揀 White。
- 本機兩個原生 linked cabinets 重播：自己 Mikhail 全身、原生文字／載入進度及未知隊友身份 fallback；GPU／software 兩路均執行，唔聲稱逐像素一致。
- 真實死亡後投幣 Continue 選角截圖確認無帽大頭照；普通聖誕選角另有截圖。
- 原作者錄製邊界檢查及核心 CTest 執行結果以 `out/entry-art-0.2.118/ctest.log` 為準。
- 今次冇跨實體機／WAN 互通驗收；多人版面屬本機測試，未知身份 fallback 係用戶確認嘅交付範圍。

成品：`out/diygamelab-0.2.119/diygamelab-spikeout-recomp-0.2.119-macos-arm64.zip`。交付前核對 ZIP 完整性、解壓 App 簽署、執行檔版本及 CFBundleShortVersionString。

## 0.2.119：等待期間退回 White 圖修正

0.2.118 以原生圖片繪製呼叫更新 host cache，並在超過 6,000,000 CPU cycles 後停用替換；載入／rollback 亦會清除該 cache。原生入場畫面可以喺等待期間保持不變，唔需要持續重畫，所以呢個判斷會露返原本 White 佔位圖。

0.2.119 移除逾時／繪圖呼叫 observer，改讀原遊戲入場 renderer（0x12D18）本身使用嘅 RAM 狀態 0x10628C，值 1／2 代表仍在入場畫面，0 代表離開。只讀取，唔寫入該狀態；唔改原作者函式。原有本機 linked replay 逐幀核對：兩板狀態到 8029 為 2，8030 變 0；同載入結束一致。

回歸新增長等待、host cache 狀態還原，以及四名已確認 Mikhail 圖片同時保持不變，並驗證原生入場狀態歸零後停止替換。今次 QA logs 喺 out/entry-art-0.2.119/，原 0.2.118 紀錄保留。身份未確認時保留原生隊友圖嘅既定限制不變。

0.2.119 最後驗證：核心／圖片／原作者錄製邊界選定 CTest 3/3 通過；加入四角色案例後再跑 DIY entry art，10 個案例、0 failed checks。實際 linked replay 7400–8100 包括載入完成及 FIGHT；7600 保存再還原後，7700 兩個機台 PNG 與原重播逐 byte 相同（cmp 通過）。ZIP、解壓 App codesign、執行檔及 Info.plist 版本核對通過；程序全部退出，冇修改玩家設定。
