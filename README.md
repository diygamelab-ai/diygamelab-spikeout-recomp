# Spikeout Recomp — DIY Game Lab Edition

<img src="assets/icon/diygamelab.png" alt="DIY Game Lab Logo" width="112">

[繁體中文](#繁體中文) · [English](#english)

## 繁體中文

DIY Game Lab 版是 [tastyrepublic / donfy 的 Spikeout Recomp](https://github.com/tastyrepublic/spikeout-recomp) 的社區分支。本頁操作與新截圖對應 **0.2.122**；下載請以[發行頁面已公開的版本](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/releases)為準。本分支以[原作者 v0.2.1](https://github.com/tastyrepublic/spikeout-recomp/releases/tag/v0.2.1) 為基礎。線上房間沿用原作者的遊戲大廳。玩家帳戶、好友和隊伍語音由 DIY Game Lab 提供。以下保留英文選單名稱，方便在遊戲中查找。按 **Esc** 開啟暫停選單。用方向鍵或控制器方向鍵移動，按 **Enter** 或 **A** 選擇，按 **Esc** 或 **B** 返回。

<img src="docs/images/diy-menu-0.2.122/pause-menu-zh.png" alt="0.2.122 繁體中文暫停選單與語言切換" width="440">

**選單語言：**最上方的 **Language / 語言** 可即時切換英文及繁體中文，選擇會保存；全新設定預設為英文。下文保留英文選單名稱，方便對照。

**原有快捷操作：**按 **Esc**，或控制器的 **Back / Select + Start**、**Guide**、**觸控板按下**開啟選單。觀戰時可用 **← / →** 或控制器 **LB / RB** 切換機台。Controls 中額外的 **Menu** 按鈕預設未綁定，原有開選單方式仍可使用。

### 1. 下載、安裝與便攜模式

1. 在 [DIY Game Lab 發行頁面](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/releases) 選擇已發佈的 Mac（Apple 晶片，macOS 26.0 或以上）或 Windows 10／11 x64 ZIP。也可以按文末的指引從原始碼建置。
2. 解壓縮整個 ZIP。Mac 開啟 `Spikeout Local Multiplayer.app`，Windows 開啟 `spikeout.exe`。首次啟動時選擇自行準備的 `spikeofe.zip` ROM。
3. Windows 可以將整個解壓縮目錄複製到另一臺電腦。預設使用當前 Windows 帳戶的 AppData 保存玩家資料。如果希望設定、存檔和快取隨程式目錄一起移動，請在程式旁新建一個空白的 `portable.txt`，然後啟動。已有的 AppData 資料不會自動遷移。
4. 直接從 App 或執行檔啟動時，如需重新編譯已選 ROM，在暫停選單選擇 **Prepare game again**。遊戲會重新啟動，清除該 ROM 的編譯快取並重新準備，沿用同一個 ROM。

<img src="docs/images/diy-menu-0.2.95/prepare-game.jpg" alt="暫停選單中的 Prepare game again 選項" width="640">

### 2. 同一臺電腦開四個玩家視窗

1. 每位玩家各啟動一次 `Launch Multiplayer.command`（Mac）或 `Launch Multiplayer.cmd`（Windows）。最多四個獨立玩家視窗，關掉一個即可騰出名額。
2. 依次點擊各自的視窗，按一下該玩家控制器上的按鈕，再鬆開。每個視窗使用自己的控制器、設定、存檔和編譯快取。需要更換控制器時，在對應視窗開啟 **Controls → Re-pair controller** 並重新配對。
3. 一個視窗開啟 **Network play → Host a game**，將 **Where** 設為 **This network** 後選擇 **Start hosting**。其他視窗透過 **Network play → Join a game** 加入附近的房間。

<img src="docs/images/diy-menu-0.2.122/controls.png" alt="Controls 選單顯示 Device 和鍵盤按鍵設定" width="440">

#### 一鍵操作

在 **Controls → Device** 選擇鍵盤或控制器，再選擇要綁定的動作並按下新按鍵。選中已綁定的動作時，按 **Delete** 或控制器的 **Y** 可清除設定。

**DIY 新增功能的鍵盤及控制器快捷鍵全部預設未綁定（None）**，包括以下一鍵動作、Bot 指令及 Push-to-talk。請先自行設定；原作者的基本遊戲操作及既有系統快捷鍵保持原樣。按鍵衝突會依照實際使用該控制器的玩家判定，P2 的綁定不會錯誤阻擋 P1。

升級至 0.2.122 會保留設定檔已保存的自訂綁定，不再自動把 F4 改為 B，亦不會因舊預設標記清除 RB／R3。舊版未寫出的綁定或已被清除的設定無法自動還原，需要自行重新設定。

| 動作 | 效果 |
| --- | --- |
| **Sheathe / Draw sword** | 讓 Mikhail 收劍／拔劍。 |
| **Lightning (B+C+J)** | 按住一個按鍵，同時輸入 **Beat**、**Charge** 和 **Jump**。 |
| **Thank you** | 一鍵做出道謝動作。 |
| **Sorry** | 一鍵做出道歉動作。 |
| **SP taunt** | 一鍵做出街機版挑釁動作，消耗一件 **Special Item**。 |

<img src="docs/images/diy-menu-0.2.122/controls-shortcuts.png" alt="0.2.122 Controls 的新增一鍵動作全部預設未綁定" width="640">

### 3. Network Play、Arcade Link 與房間設定

**Network Play**：開啟 **Network play → Host a game** 建立房間，或開啟 **Network play → Join a game** 選擇房間。使用房間代碼時，在加入頁面選擇 **Join by code**。房主準備好後選擇 **Start game**。

<img src="docs/images/diy-menu-0.2.95/network-host.jpg" alt="Host a game 畫面，Where 設為 This network" width="440">

**Arcade Link**：開啟 **Network play → Arcade link → Host a room** 建立房間。其他玩家在 **Arcade link** 頁面選擇房間，或使用 **Join by code**。所有玩家在自己的座位選擇準備就緒後，房主選擇 **START**。此模式使用直接連接，適合區域網路或低延遲連接，開局後不能加入。

<img src="docs/images/diy-menu-0.2.95/arcade-link.jpg" alt="Arcade link 畫面，提供 Host a room 與 Join by code" width="440">

**私人房碼**可直接用鍵盤輸入，也可用畫面上的字母格。用 **Ctrl+V** 貼上，Mac 可用 **Cmd+V**。Network Play 和 Arcade Link 的 **Join by code** 均支援這些操作。

<img src="docs/images/diy-menu-0.2.95/join-by-code.jpg" alt="Join by code 畫面顯示鍵盤輸入、貼上和畫面字母格" width="640">

**區域網路**的 Network Play 和 Arcade Link 房間關閉後會從清單移除。若房間廣播失敗，房主會看到提示。0.2.95 亦修正關閉 rollback 時的同步問題，改善單板模式等候輸入的處理。

預設的 **Original** 普通房無需 DIY Game Lab 帳戶，沿用協定 16，可與原作者 v0.2.1 互相開房、加入及開局。

選中房間後，**Back** 下方會在資料可取得時顯示房主／玩家名稱及 DIY 遊戲版本。房間列的 **DIY v… only** 是角色規則相容限制，不等於房主的遊戲版本。房主與大廳失去連線後會嘗試自動重新登記房間；如獲派新房碼，畫面會更新。

<img src="docs/images/diy-menu-0.2.122/room-list.png" alt="0.2.122 本機測試房間列表，Back 下方顯示房主遊戲版本" width="640">

| 設定 | 用途 |
| --- | --- |
| **Players** | 設定房間座位數，範圍為 2 至 4。真人與電腦隊友共用這些座位。 |
| **Where** | **This network** 在區域網路內發現房間。**Internet (listed)** 將房間列在線上大廳。**Internet (private)** 透過房間代碼邀請玩家。 |
| **Course** | **Original** 使用原版路線。選擇 **Christmas course** 後，房間只接受支援相同聖誕地圖的版本。 |
| **Who can join** | 預設的 **All compatible versions** 允許相容版本加入。**DIY Game Lab only** 要求相同角色規則，並開放在房內使用 Mikhail。 |
| **Network play → Player name** | 設定與原作者版相容的對局暱稱。好友申請使用註冊時設定的帳戶名稱。 |
| **Network play → Display name (optional)** | 登入 Player Account 後，可另設中文、日文、法文等對局顯示名，適用於 Network Play 和 Arcade Link。使用 DIY Game Lab 版的訪客也能看到其他玩家的多語言顯示名。原作者版會顯示 **Player name**。留空時使用 **Player name**。 |

<img src="docs/images/diy-menu-0.2.95/network-play.jpg" alt="0.2.95 Network play 選單分開顯示 Player name 和 Display name (optional)" width="520">

#### 房主管理

Network Play 房主首次打開房間頁即會看到 **Remove player**。登入 **Player Account** 後，等其他真人或 Bot 入座，再選擇要移除的對象。開局後可透過 **Your room → Remove player** 操作，其餘玩家可繼續。同版本房可由新玩家中途補位。有舊版玩家同房時，沿用原有席位接管流程。Arcade Link 支援開局前移除。

<img src="docs/images/diy-menu-0.2.95/remove-player.jpg" alt="Network Play 房主首次打開等候室時已看到 Remove player" width="640">

### 4. 電腦隊友（Bot）

進入有空位的房間，開啟 **Bot settings → Open Bot**，選擇格鬥角色，等待 **Bot 1–3** 顯示入座後再開局。**Arcade Link** 必須在開局前加入 Bot。**Network Play** 開局後仍可讓 Bot 加入從未使用過的機位。一名真人最多可帶三名 Bot，房間總人數最多四名。

<img src="docs/images/diy-menu-0.2.122/bot-settings.png" alt="0.2.122 Bot settings，所有指令快捷鍵預設未綁定" width="440">

在 **Bot settings** 選擇一項指令或選取 Bot 的快捷鍵，再按鍵盤按鍵或已配對控制器的按鈕進行綁定。按 **Delete** 或控制器 **Y** 清除該項快捷鍵。在遊戲中關閉選單後使用快捷鍵。

| 設定 | 預設鍵盤／控制器快捷鍵 | 用途 |
| --- | --- | --- |
| **Follow me** | 未綁定 | 讓已選 Bot 跟隨你。 |
| **Hold here** | 未綁定 | 讓已選 Bot 留在當前區域並攻擊附近的敵人。 |
| **Fight freely** | 未綁定 | 讓已選 Bot 自行尋找並攻擊敵人。 |
| **Go ahead** | 未綁定 | 讓已選 Bot 前進到你前方。 |
| **Cycle Bots** | 未綁定 | 在你控制的 Bot 之間輪換，並可切換到全選。 |
| **Select P2 / P3 / P4** | 未綁定 | 選中由你控制且佔用對應玩家座位的 Bot。 |
| **Select all my Bots** | 未綁定 | 選中你控制的所有 Bot，後續指令將同時發送給它們。 |

**train Bots** 位於 **Select all my Bots** 下一項，控制 Network Play 訓練發送，預設 **On**；下一項 **Single train Bots** 獨立控制單機訓練，預設 **Off**。兩項均可自行切換，獨立於 **Send reports**。

Network Play 繼續使用原作者原有錄製；DIY 訓練開關控制訓練資料發送，不控制原有錄製器。符合條件的訓練資料會以加密形式傳送給 DIY Game Lab。整理及加密延後至完局／閒置後處理，新收集的 Network Play 訓練資料於下次啟動後排程上傳。

<img src="docs/images/diy-menu-0.2.122/train-bots.png" alt="0.2.122 Network Play 訓練開啟、單機訓練關閉" width="640">

### 5. Network Play 與 Arcade Link 隊伍語音

1. 按照[玩家帳戶](#6-玩家帳戶好友與隱私)一節完成註冊、驗證與登入。語音使用獨立的轉送連接，即使在區域網路遊戲中也需要連接 DIY Game Lab 服務。
2. 加入支援語音的 **Network Play** 或 **Arcade Link** 房間。在 **Sound** 中將 **Voice chat** 設為 **On**，再選擇 **Voice mode**。離開選單後，使用語音快捷鍵通話。
3. **Push-to-talk 的鍵盤及控制器預設均為未綁定（None）**。先到 **Controls → Push-to-talk** 設定快捷鍵。遊戲內的麥克風圖示顯示語音活動。遇到問題可以先檢查作業系統的麥克風使用權限，再用 **Microphone test** 檢查輸入。

<img src="docs/images/diy-menu-0.2.122/push-to-talk.png" alt="0.2.122 Push-to-talk 預設 None，需自行設定" width="640">

<img src="docs/images/diy-menu-0.2.95/voice-settings.jpg" alt="Sound 選單中 Voice chat 已開啟，Voice mode 為 Hold" width="440">

| 設定 | 用途 |
| --- | --- |
| **Sound → Voice chat** | 開啟語音接收和麥克風快捷鍵。關閉會停止接收隊伍語音和使用麥克風。 |
| **Sound → Voice mode** | **Hold** 為按住說話、鬆開關閉。**Toggle** 為按一次開啟、再按一次關閉。兩種模式均只發送檢測到的語音。 |
| **Sound → Voice volume** | 只調整收到的隊友語音。範圍為 0–200%，100% 為預設音量。 |
| **Controls → Push-to-talk** | 先在 **Device** 選鍵盤或控制器，再在 **Push-to-talk** 設定語音快捷鍵。按 **Delete** 或控制器 **Y** 清除。 |
| **Controls → Microphone test** | 按住快捷鍵並說話，查看麥克風輸入。測試可單人進行，聲音留在本機。 |
| **Sound → Voice access** | 查看帳戶及房間語音連接狀態。同一帳戶的語音被另一臺設備佔用時，可使用 **Reset voice access** 並確認。重置可能影響該設備上的語音。 |

### 6. 玩家帳戶、好友與隱私

#### 註冊與登入

1. 按 **Esc** 開啟暫停選單，再選擇 **Player account → Sign up**。遊戲會在瀏覽器開啟 DIY Game Lab 註冊頁面。
2. 填寫 **Email**、**Player account name**、**Password** 和 **Confirm password**，然後按 **Create account**。無需邀請碼。帳戶名稱註冊後無法更改。登入時使用電子郵件地址，好友則使用你的帳戶名稱來搜尋你。
3. 打開驗證郵件的連結，並在瀏覽器按 **Confirm email**。如未收到郵件，先查看垃圾郵件資料夾，也可從遊戲選擇 **Resend verification email** 重新寄送。
4. 回到遊戲，在 **Player account → Sign in** 輸入已驗證的電子郵件地址，按 **Enter**，再輸入密碼並按 **Enter**。成功後可使用好友及語音。要登出時選 **Sign out**，忘記密碼時選 **Forgot password**。

<img src="docs/images/diy-menu-0.2.95/player-account.jpg" alt="Player account 選單中選擇 Sign up" width="440">

<img src="docs/images/diy-menu-0.2.95/signup-form.jpg" alt="空白註冊表單，欄位為電子郵件地址、帳戶名稱、密碼和確認密碼" width="360">

#### 好友與隱私設定

1. 登入後開啟 **Friends → Add friend**，輸入對方的固定帳戶名稱，區分大小寫。對方在 **Friends** 選擇請求並按 **Accept** 後成為好友。
2. 選擇好友可設定上線通知、移除或封鎖。**Friends → Recently played** 顯示最近 30 天內與你一起遊玩並向你共享帳戶名稱的玩家，最多 100 人。可以從該列表發送或接受好友邀請。

| 設定 | 用途 |
| --- | --- |
| **Player account → Account name** | 查看註冊時設定的固定帳戶名稱。 |
| **Player account → Name visibility** | **Everyone** 向所有人顯示帳戶名稱，**Friends** 只向好友顯示，**Hidden** 隱藏。 |
| **Player account → Show online to friends** | 單獨控制好友能否看到你在遊戲中的上線狀態。更新可能需要幾分鐘。 |
| **Friends → Online notifications** | 選擇一名好友，設定是否接收該名好友的上線通知。 |
| **Friends → Block / Unblock** | 在對應玩家的選單中封鎖對方。如要解除封鎖，可在 **Friends** 選擇對應的 **Unblock** 項目。 |
| **Friends → Phone app / notifications** | 在瀏覽器中開啟可安裝的好友應用，用於管理好友和通知。 |

### 7. 遊戲狀態、音量與圖示

| 設定或顯示 | 用途 |
| --- | --- |
| **Display → Network status** | 顯示或隱藏遊戲內玩家狀態的詳細資訊，包括座位、連接狀態及當前模式可用的版本標記。 |
| **Sound → Volume** | 調整遊戲音效和音樂的整體音量。 |
| **Sound → Sound effects / Music** | 分別調整音效或音樂，最高 200%。隊伍語音使用獨立的 **Voice volume**。0.2.95 修正打擊聲延遲重播的問題。 |
| **DIY Game Lab 標誌與版本** | 應用圖示隨發行包提供。遊戲自動顯示當前版本，無需手動開啟。 |

Network Play 的血量條旁會顯示玩家網絡名稱，方便辨認自己及隊友；網絡名稱不等於已驗證的 Player Account 帳戶名稱。

<img src="docs/images/diy-menu-0.2.122/network-hud.png" alt="0.2.122 Network Play 實戰 HUD 顯示測試玩家名稱" width="640">

### 8. 友軍傷害紀錄與直播

- 登入後在暫停選單選擇 **Friendly fire**，可查看本機記錄的友軍命中和擊倒，並按玩家查看最近對局。遊戲中的數值繼續即時顯示，相關背景寫入及同步延後至完局後處理。
- Mac 與 Windows 發行包均附 FFmpeg。登入 **Player Account** 後，在 **Live settings** 填寫 **Stream URL**、**Stream key** 和 **Watching link**，再用 **Live stream** 從主選單開播。進房、選角、對戰和回到選單都可沿用同一場直播。
- 直播期間可調整版面、搖桿、插畫和獨立混音。背景音樂可用原版、關閉或選擇本機 MP3／WAV。房間語音和自己的麥克風可各自開關，預設關閉。解像度、推流地址、金鑰和觀看連結的改動在下次開播生效。

<img src="docs/images/diy-menu-0.2.95/live-stream.jpg" alt="主選單開啟 Live stream 後，遊戲列出開播前要完成的項目" width="640">

### 9. Mikhail、聖誕帽與聖誕地圖

- **Mikhail** 支援選角、Continue、收劍／拔劍、四種玩家配色及 Bot。登入 **Player Account** 後，在選角畫面將游標移過原有角色格的外側，即可翻到 Mikhail 那一頁。選人時會顯示全身 3D 預覽，確認時播放原生動畫及報名聲。實戰 HUD 顯示 Mikhail 專用的頭像、名字及隊友欄。Continue 選角也有專用肖像，確認時會播放報名聲。加入 Mikhail Bot 也要登入。連線時由房主在 **Who can join** 選擇 **DIY Game Lab only**。
  入場畫面另有 Mikhail 全身圖；隊友身份已確認時，按原遊戲順序及位置顯示隊友頭像。選角及 Continue 使用已確認的無帽大頭照。

<img src="docs/images/diy-menu-0.2.122/mikhail-entry.png" alt="0.2.122 實際渲染的 Mikhail 入場全身圖、隊友欄及原生連線提示" width="640">

- **聖誕帽** 預設開啟。可在 **Decorations → Christmas Decorations** 切換。設定在每部裝置獨立保存，無需登入。
- **聖誕地圖** 新增兩個區域。單人遊戲可在原版 Area 3 攻擊背後欄杆一次進入。連線遊戲先在 **Network play → Host a game → Course** 選擇 **Christmas course**，玩家要使用支援相同地圖的版本。Arcade Link 房主也可在 **Network play → Arcade link → Host a room → Course** 選擇 **Christmas course**。進入聖誕區域後，畫面會顯示即時雷達。0.2.95 修正海岸路側門意外觸發轉場，以及 **Continue** 後角色卡住的問題。普通房和聖誕房的重播分開存放在 `saves/` 和 `test-course-saves/`。

<img src="docs/images/diy-menu-0.2.95/mikhail.jpg" alt="可玩角色 Mikhail 戴上聖誕帽" width="640">

<img src="docs/images/diy-menu-0.2.95/decorations.jpg" alt="Decorations 選單中的 Christmas Decorations 開關" width="480">

<img src="docs/images/diy-menu-0.2.95/course-setting.jpg" alt="Host a game 畫面選擇 Christmas course" width="480">

<img src="docs/images/diy-menu-0.2.95/christmas-course.jpg" alt="角色在聖誕關卡的聖誕樹旁迎戰" width="640">

<img src="docs/images/diy-menu-0.2.95/arcade-christmas.jpg" alt="Arcade Link 開房畫面的 Course 設為 Christmas course" width="640">

以下兩張截圖取自正式版 0.2.95。

<img src="docs/images/diy-menu-0.2.95/christmas-radar.jpg" alt="聖誕關卡戰鬥畫面，右下角顯示即時雷達" width="640">

<img src="docs/images/diy-menu-0.2.95/mikhail-select.jpg" alt="Mikhail 選角頁顯示全身 3D 預覽" width="640">

### 10. 回報問題

在暫停選單開啟 **Game → Report a problem**，用 **What happened** 描述情況。Network Play 開局後，玩家和觀戰者可直接從暫停選單選擇 **Report a problem**。

| 選項 | 用途 |
| --- | --- |
| **Send report to DIY Game Lab** | 私人傳送診斷報告。可選擇對局並附上加密重播，或用 **Send logs only** 只傳送診斷日誌。 |
| **Save as a zip** | 將診斷 ZIP 存在本機。可選擇一場有可用重播的 Network Play 對局，或選擇 **Save without replay**。附上的重播會加密。 |
| **Send to GitHub** | 先選擇 **Log in to GitHub**。說明及診斷文字會公開到 [DIY Game Lab GitHub Issues](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/issues)。 |

自動私人回報沿用 `settings.ini` 的 `send_reports` 設定。可在 **Game → Game folder** 找到該檔案，退出遊戲後設定 `send_reports = 2` 啟用，或設為 `0` 關閉。啟用後，Network Play 遇到 **Communication error** 會安排自動私人回報，相關重播／快照整理及加密延後至完局／閒置後處理。上傳失敗時會保留原報告，稍後重試。對局 ID 由房間 ID 和局數組成，方便配對同一局的回報。每位玩家有獨立案件編號，通知電郵會列出對局 ID 和座位。後台收到後，右上角會顯示 **Problem report sent** 約四秒，每份回報顯示一次。關閉自動回報後仍可手動回報。

<img src="docs/images/diy-menu-0.2.95/report.jpg" alt="Report a problem 選單顯示私人回報、公開 GitHub 回報及本機 ZIP" width="640">

### 11. 在遊戲內更新

1. 如果舊版本不支援 DIY Game Lab 遊戲內更新，請在[發行頁面](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/releases)手動下載並解壓已公開的對應平台版本。
2. 在 **Game → Check for updates** 開啟啟動時檢查。當有新版本時，暫停選單會顯示 **Version … is out**。
3. 離開連線房間後，選擇 **Install now**。下載和驗證完成後，選擇 **Restart as version …**。如果需要回到上一版，開啟 **Game → Go back to version …**。

### 建置與授權

[Mac 建置指引](docs/building-macos.md) · [Windows x64 建置及打包](docs/windows-release.md) · [原始項目與鳴謝](https://github.com/tastyrepublic/spikeout-recomp) · [GPL-3.0-only 許可證](LICENSE) · [參考資料](docs/REFERENCES.md)

## English

DIY Game Lab Edition is a community fork of [Spikeout Recomp by tastyrepublic / donfy](https://github.com/tastyrepublic/spikeout-recomp). The instructions and new screenshots on this page cover **0.2.122**. Download only versions published on the [Releases page](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/releases). This fork is based on [upstream v0.2.1](https://github.com/tastyrepublic/spikeout-recomp/releases/tag/v0.2.1). Online rooms use the original project's game lobby. DIY Game Lab provides player accounts, friends and team voice. Menu names below match the game. Press **Esc** to open the pause menu. Use the arrow keys or D-pad to move, **Enter** or **A** to select, and **Esc** or **B** to go back.

<img src="docs/images/diy-menu-0.2.122/pause-menu-en.png" alt="0.2.122 pause menu with Language selection" width="440">

**Menu language:** The first row, **Language / 語言**, switches immediately between English and Traditional Chinese and saves your choice. New settings default to English. Menu names below remain in English for reference.

**Original shortcuts:** Open the menu with **Esc**, or controller **Back / Select + Start**, **Guide**, or a **touchpad press**. Spectators can switch cabinets with **Left / Right** or controller **LB / RB**. The additional **Menu** button under Controls defaults to unbound; the original menu shortcuts remain available.

### 1. Download, installation and portable mode

1. Choose a published Mac (Apple silicon, macOS 26.0 or later) or Windows 10/11 x64 ZIP from the [DIY Game Lab Releases page](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/releases). You can also build from source using the guides at the end of this page.
2. Extract the entire ZIP. Open `Spikeout Local Multiplayer.app` on Mac or `spikeout.exe` on Windows. Select your own `spikeofe.zip` ROM on first launch.
3. On Windows, you can copy the entire extracted folder to another PC. Player data uses the current Windows account's AppData by default. To keep settings, saves and caches with the program, create an empty `portable.txt` beside the executable before launching. Existing AppData files are not moved automatically.
4. When launched directly from the app or executable, you can rebuild the selected ROM’s translation. Choose **Prepare game again** in the pause menu. The game restarts, clears that ROM’s translation cache, and repeats preparation using the same ROM.

<img src="docs/images/diy-menu-0.2.95/prepare-game.jpg" alt="Prepare game again in the pause menu" width="640">

### 2. Four player windows on one computer

1. Run `Launch Multiplayer.command` (Mac) or `Launch Multiplayer.cmd` (Windows) once per player. Up to four independent player windows can be open. Close one to free a slot.
2. Focus each player's window in turn, then press and release a button on that player's controller. Each window has its own controller, settings, saves and translation cache. To change a controller, open **Controls → Re-pair controller** in that window and pair again.
3. In one window, open **Network play → Host a game**, set **Where** to **This network**, and select **Start hosting**. Join the nearby room from the other windows via **Network play → Join a game**.

<img src="docs/images/diy-menu-0.2.122/controls.png" alt="Controls menu showing Device and keyboard bindings" width="440">

#### One-button controls

Choose a keyboard or controller under **Controls → Device**, select an action, and press the key or button you want to assign. To clear a selected binding, press **Delete** or **Y** on the controller.

**All keyboard and controller shortcuts for DIY-added features default to unbound (None)**, including the actions below, Bot commands and Push-to-talk. Assign them before use. The original basic gameplay controls and existing system shortcuts are retained. Conflicts are checked against the player using the controller that produced the input, so P2 bindings do not incorrectly block P1.

Upgrading to 0.2.122 preserves custom bindings saved in the settings file. F4 is no longer automatically changed to B, and legacy-default migration no longer clears RB/R3. Bindings omitted or already cleared by an older version cannot be recovered automatically; assign them again if needed.

| Action | Effect |
| --- | --- |
| **Sheathe / Draw sword** | Sheathe or draw Mikhail’s sword. |
| **Lightning (B+C+J)** | Hold one key or button to press **Beat**, **Charge**, and **Jump** together. |
| **Thank you** | Perform the thank-you gesture with one press. |
| **Sorry** | Perform the apology gesture with one press. |
| **SP taunt** | Perform the arcade taunt with one press. It uses one **Special Item**. |

<img src="docs/images/diy-menu-0.2.122/controls-shortcuts.png" alt="0.2.122 Controls with all DIY one-button actions unbound" width="640">

### 3. Network Play, Arcade Link and room settings

**Network Play**: Open **Network play → Host a game** to create a room or **Network play → Join a game** to choose one. To use a room code, choose **Join by code** on the join page. The host selects **Start game** when ready.

<img src="docs/images/diy-menu-0.2.95/network-host.jpg" alt="Host a game with Where set to This network" width="440">

**Arcade Link**: Open **Network play → Arcade link → Host a room** to create a room. Other players select the room on the **Arcade link** page or use **Join by code**. Each player marks their own seat ready, then the host selects **START**. This mode uses direct connections suited to a LAN or low-latency links. Players cannot join after the start.

<img src="docs/images/diy-menu-0.2.95/arcade-link.jpg" alt="Arcade link menu with Host a room and Join by code" width="440">

Type a **private room code** on the keyboard or pick its letters on screen. Paste with **Ctrl+V** or **Cmd+V** on Mac. Both Network Play and Arcade Link support these controls in **Join by code**.

<img src="docs/images/diy-menu-0.2.95/join-by-code.jpg" alt="Join by code screen with keyboard input, paste instructions, and on-screen letters" width="640">

On a **LAN**, Network Play and Arcade Link rooms are removed from the list when they close. The host sees a message if the LAN broadcast fails. Version 0.2.95 also fixes a sync issue with rollback off and improves how single-board mode waits for input.

Default **Original** rooms use protocol 16 and remain compatible with upstream v0.2.1 for hosting, joining and starting games. A DIY Game Lab account is optional for ordinary play.

When available, the selected room’s host/player names and DIY game versions appear below **Back**. A **DIY v… only** room label identifies the fighter-rules compatibility requirement, not the host’s game version. A host disconnected from the lobby attempts to register its room again automatically; the display updates if a replacement room code is issued.

<img src="docs/images/diy-menu-0.2.122/room-list.png" alt="0.2.122 local test room list with the host game version below Back" width="640">

| Setting | Purpose |
| --- | --- |
| **Players** | Sets the room size from 2 to 4. Human players and Bots share these seats. |
| **Where** | **This network** advertises the room on the LAN. **Internet (listed)** lists it in the online lobby. **Internet (private)** lets you share the room code with invited players. |
| **Course** | **Original** uses the arcade route. **Christmas course** requires clients with matching Christmas map data. |
| **Who can join** | **All compatible versions**, the default, allows compatible builds to join. **DIY Game Lab only** requires matching fighter rules and enables Mikhail in that room. |
| **Network play → Player name** | Sets your match nickname for compatibility with the upstream build. Friend requests use the account name chosen at registration. |
| **Network play → Display name (optional)** | Sign in to set a separate display name in Chinese, Japanese, French or other languages for Network Play and Arcade Link. Guests using the DIY Game Lab build can see other players’ multilingual names. Upstream builds display **Player name**. An empty display name also uses **Player name**. |

<img src="docs/images/diy-menu-0.2.95/network-play.jpg" alt="0.2.95 Network play menu with separate Player name and optional Display name settings" width="520">

#### Host controls

A Network Play host sees **Remove player** when first opening the waiting room. Sign in to **Player Account**, wait for a player or Bot to take a seat, then select whom to remove. During a match, open **Your room → Remove player**. The remaining players can continue. A new player can take the freed seat in same-version rooms. Rooms with older clients use the original seat takeover flow. Arcade Link supports removal before the game starts.

<img src="docs/images/diy-menu-0.2.95/remove-player.jpg" alt="Remove player visible on the host’s first Network Play waiting-room screen" width="640">

### 4. Bot teammates

Enter a room with a free seat, open **Bot settings → Open Bot**, select a fighter, and wait for **Bot 1–3** to show that a seat has been taken before starting. Add **Arcade Link** Bots before the game starts. **Network Play** can also fill a never-used cabinet after the start. One human player can bring up to three Bots, with four seats in total.

<img src="docs/images/diy-menu-0.2.122/bot-settings.png" alt="0.2.122 Bot settings with all command shortcuts unbound" width="440">

In **Bot settings**, select a command or selection shortcut, then press a keyboard key or a button on the paired controller to bind it. Press **Delete** or controller **Y** to clear that binding. Use the shortcuts during play with the menu closed.

| Setting | Default keyboard / controller shortcut | Purpose |
| --- | --- | --- |
| **Follow me** | Unbound | Tells selected Bots to follow you. |
| **Hold here** | Unbound | Tells selected Bots to stay in the area and attack nearby enemies. |
| **Fight freely** | Unbound | Lets selected Bots find and attack enemies on their own. |
| **Go ahead** | Unbound | Tells selected Bots to advance ahead of you. |
| **Cycle Bots** | Unbound | Cycles through the Bots you control, including the select-all option. |
| **Select P2 / P3 / P4** | Unbound | Selects your Bot in the corresponding player seat. |
| **Select all my Bots** | Unbound | Selects every Bot you control so subsequent commands apply to all of them. |

**train Bots**, immediately after **Select all my Bots**, controls Network Play training delivery and defaults to **On**. The next row, **Single train Bots**, independently controls solo training and defaults to **Off**. Both can be changed and are separate from **Send reports**.

Network Play retains the original author’s recorder. The DIY training switches control training delivery, not that recorder. Eligible training data is sent to DIY Game Lab in encrypted form. Preparation and encryption are deferred until after play or idle time; newly collected Network Play training data is scheduled for upload on a later launch.

<img src="docs/images/diy-menu-0.2.122/train-bots.png" alt="0.2.122 Network Play training on and single-player training off" width="640">

### 5. Team voice in Network Play and Arcade Link

1. Follow the [player accounts](#6-player-accounts-friends-and-privacy) section to register, verify your email and sign in. Voice uses a separate relay connection to the DIY Game Lab service, including in LAN games.
2. Join a voice-capable **Network Play** or **Arcade Link** room. In **Sound**, set **Voice chat** to **On**, then choose a **Voice mode**. Close the menu and use the voice shortcut to talk.
3. **Push-to-talk defaults to unbound (None) on both keyboard and controller.** Assign a shortcut under **Controls → Push-to-talk** first. The in-game microphone icon shows voice activity. If you have trouble, check your operating system’s microphone permission and use **Microphone test** to check input.

<img src="docs/images/diy-menu-0.2.122/push-to-talk.png" alt="0.2.122 Push-to-talk defaults to None and needs a binding" width="640">

<img src="docs/images/diy-menu-0.2.95/voice-settings.jpg" alt="Sound menu with Voice chat on and Voice mode set to Hold" width="440">

| Setting | Purpose |
| --- | --- |
| **Sound → Voice chat** | Enables voice playback and the microphone shortcut. Turning it off stops both team voice playback and microphone use. |
| **Sound → Voice mode** | **Hold** keeps the microphone enabled while you hold the shortcut. **Toggle** switches it on or off with each press. Both modes send only detected speech. |
| **Sound → Voice volume** | Adjusts the volume of received teammate voices only. The range is 0–200%, with 100% as the default. |
| **Controls → Push-to-talk** | Choose the keyboard or controller under **Device**, then set the voice shortcut under **Push-to-talk**. Press **Delete** or controller **Y** to clear it. |
| **Controls → Microphone test** | Hold the shortcut and speak to check microphone input. The solo test keeps audio on your device. |
| **Sound → Voice access** | Shows account and room voice connection status. If another device is using the account's voice access, select **Reset voice access** and confirm. This may affect voice on that device. |

### 6. Player accounts, friends and privacy

#### Registration and sign-in

1. Press **Esc**, then select **Player account → Sign up**. The game opens the DIY Game Lab registration page in your browser.
2. Fill in **Email**, **Player account name**, **Password** and **Confirm password**, then select **Create account**. No invitation code is needed. Your account name is permanent. Sign in with your email address. Friends use your account name to find you.
3. Open the link in your verification email and select **Confirm email** in the browser. If the email hasn't arrived, check your spam folder or use **Resend verification email** in the game.
4. Return to the game and choose **Player account → Sign in**. Enter your verified email address and press **Enter**, then enter your password and press **Enter** again. Once signed in, you can use friends and voice. Use **Sign out** to sign out or **Forgot password** to reset your password.

<img src="docs/images/diy-menu-0.2.95/player-account.jpg" alt="Sign up selected in the Player account menu" width="440">

<img src="docs/images/diy-menu-0.2.95/signup-form.jpg" alt="Empty registration form with email, account name, password and password confirmation" width="360">

#### Friends and privacy settings

1. After signing in, open **Friends → Add friend** and enter the other player's fixed account name, including its capitalization. The other player selects the request under **Friends** and chooses **Accept** to complete the request.
2. Select a friend to change online notifications, remove them or block them. **Friends → Recently played** lists up to 100 players from the past 30 days who played with you and shared their account name with you. You can send or accept requests from this list.

| Setting | Purpose |
| --- | --- |
| **Player account → Account name** | Shows the fixed account name chosen at registration. |
| **Player account → Name visibility** | **Everyone** shares the account name with all players. **Friends** shares it with friends only. **Hidden** hides it. |
| **Player account → Show online to friends** | Separately controls whether friends can see your in-game online status. Changes can take a few minutes. |
| **Friends → Online notifications** | Select a friend and choose whether to receive online notifications for that friend. |
| **Friends → Block / Unblock** | Open the player's menu to block them. To unblock, select the corresponding **Unblock** item under **Friends**. |
| **Friends → Phone app / notifications** | Opens the installable friends app in your browser to manage friends and notifications. |

### 7. Game status, audio levels and icons

| Setting or display | Purpose |
| --- | --- |
| **Display → Network status** | Shows or hides detailed in-game player information, including seats, connection status and the version badges available in the current mode. |
| **Sound → Volume** | Adjusts the overall volume of game sound effects and music. |
| **Sound → Sound effects / Music** | Adjusts effects or music separately, up to 200%. Team voice has its own **Voice volume** setting. Version 0.2.95 fixes hit sounds replaying after a delay. |
| **DIY Game Lab logo and version** | The app icon comes with the release package. The game shows its current version automatically. |

Network Play shows network player names beside the health bars to identify you and your teammates. A network name is not a verified Player Account username.

<img src="docs/images/diy-menu-0.2.122/network-hud.png" alt="0.2.122 Network Play combat HUD showing test player names" width="640">

### 8. Friendly-fire history and streaming

- After signing in, open **Friendly fire** in the pause menu to view locally recorded friendly hits and knockouts, including recent match results by player. In-game totals continue to update immediately; related background writes and synchronization are deferred until after the match.
- Both Windows and Mac packages include FFmpeg. Sign in to **Player Account**, then enter a **Stream URL**, **Stream key** and **Watching link** under **Live settings**. Use **Live stream** to start from the main menu. The same stream can continue through room menus, character select and matches.
- While live, change the layout, joystick, artwork and independent audio mix. Choose original music, silence or a local MP3/WAV track. Room voice and your microphone have separate switches, both off by default. Changes to the resolution, stream URL, key and watching link apply the next time you start a stream.

<img src="docs/images/diy-menu-0.2.95/live-stream.jpg" alt="Live stream opened from the main menu, showing what is needed to start" width="640">

### 9. Mikhail, Santa hats and the Christmas course

- **Mikhail** supports character selection, Continue, drawing and sheathing his sword, four player colours and Bots. Sign in to **Player Account**, then move past the outside edge of the character grid to reach Mikhail. Adding a Mikhail Bot also requires signing in. For online play, the host selects **DIY Game Lab only** under **Who can join**. The selection screen shows a full-body 3D preview with a native confirmation animation and name callout. Mikhail has his own portrait, name, and teammate display in the in-game HUD. His **Continue** selection has its own portrait and plays his name when confirmed.
  The entry screen also has full-body Mikhail artwork. When teammate identities are confirmed, portraits follow the original game’s order and positions. Fighter selection and Continue use the approved hat-free portrait.

<img src="docs/images/diy-menu-0.2.122/mikhail-entry.png" alt="Mikhail entry artwork, teammate area and native joining message rendered by 0.2.122" width="640">

- **Santa hats** are on by default. Toggle them under **Decorations → Christmas Decorations**. Each device remembers its own setting and no account is needed.
- **Christmas course** adds two areas. In solo play, hit the back railing once in the original Area 3 to enter. For Network Play, select **Christmas course** under **Host a game → Course**. Players need a build with matching course data. Arcade Link hosts can also pick **Christmas course** under **Network play → Arcade link → Host a room → Course**. A live radar appears in the Christmas areas. Version 0.2.95 fixes an unintended transition at the coastal side gate and characters getting stuck after **Continue**. Original and Christmas room replays go to `saves/` and `test-course-saves/`, respectively.

<img src="docs/images/diy-menu-0.2.95/mikhail.jpg" alt="Playable Mikhail wearing a Santa hat" width="640">

<img src="docs/images/diy-menu-0.2.95/decorations.jpg" alt="Christmas Decorations switch in the Decorations menu" width="480">

<img src="docs/images/diy-menu-0.2.95/course-setting.jpg" alt="Host a game menu with Christmas course selected" width="480">

<img src="docs/images/diy-menu-0.2.95/christmas-course.jpg" alt="A fighter facing an enemy beside a Christmas tree in the Christmas course" width="640">

<img src="docs/images/diy-menu-0.2.95/arcade-christmas.jpg" alt="Arcade Link host menu with Course set to Christmas course" width="640">

The following two screenshots are from the 0.2.95 release.

<img src="docs/images/diy-menu-0.2.95/christmas-radar.jpg" alt="Combat in the Christmas course with live radar in the lower-right corner" width="640">

<img src="docs/images/diy-menu-0.2.95/mikhail-select.jpg" alt="Mikhail’s character selection page with a full-body 3D preview" width="640">

### 10. Reporting a problem

Open **Game → Report a problem** in the pause menu and describe what happened under **What happened**. After a Network Play match starts, both players and spectators can choose **Report a problem** directly from the pause menu.

| Option | What it does |
| --- | --- |
| **Send report to DIY Game Lab** | Send diagnostics privately. Select a match to include its encrypted replay or choose **Send logs only** for a report with just diagnostic logs. |
| **Save as a zip** | Save a diagnostic ZIP locally. Choose a Network Play match with an available replay or choose **Save without replay**. Any attached replay is encrypted. |
| **Send to GitHub** | Select **Log in to GitHub** first. This publishes your description and diagnostic text on [DIY Game Lab GitHub Issues](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/issues). |

Automatic private reporting uses the `send_reports` value in `settings.ini`. Open **Game → Game folder** to find the file. Quit the game before setting `send_reports = 2` to enable it or `0` to turn it off. When enabled, a **Communication error** in Network Play schedules an automatic private report. Related replay/snapshot preparation and encryption are deferred until after play or idle time. If the upload fails, the game keeps the original report and retries later. The match ID combines the room ID and match number so reports from the same match can be grouped. Each player gets a separate case number, and the notification email shows the match ID and seat. After the server accepts a report, **Problem report sent** appears once in the upper-right corner for about four seconds. Manual reporting remains available when automatic reporting is off.

<img src="docs/images/diy-menu-0.2.95/report.jpg" alt="Report a problem menu with private reporting, public GitHub reporting, and local ZIP options" width="640">

### 11. In-game updates

1. If your older build cannot install DIY Game Lab updates, manually download and extract a published build for your platform from the [Releases page](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/releases).
2. Turn on **Game → Check for updates** to check at startup. When an update is available, the pause menu shows **Version … is out**.
3. Leave any online room before selecting **Install now**. After the download and verification finish, choose **Restart as version …**. To return to the previous version, open **Game → Go back to version …**.

### Building and licence

[Mac build guide](docs/building-macos.md) · [Windows x64 build and packaging guide](docs/windows-release.md) · [Upstream project and credits](https://github.com/tastyrepublic/spikeout-recomp) · [GPL-3.0-only licence](LICENSE) · [References](docs/REFERENCES.md)
