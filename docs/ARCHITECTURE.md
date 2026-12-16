# Auto_Archive 系統架構文件

> 依據現行實作 [AutoArchive.cs](AutoArchive.cs)、[build.cmd](build.cmd)、[AutoArchive.xml](AutoArchive.xml)、[README.md](README.md) 與 git 歷史整理。  
> 舊版 Python 原型（`auto_archive.py`、`config.json`、`auto_archive.exe`）僅於演進脈絡提及，非現行主力架構。

---

## 1. 架構目標與設計原則

- **單一可執行檔部署**：全邏輯集中於單一 C# 5 原始碼檔 [AutoArchive.cs](AutoArchive.cs)，透過 Windows 內建 .NET Framework 4 `csc.exe`（`/platform:x64`）編譯為單一 x64（PE32+）`AutoArchive.exe`，無 NuGet 或第三方函式庫相依。
- **雙模式入口（Dual-Mode Entrypoint）**：同一支執行檔依據命令列引數長度切換互動式 GUI 與排程用無頭 CLI。
- **就地設定與紀錄**：設定檔（`AutoArchive.xml`）與紀錄檔（`archive_history.log`）皆錨定於 `Application.ExecutablePath` 所在目錄（`Core.BaseDir`），避免工作目錄變動造成排程讀寫錯位。
- **容錯優先**：單檔搬移或刪除失敗時記錄錯誤並繼續下一筆，不中斷整體歸檔批次。

---

## 2. 系統邊界與外部相依（Context）

```mermaid
flowchart LR
    User["使用者"] -->|"無參數啟動 / 操作"| App["AutoArchive.exe"]
    TaskSched["Windows 工作排程器 (AutoArchiveFiles)"] -->|"--silent --path ... 觸發"| App
    App <-->|"讀寫設定"| Xml["AutoArchive.xml"]
    App -->|"附加寫入 UTF-8"| Log["archive_history.log"]
    App -->|"建立 / 刪除排程 (/Create, /Delete)"| Schtasks["schtasks.exe"]
    Schtasks -->|"註冊任務"| TaskSched
    App <-->|"掃描 / 搬移 / 永久刪除 .log .txt"| FS["本地檔案系統 (目標資料夾)"]
```

### 外部系統邊界

| 介面對象 | 互動方式 | 資料流向 | 備註 |
|---|---|---|---|
| 使用者 | WinForms (`MainForm`) | 雙向 | 選擇資料夾、設定規則、預覽與手動執行 |
| Windows 工作排程器 | `schtasks.exe` 子程序 | 雙向 | 任務名固定為 `AutoArchiveFiles`，依 OEM CodePage 解碼輸出 |
| 本地檔案系統 | `System.IO` (`Directory` / `File`) | 讀寫與刪除 | 掃描根目錄或 `YYYY` 夾，建立 `YYYY\MM` 或 `YYYY-MM` |
| 設定與紀錄檔 | `XDocument` / `File.AppendAllText` | 讀寫 / 附加 | 皆固定存於 `Core.BaseDir`（exe 同目錄） |

---

## 3. 元件與程式碼結構

[AutoArchive.cs](AutoArchive.cs) 內部採三層分離（單檔內以 `class` / `static class` 切分職責）：

```mermaid
classDiagram
    class Program {
        +Main(string[] args) int
        -RunCli(string[] a) int
    }
    class MainForm {
        -ListBox lbPaths
        -TextBox tbDays, tbTime, tbLog
        -Collect() Config
        -Valid(Config c) bool
        -Emit(string line)
        -RunClick(sender, e)
        -AddTask(sender, e)
        -DelTask(sender, e)
    }
    class Core {
        +string ExePath, BaseDir, ConfigPath, LogPath
        +Load() Config
        +Save(Config c) bool
        +Log(string msg, Action~string~ emit)
        +Classify(string name, out year, out month) bool
        +Archive(root, fmt, conflict, dry, deleteDays, scanYears, emit) Stats
        +Register(paths, fmt, conflict, hhmm, deleteDays, scanYears, monthly, day, out output) bool
        +Remove(out output) bool
        -Purge(root, days, dry, st, emit)
        -RunSchtasks(args, out output) bool
    }
    class Config {
        +List~string~ Paths
        +bool ScanYears, Monthly, DryRun, DeleteOld
        +int MonthDay, DeleteDays
        +string Format, Conflict, Time
    }
    class Stats {
        +int Moved, Skipped, Deleted, Error
    }

    Program --> MainForm : "args.Length == 0"
    Program --> Core : "RunCli 呼叫 Archive / Log"
    MainForm --> Core : "呼叫 Load/Save/Archive/Register/Remove"
    MainForm ..> Config : "組裝與驗證"
    Core ..> Config : "序列化 AutoArchive.xml"
    Core ..> Stats : "回傳統計"
```

