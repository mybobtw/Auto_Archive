# Auto_Archive 系統規格書

> 依據現行 C++ 實作 [AutoArchive.cpp](../src/AutoArchive.cpp)、[build.cmd](../build.cmd)、[AutoArchive.rc](../src/AutoArchive.rc) 與 [README.md](../README.md) 整理（版本 `20261216` 之後）。  
> 舊版 Python 原型與 C# 版僅見於 [CHANGELOG.md](CHANGELOG.md)，不屬本規格範圍。

---

## 1. 系統概述

- **定位**：Windows 本地端 `.log` / `.txt` 檔案自動歸檔與過期清理工具。
- **執行檔**：`build\AutoArchive_x64.exe`（C++17、Win32 API、MSVC x64、`/MT` 靜態連結 C++ 執行階段）。
- **執行模式**（由命令列決定，見 `wWinMain`）：

| 命令列 | 模式 |
|---|---|
| 無參數 | GUI，顯示主視窗 |
| 僅 `--tray` | GUI，啟動後隱藏至系統匣 |
| `--run-config` | CLI，無視窗，依 `AutoArchive.xml` 歸檔（工作排程器使用） |
| 其他任何參數 | CLI，無視窗，依參數歸檔 |

- **單一執行個體**：GUI 以具名 Mutex `Local\AutoArchive_SingleInstance` 控制；重複啟動時喚醒既有視窗後結束。CLI 不受此限。
- **執行環境**：Windows 10 以上（x64）。不需 VC++ Redistributable、不需 .NET。

---

## 2. 建置與檔案配置

### 2.1 建置規格

- 建置腳本：[build.cmd](../build.cmd)，依序執行：
  1. 以 `vswhere` 找含 `VC.Tools.x86.x64` 的 Visual Studio，載入 `vcvars64.bat`。
  2. 編譯並執行 `src\genver.cpp`：產生 `src\version.h`（時間戳記版本號，寫入失敗會重試 10 次）。
  3. `rc /i src /fo obj\AutoArchive.res src\AutoArchive.rc`。
  4. `cl /std:c++17 /EHsc /MT /O2 /W3 /utf-8 /DUNICODE /D_UNICODE ... /link /MACHINE:X64 /SUBSYSTEM:WINDOWS`，輸出 `build\AutoArchive_x64.exe`。
  5. `signtool`：以 `CN=AutoArchive Self-Signed` 憑證 SHA256 簽章；失敗僅警告，不中止建置。
- **版本號**：`YYYYMMDD_HHMMSS`（`APP_VERSION_STR`），顯示於視窗標題與檔案屬性；`FILEVERSION` 為 `年, MMDD, HHMM, 秒`。
- **資源**：`app.ico`（16～256px，PNG 內嵌）、`app.manifest`（Common Controls 6、PerMonitorV2 DPI、`asInvoker`）、版本資訊。

### 2.2 原始碼與資源檔

| 檔案 | 用途 |
|---|---|
| `src\AutoArchive.cpp` | 全部程式碼 |
| `src\ui_theme.h` | 介面配色與版面尺寸 |
| `src\AutoArchive.rc`、`src\app.manifest`、`src\app.ico` | 資源 |
| `src\logo.png`、`src\doc-success.svg` | Logo 原圖（`app.ico` 由 SVG 轉出） |
| `build.cmd`、`src\genver.cpp`、`tools\make-cert.cmd`、`tools\make-cert.inf` | 建置、版本、簽章工具 |
| `src\version.h` | 建置時產生，不納入版控 |

### 2.3 執行期檔案（皆位於 exe 同目錄）

| 檔案 | 用途 | 格式 |
|---|---|---|
| `AutoArchive.xml` | 設定 | UTF-8 XML |
| `archive_history.log` | 執行與排程紀錄 | 無 BOM UTF-8，`\r\n`，附加寫入 |
| `.aa_write_test.tmp` | 啟動時的寫入測試檔 | 測完即刪 |

---

## 3. 功能需求

