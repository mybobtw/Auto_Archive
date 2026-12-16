# Auto_Archive 系統架構文件

> 依據現行 C++ 實作 [AutoArchive.cpp](../AutoArchive.cpp)、[build.cmd](../build.cmd)、[README.md](../README.md) 與 git 歷史整理（版本 `20261216` 之後）。  
> 功能細節見 [SPEC.md](SPEC.md)，變更歷程見 [CHANGELOG.md](CHANGELOG.md)。

---

## 1. 架構目標與設計原則

- **單一可執行檔、零執行期相依**：全部邏輯在單一原始檔 `AutoArchive.cpp`，以 MSVC 編譯為 x64 的 `AutoArchive_x64.exe`，`/MT` 靜態連結，只使用 Win32 API 與 C++17 標準函式庫。
- **雙模式入口**：同一支執行檔依命令列切換 GUI 與無頭 CLI（`wWinMain`）。
- **就地設定與紀錄**：`AutoArchive.xml` 與 `archive_history.log` 錨定於 exe 所在資料夾（`g_baseDir`），不受工作目錄影響。
- **排程在程式內**：以主視窗計時器驅動；為了不錯過排程，排程啟用時關閉視窗只會縮小到系統匣，而不是結束程式。
- **容錯優先**：單檔失敗時記錄並繼續，不中斷整批。
- **歸檔核心與介面分離**：`Archive`、`Purge`、`Classify` 不依賴 GUI，以 `Emit` 回呼輸出紀錄，GUI 與 CLI 共用。

---

## 2. 系統邊界（Context）

```mermaid
flowchart LR
    User["使用者"] -->|"操作 GUI / 系統匣"| App["AutoArchive_x64.exe"]
    Ext["手動或外部排程"] -->|"--silent --path ..."| App
    Boot["Windows 登入"] -->|"HKCU Run: --tray"| App
    App <-->|"讀寫設定"| Xml["AutoArchive.xml"]
    App -->|"附加寫入 UTF-8"| Log["archive_history.log"]
    App -->|"寫入 / 刪除 Run 值"| Reg["登錄檔 HKCU"]
    App <-->|"掃描 / 搬移 / 永久刪除 .log .txt"| FS["本地檔案系統"]
    App -->|"Shell_NotifyIcon"| Tray["系統匣"]
```

| 介面對象 | 互動方式 | 備註 |
|---|---|---|
| 使用者 | Win32 視窗、系統匣選單 | 自繪頁籤與按鈕 |
| 檔案系統 | `std::filesystem` + `GetFileAttributesExW` | 搬移用 `fs::rename`，刪除用 `fs::remove` |
| 設定／紀錄 | `std::ifstream` / `std::ofstream` | UTF-8，皆在 exe 資料夾 |
| 登錄檔 | `RegSetValueExW` / `RegDeleteValueW` | 僅 `HKCU\...\Run\AutoArchive` |
| 系統匣 | `Shell_NotifyIconW` | 以 `TaskbarCreated` 訊息在 Explorer 重啟後重建 |

---

## 3. 程式碼結構

`AutoArchive.cpp` 以區段切分職責（由上而下，後者可呼叫前者）：

```mermaid
flowchart TB
    U["共用工具<br/>UTF-8/ACP 轉換、ReadText/WriteText、ToLower"] --> C["設定<br/>Config、LoadConfig、SaveConfig（簡易 XML）"]
    C --> L["紀錄<br/>LogLine"]
    L --> A["歸檔核心<br/>Classify、IsTarget、Archive、Purge"]
    A --> S["排程與系統<br/>ScheduleDue、NextRun、ApplyAutostart、CheckEnvironment"]
    S --> CLI["CLI<br/>RunCli"]
    S --> G["GUI<br/>BuildUi、WndProc、RunArchive、SaveAll、Tray"]
    CLI --> M["wWinMain：模式分派"]
    G --> M
```

### 職責分工