### 職責分工

| 型別 | 層級 | 職責 |
|---|---|---|
| `Program` | 入口分派層 | 解析 `Main(args)`；無引數啟動 WinForms，有引數則解析 CLI 旗標並迭代多路徑呼叫 `Core.Archive`。 |
| `MainForm` | 表現層 (GUI) | 渲染 WinForms 表單、驗證輸入、彈出刪除確認對話框、透過 `Emit` 委派即時刷新 `tbLog`，並於操作時觸發 `Collect()` 存檔。 |
| `Core` | 核心領域與基礎設施層 | 承擔 XML 設定讀寫、UTF-8 日誌附加、正則檔名分類、檔案搬移與過期清理、以及 `schtasks` 子程序封裝。 |
| `Config` / `Stats` | 資料傳輸物件 (DTO) | 承載組態狀態與單次/累計歸檔統計計數。 |

### 演進脈絡
- **第一代原型**（未追蹤）：[auto_archive.py](auto_archive.py)（Tkinter + [config.json](config.json) + PyInstaller 13.9 MB 單檔），僅支援單一資料夾與每日排程。
- **現行架構**（git 追蹤）：[AutoArchive.cs](AutoArchive.cs) 重寫為 C# 5 WinForms（30 KB 單檔），新增多資料夾、年份資料夾掃描（`--scan-years`）、每月排程（1~28 日）、刪除二次確認與「儲存設定」按鈕。兩者共用相同排程名稱 `AutoArchiveFiles` 與日誌檔名 `archive_history.log`。

---

## 4. 雙模式執行流程

```mermaid
sequenceDiagram
    participant OS as Windows / 排程器
    participant P as Program.Main
    participant UI as MainForm (GUI)
    participant C as Core
    participant IO as 檔案系統 / schtasks

    alt args.Length == 0 (互動模式)
        OS->>P: 啟動 AutoArchive.exe
        P->>UI: Application.Run(new MainForm())
        UI->>C: Core.Load()
        C-->>UI: Config (失敗則用預設值)
        Note over UI: 使用者按「開始歸檔」
        UI->>UI: Collect() → Core.Save() → Valid()
        loop 每個目標資料夾 p in c.Paths
            UI->>C: Core.Archive(p, ..., Emit)
            C->>IO: 掃描、搬移、Purge 刪除
            C-->>UI: Emit(logLine) + Application.DoEvents()
            C-->>UI: Stats
        end
    else args.Length > 0 (排程 / CLI 模式)
        OS->>P: AutoArchive.exe --silent --path ...
        P->>P: RunCli(args) 解析與檢驗
        loop 每個 --path
            alt 目錄不存在
                P->>C: Core.Log("錯誤: 無效的 --path")
                Note over P: rc = max(rc, 2)，繼續下一個
            else 目錄存在
                P->>C: Core.Archive(p, fmt, conflict, false, days, scan, null)
                C->>IO: 掃描、搬移、Purge 刪除
                C-->>P: Stats (Error > 0 則 rc = max(rc, 1))
            end
        end
        P-->>OS: Exit Code (0 / 1 / 2)
    end
```

---

## 5. 核心歸檔與清理管線（`Core.Archive` / `Core.Purge`）

```mermaid
flowchart TD
    A["開始 Core.Archive(root)"] --> B["收集 root 第一層檔案"]
    B --> C{"scanYears == true?"}
    C -- "是" --> D["加入 root\\YYYY 第一層檔案"]
    C -- "否" --> E["依路徑不分大小寫排序"]
    D --> E
    E --> F{"逐檔檢查 IsTarget(.log/.txt 且非 archive_history.log)"}
    F -- "否" --> F
    F -- "是" --> G["Classify(name): R1 → R2 → R3 + ValidMonth(01~12)"]
    G -- "失敗" --> H{"位於 root 根目錄?"}
    H -- "是" --> I["Skipped++ & Log 略過"]
    H -- "否 (年份夾)" --> F
    G -- "成功 (Y, M)" --> J["計算目標目錄: YYYY\\MM (nested) 或 YYYY-MM (flat)"]
    J --> K{"目的檔存在?"}
    K -- "是 且 conflict == skip" --> L["Skipped++ & Log 略過"]
    K -- "否 或 overwrite" --> M{"dry == false?"}
    M -- "是" --> N["CreateDirectory → 若存在先 File.Delete → File.Move"]
    M -- "否" --> O["僅累計 Moved++ & 記錄 [試跑]"]
    N --> O
    O --> P{"全部檔案完成且 deleteDays > 0?"}
    P -- "是" --> Q["Core.Purge: 掃描 root、YYYY-MM、YYYY\\MM"]
    Q --> R["篩選 IsTarget && Classify && LastWriteTime < cutoff"]
    R --> S["非 dry 時執行 File.Delete (永久刪除)"]
    P -- "否" --> T["記錄完成統計並回傳 Stats"]
    S --> T
```