### 3.1 檔案篩選與日期識別（`IsTarget`、`Classify`）

1. **副檔名過濾**：僅處理 `.log`、`.txt`（不分大小寫）。
2. **自我排除**：排除 `archive_history.log`（不分大小寫）。
3. **日期解析**（依序比對檔名開頭，第一個通過月份驗證者勝出）：

| 優先序 | 正則表達式 | 年 | 月 | 範例 |
|---|---|---|---|---|
| 1 | `^([0-9]{4})-([0-9]{2})-[0-9]{2}` | 第 1 組 | 第 2 組 | `2026-01-01W_log.log` → `2026`, `01` |
| 2 | `^([0-9]{12,})` | `20` + 前 2 碼 | 第 3～4 碼 | `261120073003.txt` → `2026`, `11` |
| 3 | `^([0-9]{4})([0-9]{2})[0-9]{2}(?![0-9])` | 第 1 組 | 第 2 組 | `20161202.log` → `2016`, `12` |

4. **有效性**：只驗證月份為 `01`～`12`；不驗證日、不限制年份。9～11 碼數字開頭者不符任何規則。

### 3.2 歸檔流程（`Archive`）

1. **來源**：
   - 目標資料夾第一層的一般檔案。
   - 啟用「掃描年份資料夾」（GUI 勾選或 `--scan-years`）時，另加 `root` 下名稱為 `^[0-9]{4}$` 的資料夾第一層檔案（不遞迴月份資料夾）。
   - 來源依完整路徑排序。
2. **目的路徑**：`nested`（預設）`<root>\<YYYY>\<MM>\<檔名>`；`flat` `<root>\<YYYY-MM>\<檔名>`。
3. **不符規則的檔案**：在根目錄者 `skipped++` 並記錄 `略過(不符規則)`；在年份資料夾者不計數、不記錄。
4. **同名衝突**：
   - `skip`（預設）：略過，`skipped++`，記錄 `略過(同名已存在)`。
   - `overwrite`：先 `fs::remove(dest)` 再 `fs::rename(src, dest)`，記錄 `搬移(覆蓋)`。
5. **試跑**：只記錄與計數，不建立資料夾、不搬移、不刪除。記錄加 `[試跑] ` 前綴。
6. **錯誤隔離**：建立資料夾、刪除目的檔、搬移任一步失敗（例如檔案被占用）時，`error++`、記錄 `錯誤: <相對路徑>: <系統訊息>`，繼續下一筆。
7. **照片 EXIF 改名**（選項，預設關；GUI「照片依 EXIF 拍攝日期歸檔並改名」、CLI `--photo-exif`、XML `<PhotoExif>`）：
   - 對象：`.jpg`、`.jpeg`、`.tif`、`.tiff`、`.heic`（不分大小寫）。`.heic` 需系統已安裝 HEIF 轉碼器，否則讀不到 EXIF。
   - 以 WIC 讀取拍攝日期，順序為 DateTimeOriginal、DateTimeDigitized、DateTime。
   - 有日期：以該日期決定 `YYYY\MM`（或 `YYYY-MM`），檔名改為 `YYYY.MM.DD-HHMMSS.<原副檔名>`。
   - 同名且大小不同（例如同一秒連拍）：加 `-2`、`-3`…。同名且大小相同視為重複，依「同名檔案」設定略過或覆蓋。
   - 無 EXIF 日期：先嘗試檔名規則；仍不符則在根目錄記錄 `略過(照片無EXIF日期)`。
   - 照片不納入過期刪除（`Purge`）。`.log`、`.txt` 處理不變。
8. **民國年資料夾**（選項，預設關；GUI「年資料夾加註民國年」、CLI `--roc-year`、XML `<RocYear>`）：年份資料夾名稱改為 `西元年(民國年)`，民國年 = 西元年 − 1911。例：`2024(113)\05`（兩層）、`2024(113)-05`（單層）。西元 1911 年以前不加註。掃描年份資料夾與過期刪除同時接受 `YYYY` 與 `YYYY(民國年)`。已存在的舊 `YYYY` 資料夾不會被改名或合併。