| 區段 | 主要符號 | 職責 |
|---|---|---|
| 共用工具 | `Utf8ToW`、`WToUtf8`、`AcpToW`、`ErrMsg` | 編碼轉換；系統錯誤訊息以 ACP 轉寬字元 |
| 設定 | `Config`、`LoadConfig`、`SaveConfig`、`GetTag` | 以字串搜尋讀取、手寫輸出 XML；欄位缺漏用預設值 |
| 紀錄 | `LogLine` | 附加寫入檔案，並呼叫 `Emit` 回呼（GUI 顯示用） |
| 歸檔核心 | `Classify`、`Archive`、`Purge` | 檔名日期解析、搬移、過期刪除；回傳 `Stats` |
| 排程與系統 | `ScheduleDue`、`NextRun`、`ApplyAutostart`、`CheckEnvironment` | 觸發判斷、下次時間計算、開機啟動、環境檢查 |
| CLI | `RunCli` | 解析參數、逐一處理 `--path`、回傳結束碼 |
| GUI | `BuildUi`、`WndProc`、`RunArchive`、`SaveAll`、`TrayAdd/Remove` | 視窗、自繪控制項、系統匣、計時器 |
| 入口 | `wWinMain`、`RunGui` | 決定路徑全域變數、分派 GUI／CLI、單一執行個體 |

### 全域狀態（僅 GUI 使用）

`g_hwnd`（主視窗）、`g_tab`、`g_font`（14px）、`g_icon`、`g_grp0/g_grp1`（兩個分頁的控制項群組，切頁時顯示／隱藏）、`g_running`（歸檔中旗標）、`g_trayOn`、`g_quit`（真正結束旗標）、`g_lastKey`（排程去重鍵）。

---

## 4. 執行流程

### 4.1 啟動分派

```mermaid
flowchart TD
    A["wWinMain"] --> B["取得 exe 路徑，決定 g_baseDir / 設定 / 紀錄路徑"]
    B --> C{"參數"}
    C -- "無參數" --> G["RunGui(顯示視窗)"]
    C -- "僅 --tray" --> T["RunGui(隱藏至系統匣)"]
    C -- "其他" --> L["RunCli"]
    G --> M{"Mutex 已存在?"}
    T --> M
    M -- "是" --> W["喚醒既有視窗並結束"]
    M -- "否" --> E["CheckEnvironment → 建立視窗 → LoadConfig/Apply → SetTimer 15s → 訊息迴圈"]
    L --> R["回傳結束碼 0/1/2"]
```

### 4.2 GUI 手動歸檔與排程觸發

```mermaid
sequenceDiagram
    participant U as 使用者
    participant W as WndProc
    participant R as RunArchive
    participant C as Archive / Purge
    participant IO as 檔案系統

    alt 按「開始歸檔」
        U->>W: BN_CLICKED(ID_BTN_RUN)
        W->>W: SaveAll(false)
        W->>R: RunArchive(interactive=true)
        R->>R: Collect → Validate → 刪除二次確認
    else 計時器 (每 15 秒)
        W->>W: Collect → ScheduleDue? 且 g_lastKey 不同
        W->>R: RunArchive(interactive=false)
    end
    loop 每個目標資料夾
        R->>C: Archive(path, ..., emit)
        C->>IO: 掃描、搬移、(Purge) 刪除
        C-->>R: LogLine → emit → AppendLog（每 25 行 Pump 訊息）
        C-->>R: Stats
    end
    R->>W: 更新統計列、解除按鈕停用
```

互動式執行會先清空紀錄框並顯示刪除確認；非互動式（排程、系統匣）沿用目前控制項內容且不確認。

### 4.3 視窗關閉與系統匣

```mermaid
stateDiagram-v2
    [*] --> 顯示中
    顯示中 --> 顯示中: 歸檔進行中按關閉（忽略）
    顯示中 --> 系統匣: 按關閉 且 排程已啟用（SaveAll 後 HideToTray）
    顯示中 --> [*]: 按關閉 且 排程未啟用
    系統匣 --> 顯示中: 雙擊圖示 / 選單「開啟視窗」
    系統匣 --> 系統匣: 選單「立即執行歸檔」/ 計時器觸發排程
    系統匣 --> [*]: 選單「結束程式」
```

---

## 5. 歸檔與清理管線（`Archive` / `Purge`）

```mermaid
flowchart TD
    A["Archive(root)"] --> B["收集 root 第一層一般檔案"]
    B --> C{"scanYears?"}
    C -- "是" --> D["加入 root\\YYYY 第一層檔案"]
    C -- "否" --> E["依路徑排序"]
    D --> E
    E --> F{"逐檔: IsTarget?"}
    F -- "否" --> F
    F -- "是" --> G["Classify: 規則 1 → 2 → 3 + 月份 01~12"]
    G -- "失敗" --> H{"在 root 根目錄?"}
    H -- "是" --> I["skipped++ 並記錄"]
    H -- "否" --> F
    G -- "成功" --> J["目的: YYYY\\MM 或 YYYY-MM"]
    J --> K{"目的檔存在?"}
    K -- "是且 skip" --> L["skipped++ 並記錄"]
    K -- "否或 overwrite" --> M{"dry?"}
    M -- "否" --> N["create_directories → (存在則 remove) → rename"]
    M -- "是" --> O["moved++ 並記錄 [試跑]"]
    N --> O
    O --> P{"全部完成且 deleteDays > 0?"}
    P -- "是" --> Q["Purge: root、YYYY-MM、YYYY\\MM；IsTarget 且 Classify 且 mtime 超過 N 日 → remove"]
    P -- "否" --> T["記錄完成並回傳 Stats"]
    Q --> T
```

