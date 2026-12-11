# Spikeout Recomp — DIY Game Lab Edition

<img src="assets/icon/diygamelab.png" alt="DIY Game Lab Logo" width="112">

[繁體中文](#繁體中文) · [English](#english)

## 繁體中文

DIY Game Lab 版是 [tastyrepublic / donfy 的 Spikeout Recomp](https://github.com/tastyrepublic/spikeout-recomp) 的社區分支。現行版本是 [DIY Game Lab v0.2.43](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/releases/tag/v0.2.43)，以[原作者 v0.2.1](https://github.com/tastyrepublic/spikeout-recomp/releases/tag/v0.2.1) 為基礎。線上房間沿用原作者的遊戲大廳。玩家帳戶、好友和隊伍語音由 DIY Game Lab 提供。以下保留英文選單名稱，方便在遊戲中查找。按 **Esc** 開啟暫停選單。用方向鍵或控制器方向鍵移動，按 **Enter** 或 **A** 選擇，按 **Esc** 或 **B** 返回。

<img src="docs/images/diy-menu/pause-menu.jpg" alt="0.2.43 暫停選單，包括 Network play、Player account、Friends、Sound、Controls 和 Bot settings" width="440">

### 1. 下載、安裝與便攜模式

1. 在 [DIY Game Lab 發行頁面](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/releases) 選擇已發佈的 Mac（Apple 晶片）或 Windows x64 ZIP。也可以按文末的指引從原始碼建置。
2. 解壓縮整個 ZIP。Mac 開啟 `Spikeout Local Multiplayer.app`，Windows 開啟 `spikeout.exe`。首次啟動時選擇自行準備的 `spikeofe.zip` ROM。
3. Windows 可以將整個解壓縮目錄複製到另一臺電腦。預設使用當前 Windows 帳戶的 AppData 保存玩家資料。如果希望設定、存檔和快取隨程式目錄一起移動，請在程式旁新建一個空白的 `portable.txt`，然後啟動。已有的 AppData 資料不會自動遷移。

### 2. 同一臺電腦開四個玩家視窗

1. 每位玩家各啟動一次 `Launch Multiplayer.command`（Mac）或 `Launch Multiplayer.cmd`（Windows）。最多四個獨立玩家視窗，關掉一個即可騰出名額。
2. 依次點擊各自的視窗，按一下該玩家控制器上的按鈕，再鬆開。每個視窗使用自己的控制器、設定、存檔和編譯快取。需要更換控制器時，在對應視窗開啟 **Controls → Re-pair controller** 並重新配對。
3. 一個視窗開啟 **Network play → Host a game**，將 **Where** 設為 **This network** 後選擇 **Start hosting**。其他視窗透過 **Network play → Join a game** 加入附近的房間。

<img src="docs/images/diy-menu/controls.jpg" alt="Controls 選單中可選擇輸入裝置，亦可設定 Push-to-talk 和執行 Microphone test" width="440">

### 3. Network Play、Arcade Link 與房間設定

**Network Play**：開啟 **Network play → Host a game** 建立房間，或開啟 **Network play → Join a game** 選擇房間。使用房間代碼時，在加入頁面選擇 **Join by code**。房主準備好後選擇 **Start game**。

<img src="docs/images/diy-menu/network-host.jpg" alt="Host a game 畫面，Where 設為 This network" width="440">

**Arcade Link**：開啟 **Network play → Arcade link → Host a room** 建立房間。其他玩家在 **Arcade link** 頁面選擇房間，或使用 **Join by code**。所有玩家在自己的座位選擇準備就緒後，房主選擇 **START**。此模式使用直接連接，適合區域網路或低延遲連接，開局後不能加入。

<img src="docs/images/diy-menu/arcade-link.jpg" alt="Arcade link 畫面，提供 Host a room 與 Join by code" width="440">

普通遊戲連接無需 DIY Game Lab 帳戶。Network Play 使用遊戲協定 16，加入前請確認雙方的遊戲版本相容。

| 設定 | 用途 |
| --- | --- |
| **Players** | 設定房間座位數，範圍為 2 至 4。真人與電腦隊友共用這些座位。 |
| **Where** | **This network** 在區域網路內發現房間。**Internet (listed)** 將房間列在線上大廳。**Internet (private)** 透過房間代碼邀請玩家。 |
| **Who can join** | 預設的 **All compatible versions** 允許相容版本加入。**Voice-capable versions** 只允許支援當前模式語音功能的版本加入。此設定只檢查客戶端是否支援語音。 |
| **Network play → Player name** | 設定與原作者版相容的對局暱稱。好友申請使用註冊時設定的帳戶名稱。 |
| **Network play → Display name (optional)** | 登入 Player Account 後，可另設中文、日文、法文等對局顯示名，適用於 Network Play 和 Arcade Link。使用 DIY Game Lab 版的訪客也能看到其他玩家的多語言顯示名。原作者版會顯示 **Player name**。留空時使用 **Player name**。 |

<img src="docs/images/diy-menu/network-play.jpg" alt="0.2.43 Network play 選單分開顯示 Player name 和 Display name (optional)" width="520">

#### 房主管理

登入 Player Account 的房主可透過 **Your room → Remove player** 移除真人或 Bot。Network Play 可在局中操作，其他玩家可繼續。移除 Bot 後可在 **Bot settings → Open Bot** 開新 Bot，接手同一機位、原有角色和對局狀態。Arcade Link 支援開局前移除。

### 4. 電腦隊友（Bot）

進入有空位的房間，開啟 **Bot settings → Open Bot**，選擇格鬥角色，等待 **Bot 1–3** 顯示入座後再開局。**Arcade Link** 必須在開局前加入 Bot。**Network Play** 開局後仍可讓 Bot 加入從未使用過的機位。一名真人最多可帶三名 Bot，房間總人數最多四名。

<img src="docs/images/diy-menu/bot-settings.jpg" alt="Bot settings 畫面，選中 Open Bot，並列出快捷鍵" width="440">

在 **Bot settings** 選擇一項指令或選取 Bot 的快捷鍵，再按鍵盤按鍵或已配對控制器的按鈕進行綁定。按 **Delete** 或控制器 **Y** 清除該項快捷鍵。在遊戲中關閉選單後使用快捷鍵。

| 設定 | 預設鍵盤鍵 | 用途 |
| --- | --- | --- |
| **Follow me** | **7** | 讓已選 Bot 跟隨你。 |
| **Hold here** | **8** | 讓已選 Bot 留在當前區域並攻擊附近的敵人。 |
| **Fight freely** | **9** | 讓已選 Bot 自行尋找並攻擊敵人。 |
| **Go ahead** | **0** | 讓已選 Bot 前進到你前方。 |
| **Cycle Bots** | **5** | 在你控制的 Bot 之間輪換，並可切換到全選。 |
| **Select P2 / P3 / P4** | 未設定 | 選中由你控制且佔用對應玩家座位的 Bot。 |
| **Select all my Bots** | 未設定 | 選中你控制的所有 Bot，後續指令將同時發送給它們。 |

### 5. Network Play 與 Arcade Link 隊伍語音

1. 按照[玩家帳戶](#6-玩家帳戶好友與隱私)一節完成註冊、驗證與登入。語音使用獨立的轉送連接，即使在區域網路遊戲中也需要連接 DIY Game Lab 服務。
2. 加入支援語音的 **Network Play** 或 **Arcade Link** 房間。在 **Sound** 中將 **Voice chat** 設為 **On**，再選擇 **Voice mode**。離開選單後，使用語音快捷鍵通話。
3. 預設是鍵盤 **B** 或按下控制器右搖桿。遊戲內的麥克風圖示顯示語音活動。遇到問題可以先檢查作業系統的麥克風使用權限，再用 **Microphone test** 檢查輸入。

<img src="docs/images/diy-menu/voice-settings.jpg" alt="Sound 選單中 Voice chat 已開啟，Voice mode 為 Hold" width="440">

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

<img src="docs/images/diy-menu/player-account.jpg" alt="Player account 選單中選擇 Sign up" width="440">

<img src="docs/images/diy-menu/signup-form.jpg" alt="空白註冊表單，欄位為電子郵件地址、帳戶名稱、密碼和確認密碼" width="360">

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
| **Sound → Sound effects / Music** | 分別調整音效或音樂，最高 200%。隊伍語音使用獨立的 **Voice volume**。 |
| **DIY Game Lab 標誌與版本** | 應用圖示隨發行包提供。遊戲自動顯示當前版本，無需手動開啟。 |

### 8. 友軍傷害紀錄與 YouTube 直播

- 登入後在暫停選單選擇 **Friendly fire**，可查看本機記錄的友軍命中和擊倒，並按玩家查看最近對局。
- 登入後在 **Live settings** 設定 YouTube 直播、解像度及自訂直播素材。設定完成後用 **Live stream** 開始。多視窗直播控制支援獨立玩家視窗與房間畫面。
- 右邊玩家 HUD 可完整顯示最多 32 字元的帳戶標籤。角色頭像下方改善了長名及多語言名稱的顯示，咪高峰與語音提示移到 **SUPER ATTACK** 旁。
- 此版本修正 Network Play 選單的滑鼠和觸控選取，為 **Your room** 補回 **Back**，並在重新準備遊戲時沿用已選 ROM。亦整合了原作者 v0.2.1 的寬螢幕雷達、Arcade Link 離房與按鈕標籤修正，以及單板模式加入和連線報告改善。

### 9. 在遊戲內更新

1. 如果舊版本不支援 DIY Game Lab 遊戲內更新，請手動下載並解壓 [v0.2.43](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/releases/tag/v0.2.43)。
2. 在 **Game → Check for updates** 開啟啟動時檢查。當有新版本時，暫停選單會顯示 **Version … is out**。
3. 離開連線房間後，選擇 **Install now**。下載和驗證完成後，選擇 **Restart as version …**。如果需要回到上一版，開啟 **Game → Go back to version …**。

### 建置與授權

[Mac 建置指引](docs/building-macos.md) · [Windows x64 建置及打包](docs/windows-release.md) · [原始項目與鳴謝](https://github.com/tastyrepublic/spikeout-recomp) · [GPL-3.0-only 許可證](LICENSE) · [參考資料](docs/REFERENCES.md)

## English

DIY Game Lab Edition is a community fork of [Spikeout Recomp by tastyrepublic / donfy](https://github.com/tastyrepublic/spikeout-recomp). The current [DIY Game Lab v0.2.43 release](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/releases/tag/v0.2.43) is based on [upstream v0.2.1](https://github.com/tastyrepublic/spikeout-recomp/releases/tag/v0.2.1). Online rooms use the original project's game lobby. DIY Game Lab provides player accounts, friends and team voice. Menu names below match the game. Press **Esc** to open the pause menu. Use the arrow keys or D-pad to move, **Enter** or **A** to select, and **Esc** or **B** to go back.

<img src="docs/images/diy-menu/pause-menu.jpg" alt="0.2.43 pause menu showing Network play, Player account, Friends, Sound, Controls and Bot settings" width="440">

### 1. Download, installation and portable mode

1. Choose a published Mac (Apple silicon) or Windows x64 ZIP from the [DIY Game Lab Releases page](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/releases). You can also build from source using the guides at the end of this page.
2. Extract the entire ZIP. Open `Spikeout Local Multiplayer.app` on Mac or `spikeout.exe` on Windows. Select your own `spikeofe.zip` ROM on first launch.
3. On Windows, you can copy the entire extracted folder to another PC. Player data uses the current Windows account's AppData by default. To keep settings, saves and caches with the program, create an empty `portable.txt` beside the executable before launching. Existing AppData files are not moved automatically.

### 2. Four player windows on one computer

1. Run `Launch Multiplayer.command` (Mac) or `Launch Multiplayer.cmd` (Windows) once per player. Up to four independent player windows can be open. Close one to free a slot.
2. Focus each player's window in turn, then press and release a button on that player's controller. Each window has its own controller, settings, saves and translation cache. To change a controller, open **Controls → Re-pair controller** in that window and pair again.
3. In one window, open **Network play → Host a game**, set **Where** to **This network**, and select **Start hosting**. Join the nearby room from the other windows via **Network play → Join a game**.

<img src="docs/images/diy-menu/controls.jpg" alt="Controls menu showing the input device, Push-to-talk and Microphone test" width="440">

### 3. Network Play, Arcade Link and room settings

**Network Play**: Open **Network play → Host a game** to create a room or **Network play → Join a game** to choose one. To use a room code, choose **Join by code** on the join page. The host selects **Start game** when ready.

<img src="docs/images/diy-menu/network-host.jpg" alt="Host a game with Where set to This network" width="440">

**Arcade Link**: Open **Network play → Arcade link → Host a room** to create a room. Other players select the room on the **Arcade link** page or use **Join by code**. Each player marks their own seat ready, then the host selects **START**. This mode uses direct connections suited to a LAN or low-latency links. Players cannot join after the start.

<img src="docs/images/diy-menu/arcade-link.jpg" alt="Arcade link menu with Host a room and Join by code" width="440">

Ordinary game connections work without a DIY Game Lab account. Network Play uses game protocol 16. Check that both builds are compatible before joining.

| Setting | Purpose |
| --- | --- |
| **Players** | Sets the room size from 2 to 4. Human players and Bots share these seats. |
| **Where** | **This network** advertises the room on the LAN. **Internet (listed)** lists it in the online lobby. **Internet (private)** lets you share the room code with invited players. |
| **Who can join** | **All compatible versions**, the default, allows compatible builds to join. **Voice-capable versions** requires voice support for the current mode. This setting checks only the client's voice capability. |
| **Network play → Player name** | Sets your match nickname for compatibility with the upstream build. Friend requests use the account name chosen at registration. |
| **Network play → Display name (optional)** | Sign in to set a separate display name in Chinese, Japanese, French or other languages for Network Play and Arcade Link. Guests using the DIY Game Lab build can see other players’ multilingual names. Upstream builds display **Player name**. An empty display name also uses **Player name**. |

<img src="docs/images/diy-menu/network-play.jpg" alt="0.2.43 Network play menu with separate Player name and optional Display name settings" width="520">

#### Host controls

Signed-in hosts can remove people or Bots under **Your room → Remove player**. In Network Play, hosts can do this mid-match while the remaining players continue. After removing a Bot, use **Bot settings → Open Bot** to let a replacement take over the same cabinet, fighter and match state. In Arcade Link, remove players or Bots before starting.

### 4. Bot teammates

Enter a room with a free seat, open **Bot settings → Open Bot**, select a fighter, and wait for **Bot 1–3** to show that a seat has been taken before starting. Add **Arcade Link** Bots before the game starts. **Network Play** can also fill a never-used cabinet after the start. One human player can bring up to three Bots, with four seats in total.

<img src="docs/images/diy-menu/bot-settings.jpg" alt="Bot settings with Open Bot selected and the shortcut list" width="440">

In **Bot settings**, select a command or selection shortcut, then press a keyboard key or a button on the paired controller to bind it. Press **Delete** or controller **Y** to clear that binding. Use the shortcuts during play with the menu closed.

| Setting | Default keyboard key | Purpose |
| --- | --- | --- |
| **Follow me** | **7** | Tells selected Bots to follow you. |
| **Hold here** | **8** | Tells selected Bots to stay in the area and attack nearby enemies. |
| **Fight freely** | **9** | Lets selected Bots find and attack enemies on their own. |
| **Go ahead** | **0** | Tells selected Bots to advance ahead of you. |
| **Cycle Bots** | **5** | Cycles through the Bots you control, including the select-all option. |
| **Select P2 / P3 / P4** | Unbound | Selects your Bot in the corresponding player seat. |
| **Select all my Bots** | Unbound | Selects every Bot you control so subsequent commands apply to all of them. |

### 5. Team voice in Network Play and Arcade Link

1. Follow the [player accounts](#6-player-accounts-friends-and-privacy) section to register, verify your email and sign in. Voice uses a separate relay connection to the DIY Game Lab service, including in LAN games.
2. Join a voice-capable **Network Play** or **Arcade Link** room. In **Sound**, set **Voice chat** to **On**, then choose a **Voice mode**. Close the menu and use the voice shortcut to talk.
3. The defaults are keyboard **B** and pressing the controller's right stick. The in-game microphone icon shows voice activity. If you have trouble, check your operating system's microphone permission and use **Microphone test** to check input.

<img src="docs/images/diy-menu/voice-settings.jpg" alt="Sound menu with Voice chat on and Voice mode set to Hold" width="440">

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

<img src="docs/images/diy-menu/player-account.jpg" alt="Sign up selected in the Player account menu" width="440">

<img src="docs/images/diy-menu/signup-form.jpg" alt="Empty registration form with email, account name, password and password confirmation" width="360">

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
| **Sound → Sound effects / Music** | Adjusts effects or music separately, up to 200%. Team voice has its own **Voice volume** setting. |
| **DIY Game Lab logo and version** | The app icon comes with the release package. The game shows its current version automatically. |

### 8. Friendly-fire history and YouTube streaming

- After signing in, open **Friendly fire** in the pause menu to view locally recorded friendly hits and knockouts, including recent match results by player.
- After signing in, use **Live settings** to configure YouTube streaming, resolution and custom broadcast artwork. Start the broadcast with **Live stream**. The multi-window controls support independent player windows and room views.
- The right-side HUD shows full account labels of up to 32 characters. The name below the fighter portrait fits long and multilingual names more comfortably. The microphone and voice status sit beside **SUPER ATTACK**.
- This release fixes mouse and touch selection in Network Play, restores **Back** in **Your room**, and reuses the selected ROM when preparing the game again. It also includes upstream v0.2.1 fixes for the widescreen radar, Arcade Link room departures and button labels, one-board joining and connection reports.

### 9. In-game updates

1. If your older build cannot install DIY Game Lab updates, download and extract [v0.2.43](https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/releases/tag/v0.2.43) manually.
2. Turn on **Game → Check for updates** to check at startup. When an update is available, the pause menu shows **Version … is out**.
3. Leave any online room before selecting **Install now**. After the download and verification finish, choose **Restart as version …**. To return to the previous version, open **Game → Go back to version …**.

### Building and licence

[Mac build guide](docs/building-macos.md) · [Windows x64 build and packaging guide](docs/windows-release.md) · [Upstream project and credits](https://github.com/tastyrepublic/spikeout-recomp) · [GPL-3.0-only licence](LICENSE) · [References](docs/REFERENCES.md)