### 3.3 過期刪除（`Purge`）

1. **啟用條件**：`deleteDays > 0`。GUI 需勾選「刪除修改時間超過」且天數 ≥ 1。
2. **時間門檻**：`GetFileAttributesExW` 取最後寫入時間，早於「現在 − N 日」才刪除。
3. **掃描範圍**：`root`、`root` 下 `^[0-9]{4}-[0-9]{2}$` 資料夾、`root` 下 `^[0-9]{4}$` 資料夾內 `^[0-9]{2}$` 的子資料夾。
4. **對象**：同時符合 `IsTarget` 與 `Classify` 的檔案。
5. **方式**：`fs::remove` 永久刪除，不經資源回收筒。試跑只記錄 `[試跑] 刪除(超過N日)` 並計數。
6. **確認機制**：
   - 勾選「刪除修改時間超過」時立即彈出警告（預設按鈕「否」，按否取消勾選）。
   - 手動「開始歸檔」且非試跑時，再確認一次。
   - **工作排程器觸發與系統匣「立即執行歸檔」不再確認**，直接依設定刪除。

### 3.4 設定檔（`AutoArchive.xml`）

```xml
<?xml version="1.0" encoding="utf-8"?>
<AutoArchive>
  <Folders>
    <Folder>D:\Logs</Folder>
  </Folders>
  <Format>nested</Format>                     <!-- nested | flat -->
  <Conflict>skip</Conflict>                   <!-- skip | overwrite -->
  <DryRun>false</DryRun>
  <ScanYearFolders>false</ScanYearFolders>
  <PhotoExif>false</PhotoExif>
  <RocYear>false</RocYear>
  <DeleteOld>false</DeleteOld>
  <DeleteDays>30</DeleteDays>                 <!-- 0 ~ 36500 -->
  <ScheduleEnabled>false</ScheduleEnabled>
  <Schedule>daily</Schedule>                  <!-- daily | weekly | monthly -->
  <Weekday>1</Weekday>                        <!-- 0=日 1=一 ... 6=六 -->
  <MonthDay>1</MonthDay>                      <!-- 1 ~ 28 -->
  <Time>02:00</Time>                          <!-- HH:MM -->
  <AutoStart>false</AutoStart>
</AutoArchive>
```

- 內容以簡易字串搜尋解析（非完整 XML 解析器）；值內的 `&`、`<`、`>` 會跳脫。
- **儲存時機**：新增、更新、移除資料夾；「儲存設定」；「開始歸檔」；關閉視窗；（儲存時同步套用開機自動啟動）。
- **讀取容錯**：檔案不存在或欄位缺漏時使用預設值（上列數值，`Folders` 為空）。不再讀取舊版 `config.json`。

### 3.5 排程（Windows 工作排程器，`ApplyTask`、`RunFromConfig`、`NextRun`）

- 類型：每日、每週（指定星期）、每月（1～28 日），搭配 `HH:MM`（驗證 `^([01][0-9]|2[0-3]):[0-5][0-9]$`）。
- **建立工作**：「儲存設定」、「開始歸檔」、增刪改資料夾與關閉視窗時，若排程設定有變動才呼叫 `System32\schtasks.exe`（完整路徑；以簽章字串比對，避免重複呼叫）：
  `schtasks /Create /TN AutoArchiveFiles /TR "\"<exe>\" --run-config" /SC DAILY|WEEKLY /D <MON..SUN>|MONTHLY /D <1..28> /ST <HH:MM> /F`