任何一步失敗（建立資料夾、刪除目的檔、搬移、刪除）皆 `error++` 並記錄，流程繼續下一檔。

---

## 6. 資料與持久化

- **設定來源**：GUI 控制項是即時狀態。`Collect()` 把控制項讀成 `Config`；`SaveAll()` 再寫入 `AutoArchive.xml` 並套用開機自動啟動。排程計時器與手動執行都用 `Collect()` 的結果，因此未儲存的修改也會生效。
- **CLI 與 XML 解耦**：CLI 不讀設定檔，完全依參數。
- **紀錄匯流**：所有訊息經 `LogLine`，同時寫檔並（若有）呼叫 `Emit`。GUI 的 `Emit` 追加到紀錄框，超過 200000 字元時先清空。
- **排程狀態**：只有記憶體中的 `g_lastKey`；程式重啟後不保留，也不補跑。

---

## 7. 建置、版本與簽章

```mermaid
flowchart LR
    F["findvs.ps1<br/>vswhere → vcvars64"] --> V["genver.ps1<br/>version.h = YYYYMMDD_HHMMSS"]
    V --> RC["rc<br/>icon + manifest + 版本資訊"]
    RC --> CL["cl /MT /O2 /std:c++17<br/>/MACHINE:X64 /SUBSYSTEM:WINDOWS"]
    CL --> S["sign.ps1<br/>CN=AutoArchive Self-Signed, SHA256"]
    S --> O["AutoArchive_x64.exe"]
```

- `build.cmd` 在簽章前清空 `PSModulePath`，讓 Windows PowerShell 5.1 找得到 `Cert:` 磁碟機（否則會繼承 PowerShell 7 的模組路徑而失敗）。
- `build.cmd` 全為 ASCII，因為 `cmd` 以 OEM 碼頁讀檔，中文會讓解析錯亂；`tools\*.ps1` 同理只放英文訊息（Windows PowerShell 5.1 將無 BOM 檔當 ANSI 讀）。

---

## 8. 架構權衡與演進建議

| 面向 | 現況 | 權衡 / 限制 | 演進方向 |
|---|---|---|---|
| **執行緒模型** | 歸檔在 UI 執行緒，每 25 行紀錄 `Pump()` 一次 | 無跨執行緒同步問題，但大量檔案時視窗遲緩 | 工作執行緒 + `PostMessage` 回報進度 |
| **排程** | 程式內計時器 | 不需系統權限、不受 261 字元限制；但程式不在執行時不會跑，也不補跑 | 啟動時依「上次執行時間」補跑；或另提供註冊 Windows 工作排程的選項 |
| **覆蓋搬移** | 先 `remove` 再 `rename` | 非原子；搬移失敗會失去原目的檔 | 同磁碟區改用 `MoveFileExW(MOVEFILE_REPLACE_EXISTING)` |
| **設定解析** | 字串搜尋 | 依賴本程式自己輸出的格式 | 改用 MSXML／XmlLite 解析 |
| **單檔程式碼** | 約 1000 行單一 `.cpp` | 建置簡單；不易掛單元測試 | 拆出無 Win32 依賴的核心（`Classify`、`Archive`）供測試專案引用 |
| **簽章** | 自簽、無時戳 | 他機不信任 | 改用受信任 CA 憑證並加時間戳記 |

---

## 9. 演進脈絡

| 世代 | 技術 | 重點 |
|---|---|---|
| 第一代 | Python + Tkinter + PyInstaller | 單一資料夾、`schtasks` 每日排程 |
| 第二代 | C# 5 WinForms，`csc.exe` 編譯 | 多資料夾、過期刪除、每月排程、年份資料夾掃描、XML 設定 |
| 現行 | C++17 Win32，MSVC x64 | 內建排程（每日／每週／每月）、系統匣、開機啟動、時間戳記版本、數位簽章、14px 字型與配色 |
