# Auto_Archive 系統規格書

> 依據現行實作 [AutoArchive.cs](AutoArchive.cs)、[build.cmd](build.cmd)、[AutoArchive.xml](AutoArchive.xml) 與 [README.md](README.md) 整理。  
> 目錄內未追蹤的 Python 原型（`auto_archive.py`、`config.json`、`auto_archive.exe`）為舊版遺留，不屬本規格範圍。

---

## 1. 系統概述

- **定位**：Windows 本地端 `.log` / `.txt` 檔案自動歸檔與過期清理工具。
- **執行模式**：雙模式單一執行檔 `AutoArchive.exe`
  - 無命令列參數：啟動 WinForms 圖形介面（GUI）。
  - 含命令列參數：以無頭命令列模式（CLI）執行，供 Windows 工作排程器呼叫。
- **執行環境**：Windows (x64)、.NET Framework 4.0+；排程功能依賴系統內建 `schtasks`。

---

## 2. 建置與檔案配置

### 2.1 建置規格
- 編譯工具：`%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe`
- 建置腳本：[build.cmd](build.cmd)
- 編譯輸出：`AutoArchive.exe`（`/platform:x64 /target:winexe /optimize+ /win32icon:app.ico`）
- 參考組件：`System.Windows.Forms.dll`、`System.Drawing.dll`、`System.Xml.dll`、`System.Xml.Linq.dll`

### 2.2 執行期檔案（皆位於 `AutoArchive.exe` 同目錄）

| 檔案 | 用途 | 編碼 / 格式 |
|---|---|---|
| `AutoArchive.exe` | 主執行檔 | PE32+ (x64) / .NET Framework 4 WinForms |
| `AutoArchive.xml` | GUI 設定持久化檔案 | UTF-8 XML |
| `archive_history.log` | 執行與排程操作紀錄 | 無 BOM UTF-8，`\r\n` 換行，附加寫入 |

---

## 3. 功能需求

### 3.1 檔案篩選與日期識別（`Core.IsTarget`、`Core.Classify`）

1. **副檔名過濾**：僅處理 `.log` 與 `.txt`（不分大小寫）。
2. **自我排除**：排除 `archive_history.log`（不分大小寫）。
3. **日期解析規則**（依序比對檔名開頭，命中即停止）：

| 優先序 | 正則表達式 | 年份擷取 | 月份擷取 | 範例 |
|---|---|---|---|---|
| 1 (`R1`) | `^([0-9]{4})-([0-9]{2})-[0-9]{2}` | 第 1 組 (`YYYY`) | 第 2 組 (`MM`) | `2026-01-01W_log.log` → `2026`, `01` |
| 2 (`R2`) | `^([0-9]{12,})` | `"20"` + 前 2 碼 | 第 3~4 碼 | `261120073003.txt` → `2026`, `11` |
| 3 (`R3`) | `^([0-9]{4})([0-9]{2})[0-9]{2}(?![0-9])` | 第 1 組 (`YYYY`) | 第 2 組 (`MM`) | `20161202.log` → `2016`, `12` |

4. **日期有效性**：僅驗證月份為整數 `1`～`12`（`01`～`12`）；不驗證日期（日）合法性，亦不限制年份區間。

### 3.2 歸檔流程（`Core.Archive`）

1. **掃描來源**：
   - 預設僅掃描目標資料夾 `root` 第一層檔案。
   - 若啟用 `ScanYears`（GUI 勾選或 CLI `--scan-years`）：額外掃描 `root` 下名稱符合 `^[0-9]{4}$` 的第一層檔案（不遞迴月份子資料夾）。
   - 掃描清單依完整路徑以 `StringComparer.OrdinalIgnoreCase` 排序。
2. **目標路徑格式（`Format`）**：
   - `nested`（預設）：`<root>\<YYYY>\<MM>\<檔名>`
   - `flat`：`<root>\<YYYY-MM>\<檔名>`
3. **不符規則檔案處理**：
   - 位於 `root` 根目錄：`Stats.Skipped++`，寫入 `略過(不符規則): <檔名>`。
   - 位於年份子資料夾（`name != label`）：靜默略過，不計入 `Skipped` 亦不記錄。