- **取消排程**：取消勾選「啟用排程」後儲存，執行 `schtasks /Delete /TN AutoArchiveFiles /F`（工作不存在視為正常）。
- **執行**：時間到時系統啟動 `AutoArchive_x64.exe --run-config`。此模式不開視窗，讀取 `AutoArchive.xml`（資料夾、結構、同名、年份資料夾、民國年、照片 EXIF、過期刪除）後歸檔；一律非試跑；記錄 `排程觸發(工作排程器)`。結束碼同 CLI。
- **身分**：目前使用者、僅在登入時執行，不需系統管理員權限、不儲存密碼。
- **不補跑**：關機或未登入時錯過的時間不會補跑。
- **路徑**：工作內容固定記錄 exe 完整路徑；移動 exe 後需開啟程式並按「儲存設定」。
- **下次執行時間**：`NextRun` 逐日往後找最多 62 天，顯示於「排程與啟動」分頁（程式自行計算，非向系統查詢）。
- **失敗處理**：`schtasks` 失敗時，按「儲存設定」會顯示錯誤訊息；其他情況寫入紀錄。

### 3.6 系統匣、開機自動啟動、環境檢查

- **系統匣**：僅在以 `--tray` 啟動（含開機自動啟動）時隱藏於系統匣。雙擊還原；右鍵選單為「顯示視窗」「立即執行歸檔」（執行中反灰）「結束」。按視窗關閉鈕一律結束程式（歸檔進行中無反應）。Explorer 重啟（`TaskbarCreated`）時會重新加入圖示。
- **開機自動啟動**：勾選後於「儲存設定」「開始歸檔」「新增／更新／移除資料夾」等儲存時，寫入 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\AutoArchive` = `"<exe 路徑>" --tray`；取消勾選則刪除該值。
- **環境檢查**：GUI 啟動時嘗試在 exe 資料夾建立 `.aa_write_test.tmp`；失敗則彈窗說明並附授權指令 `icacls "<資料夾>" /grant "%USERNAME%":(OI)(CI)M`。靜態連結後這是唯一的實際相依。

---

## 4. 介面規格

### 4.1 圖形介面

- **視窗**：單一無邊框分層視窗（無縮放、無最大化），卡片 `740 x 712` 邏輯像素、外加 12px 光暈；工作區不足時高度降至最低 `568`（只縮紀錄框）。標題列 48px（圖示、`檔案自動歸檔  v<版本號>`、最小化、關閉），可拖曳；單一執行個體。
- **字型**：中文標籤與按鈕用 `Microsoft JhengHei UI` 14px；路徑、清單、數值、時間、紀錄、統計用 `Cascadia Mono`（缺少時用 `Consolas`），中文由系統字型替代。
- **配色**：深藍漸層底、淺灰字、琥珀強調色；標籤為各色半透明色塊，按鈕各色實心（「開始歸檔」為琥珀底深藍粗體），頁籤藍／青、選取為實色。定義於 `src\ui_theme.h`。
- **繪製**：GDI+ 畫圖形、GDI ClearType 畫文字，單一 32bpp DIB 加底圖快取；支援 Per-Monitor v2 DPI。
- **輸入**：路徑、天數、時間於點擊或取得焦點時開啟原生 `EDIT`；天數僅接受數字，時間最多 5 字元。
- **鍵盤**：Tab / Shift+Tab（每組單選鈕一個停駐點）、方向鍵（單選鈕、清單、未展開下拉、紀錄捲動）、空白鍵／Enter 啟動焦點元件；紀錄框 Ctrl+A、Ctrl+C、右鍵複製／全選。
- **無障礙**：不支援螢幕助讀程式。
- **Logo**：標題列左側 32x32，取自 exe 內嵌圖示。工作列、系統匣使用同一圖示。
- **分頁一「歸檔設定」**：
  - 目標資料夾清單；其下為路徑輸入欄與「瀏覽…」。
  - 右側按鈕：新增、更新選取、移除選取。選取清單項目時路徑帶入輸入欄。
  - 新增／更新會去除前後空白、引號與結尾的 `\`（保留 `C:\` 形式的磁碟根目錄），驗證為既有資料夾，並拒絕與清單重複（不分大小寫）。
  - 資料夾結構（兩層／單層）、同名檔案（略過／覆蓋）、掃描年份資料夾、過期刪除（含天數）、模擬試跑。
- **分頁二「排程與啟動」**：啟用排程（工作排程器）、類型（每日／每週／每月）、每週星期、每月日期、執行時間、隨 Windows 開機自動啟動、下次執行時間。星期與日期下拉僅在對應類型時啟用。
- **分頁三「版權」**：程式名稱、版本、版權聲明、執行環境；不顯示統計、按鈕與紀錄框。
- **共用區域**：統計列 `已搬移: X   略過: Y   已刪除: Z   錯誤: W`、「儲存設定」、「開始歸檔」、唯讀紀錄框（超過 200000 字元時自動清空）。
- **執行中**：停用瀏覽、新增、更新、移除、儲存、開始歸檔。

### 4.2 命令列介面（`RunCli`）

| 參數 | 說明 | 預設 / 限制 |
|---|---|---|
| `--path <dir>` | 目標資料夾，可重複 | 至少 1 個 |
| `--format nested\|flat` | 目錄結構 | `nested` |
| `--conflict skip\|overwrite` | 同名處理 | `skip` |
| `--delete-days <N>` | 刪除超過 N 日的檔案 | `0`（負數視為 `0`） |
| `--scan-years` | 也掃描 `YYYY` 年份資料夾 | 關 |
| `--roc-year` | 年份資料夾加註民國年（見 3.2 第 8 點） | 關 |
| `--photo-exif` | 啟用照片 EXIF 歸檔與改名（見 3.2 第 7 點） | 關 |
| `--silent` | 保留相容旗標，無作用（CLI 本來就無視窗） | — |
| `--tray` | 僅限單獨使用：GUI 並隱藏至系統匣 | — |
| `--run-config` | 僅限單獨使用：讀取 `AutoArchive.xml` 歸檔 | — |

- CLI 固定非試跑；依序處理每個 `--path`，無效路徑記錄後繼續處理其餘。
- CLI **不讀取** `AutoArchive.xml`，完全依參數執行。
- **結束碼**：`0` 全部正常；`1` 至少一筆錯誤；`2` 參數無效、缺少 `--path` 或任一路徑不存在（取最大值）。

---

## 5. 日誌規格（`LogLine`）

- 單行：`yyyy-MM-dd HH:mm:ss <訊息>`（本地時間）。
- 每個資料夾一組起迄標記：
  - `=== 開始歸檔 path=<root> format=<fmt> conflict=<conflict> dry=<0|1> deleteDays=<N> scanYears=<0|1> ===`
  - `=== 完成 已搬移=<> 略過=<> 已刪除=<> 錯誤=<> ===`
- 其他訊息：`排程觸發(工作排程器)`、`工作排程器設定失敗: <原因>`、`系統匣: 手動執行`、CLI 參數錯誤。
- 寫檔失敗時靜默忽略。GUI 另將同一行顯示於紀錄框。

---

## 6. 已知限制與技術債

1. **排程需使用者登入且不補跑**：工作以「僅在登入時執行」建立；關機或登出期間錯過的時間不會補跑。移動 exe 後需重新儲存設定。
2. **數位簽章為自簽**：其他電腦不信任（根憑證不受信任）；未加時間戳記伺服器。
3. **UI 同步執行**：歸檔在 UI 執行緒執行，每 25 行紀錄處理一次訊息佇列。極大量檔案時視窗反應會遲緩。
4. **覆蓋非原子性**：先刪目的檔再搬移，搬移失敗則原目的檔已遺失。
5. **日期邊界**：不驗證「日」是否合法；規則 2 固定補 `20`。
6. **簡易 XML 解析**：手寫字串搜尋，格式被外部工具大幅改寫（例如標籤含屬性）時可能讀不到。
7. **排程觸發不再確認刪除**：啟用過期刪除後，工作排程器與系統匣執行會直接永久刪除。
8. **CLI 不正規化路徑**：`--path` 的引號與結尾 `\` 由 shell 處理，程式不修剪。
9. **測試覆蓋**：無自動化測試；GUI 部分僅以暫存測試程式、截圖與視窗訊息手動驗證。
10. **無螢幕助讀支援**：自繪元件未提供 UI Automation / MSAA 資訊。