---

## 6. 資料與持久化架構

### 6.1 `Config` 生命週期
- **單一事實來源（GUI）**：`MainForm` 控制項即時持有使用者狀態；每當觸發 `Browse`、`RemovePath`、`SaveClick`、`RunClick`、`AddTask` 或 `FormClosing`，皆呼叫 `Collect()` 將控制項狀態收集為 `Config` 並寫入 `AutoArchive.xml`。
- **CLI 與 XML 解耦**：CLI 模式不讀取 `AutoArchive.xml`，完全依賴執行當下傳入的命令列參數；參數由 `Core.Register` 在註冊排程當下固化進 Windows 工作排程指令字串。

### 6.2 日誌與統計匯流
- 所有日誌皆經由 `Core.Log(msg, emit)` 雙路輸出：
  1. 附加寫入 `Core.LogPath`（`archive_history.log`，無 BOM UTF-8）。
  2. 若傳入非 `null` 之 `emit` 回呼（GUI 傳入 `MainForm.Emit`；CLI 固定傳 `null`），同步更新 `tbLog`。
- `MainForm.RunClick` 對多個資料夾逐一呼叫 `Core.Archive`，並在 UI 端累加各次 `Stats` 更新 `lbStat`。

---

## 7. 排程整合架構

```
MainForm.AddTask
  └─► Core.Register(paths, fmt, conflict, hhmm, deleteDays, scanYears, monthly, day)
        ├─ 組合指令: "<ExePath>" --silent --path "<p1>" ... --format ... --conflict ...
        ├─ 守門檢查: cmd.Length > 261 → 直接失敗回傳中文提示
        └─ Core.RunSchtasks("/Create /TN AutoArchiveFiles /TR \"...\" (/SC DAILY | /SC MONTHLY /D <day>) /ST <hhmm> /F")
              └─ ProcessStartInfo("schtasks") + OEM CodePage 解碼輸出
```

---

## 8. 架構權衡與演進建議

| 面向 | 現況設計 | 權衡 / 限制 | 演進方向 |
|---|---|---|---|
| **UI 執行模型** | `RunClick` 於 UI 執行緒同步運行，靠 `Application.DoEvents()` 刷新 `tbLog` | 實作極簡無需跨執行緒鎖，但大目錄會導致視窗假死或重入狀態錯亂 | 改用 `BackgroundWorker` 或 `Task.Run` + `Control.BeginInvoke` |
| **排程參數傳遞** | 由 GUI 將路徑與選項展開成 `schtasks /TR` 參數列 | 設定與排程指令在註冊當下固化，受限 `schtasks` 261 字元上限與 `TrimEnd('\\')` 對 `X:\` 的截斷問題 | 新增 `--from-config` CLI 旗標直接讀取 `AutoArchive.xml`，並對 `X:\` 保留尾端反斜線 |
| **覆蓋搬移一致性** | 先 `File.Delete(dest)` 再 `File.Move(src, dest)` | .NET Framework 4 無 `File.Move(..., overwrite: true)`；若 `Move` 失敗將損失原檔 | 若同磁碟區可先暫名或以 `File.Replace` 實作安全替換 |
| **程式碼組織與測試** | 單一 `.cs` 檔以 `csc.exe` 編譯 | 部署與建置門檻極低，但無法直接對 `Core` 掛載單元測試專案 | 維持單檔建置或拆出純邏輯核心供測試專案引用 |
| **目錄清理** | `auto_archive.py`、`config.json`、`auto_archive.exe` 仍留存於工作目錄 | 容易與 `AutoArchive.exe` 混淆且共用同一排程名稱 | 封存或移除舊版 Python 遺留檔案 |