4. **同名檔案衝突（`Conflict`）**：
   - `skip`（預設）：目的檔已存在時略過，`Stats.Skipped++`，寫入 `略過(同名已存在): <相對路徑>`。
   - `overwrite`：目的檔已存在且非試跑時，先 `File.Delete(dest)` 再 `File.Move(src, dest)`，`Stats.Moved++`，寫入 `搬移(覆蓋): ...`。
5. **試跑模式（`DryRun`）**：
   - 僅記錄 `[試跑] ` 動作與統計，不建立資料夾、不搬移、不刪除。
6. **單檔錯誤隔離**：單一檔案搬移拋出例外（如檔案被占用）時，`Stats.Error++`，記錄錯誤後繼續處理下一筆。

### 3.3 過期刪除（`Core.Purge`）

1. **啟用條件**：`deleteDays > 0`（GUI 需同時勾選 `DeleteOld` 且 `DeleteDays >= 1`）。
2. **時間門檻**：`File.GetLastWriteTime(file) < DateTime.Now.AddDays(-deleteDays)`。
3. **掃描目錄範圍**：
   - `root` 根目錄
   - `root` 下符合 `^[0-9]{4}-[0-9]{2}$` 的資料夾
   - `root` 下符合 `^[0-9]{4}$` 之子資料夾中，符合 `^[0-9]{2}$` 的第二層資料夾
4. **刪除對象與方式**：
   - 僅刪除同時符合 `IsTarget` 且 `Classify` 成功的檔案。
   - 呼叫 `File.Delete` 永久刪除（不經資源回收筒）。
   - 試跑時僅記錄 `[試跑] 刪除(超過N日): ...` 並累加 `Stats.Deleted`。

### 3.4 設定檔結構（`AutoArchive.xml`）

```xml
<?xml version="1.0" encoding="utf-8"?>
<AutoArchive>
  <Folders>
    <Folder>D:\Logs</Folder>
  </Folders>
  <Format>nested</Format>           <!-- nested | flat -->
  <Conflict>skip</Conflict>           <!-- skip | overwrite -->
  <DryRun>false</DryRun>              <!-- true | false -->
  <ScanYearFolders>false</ScanYearFolders> <!-- true | false -->
  <DeleteOld>false</DeleteOld>        <!-- true | false -->
  <DeleteDays>30</DeleteDays>         <!-- 整數 -->
  <Schedule>daily</Schedule>          <!-- daily | monthly -->
  <MonthDay>1</MonthDay>              <!-- 1 ~ 28（載入時夾限） -->
  <Time>02:00</Time>                  <!-- HH:MM -->
</AutoArchive>
```

- **儲存時機**：新增或移除資料夾、點擊「儲存設定」、點擊「開始歸檔」、點擊「註冊排程」、關閉視窗（`FormClosing`）。
- **讀取容錯**：檔案不存在或解析失敗時，使用預設值（`Paths=[]`、`Format="nested"`、`Conflict="skip"`、`DryRun=false`、`ScanYears=false`、`DeleteOld=false`、`DeleteDays=30`、`Schedule="daily"`、`MonthDay=1`、`Time="02:00"`）。

### 3.5 工作排程管理（`Core.Register`、`Core.Remove`）

- **任務名稱**：固定為 `AutoArchiveFiles`。
- **建立命令**：
  `schtasks /Create /TN AutoArchiveFiles /TR "<escaped_cmd>" <schedule> /ST <HH:MM> /F`
  - `<schedule>`：`/SC DAILY` 或 `/SC MONTHLY /D <MonthDay>`（`1`～`28`）
  - `<cmd>` 格式：`"<ExePath>" --silent [--path "<dir>" ...] --format <fmt> --conflict <conflict> [--delete-days <N>] [--scan-years]`
  - 其中每個 `--path` 參數會先執行 `TrimEnd('\\')`。
- **長度限制**：若 `<cmd>` 長度 `> 261` 字元，中止呼叫 `schtasks` 並回傳錯誤訊息。
- **移除命令**：`schtasks /Delete /TN AutoArchiveFiles /F`。
- **輸出編碼**：以系統當前 OEM CodePage 解碼 `schtasks` stdout 與 stderr。

---

## 4. 介面規格

### 4.1 圖形介面（`MainForm`）

- **視窗屬性**：標題 `檔案自動歸檔`、初始 `ClientSize` `700x660`、最小尺寸 `560x560`、字型 `Microsoft JhengHei UI` 9pt。
- **操作控制項**：
  - 目標資料夾清單（`ListBox`）+「新增資料夾…」（忽略大小寫與尾端 `\` 去重）+「移除選取」
  - 資料夾結構單選：`nested` / `flat`
  - 同名檔案單選：`skip` / `overwrite`
  - 過期刪除核取方塊 + 天數輸入框（勾選時彈出警告確認對話框，預設按鈕為「否」）
  - 模擬試跑核取方塊、掃描年份資料夾核取方塊
  - 排程設定：每日 / 每月第 `1~28` 日、時間輸入框（驗證 `^([01][0-9]|2[0-3]):[0-5][0-9]$`）、「註冊排程」與「移除排程」按鈕
  - 「儲存設定」按鈕、「開始歸檔」按鈕（若啟用刪除且非試跑，執行前再次彈出確認對話框）
  - 統計標籤：`已搬移: X   略過: Y   已刪除: Z   錯誤: W`
  - 唯讀等寬水平/垂直捲動日誌區（`TextBox`）

### 4.2 命令列介面（`Program.RunCli`）

| 參數 | 說明 | 預設值 / 限制 |
|---|---|---|
| `--path <dir>` | 目標資料夾，可重複指定 | 必填至少 1 個 |
| `--format <nested\|flat>` | 目錄結構 | `nested` |
| `--conflict <skip\|overwrite>` | 同名處理 | `skip` |
| `--delete-days <N>` | 刪除超過 N 日檔案 | `0`（負數視為 `0`） |
| `--scan-years` | 掃描 `YYYY` 年份資料夾 | `false` |
| `--silent` | 排程相容旗標（CLI 固定不輸出至主控台） | 無作用旗標 |

- **執行特性**：CLI 固定以 `DryRun = false` 執行；依序處理多個 `--path`，單一無效路徑記錄錯誤後繼續處理其餘有效路徑。
- **結束碼（Exit Code）**：
  - `0`：全部成功且無錯誤
  - `1`：處理過程中發生至少 1 筆錯誤
  - `2`：參數無效、缺少 `--path`、或任一 `--path` 不存在（若同時發生錯誤與無效路徑，取最大值 `2`）

---

## 5. 日誌規格（`Core.Log`）

- 單行格式：`yyyy-MM-dd HH:mm:ss <訊息>`
- 批次起迄標記：
  - `=== 開始歸檔 path=<root> format=<fmt> conflict=<conflict> dry=<dry> deleteDays=<days> scanYears=<scanYears> ===`
  - `=== 完成 已搬移=<Moved> 略過=<Skipped> 已刪除=<Deleted> 錯誤=<Error> ===`
- 寫檔失敗時靜默忽略，不中斷主流程。

---

## 6. 已知限制與技術債

1. **排程指令長度上限**：`schtasks /TR` 上限 261 字元限制多資料夾與長路徑註冊。
2. **磁碟根目錄截斷**：`p.TrimEnd('\\')` 會將 `D:\` 轉為 `D:`，在工作目錄非根目錄時可能指向錯誤路徑。
3. **覆蓋搬移非原子性**：`File.Delete(dest)` 成功後若 `File.Move` 失敗，原目的檔無法復原。
4. **UI 同步阻塞**：`RunClick` 於 UI 執行緒執行歸檔並呼叫 `Application.DoEvents()`，大量檔案時可能造成畫面遲滯或重入操作。
5. **日期邊界**：`Classify` 未檢查日（`DD`）是否為合法日曆日，且 `R2` 固定將 2 碼年份補為 `20xx`。
6. **測試覆蓋**：專案目前無自動化單元測試或整合測試。
