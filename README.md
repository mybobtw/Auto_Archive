# Auto_Archive

Windows 本地檔案自動歸檔小程式（C++ / Win32 GUI，MSVC x64，單一 exe）。

依檔名中的日期，把資料夾內的 `.log` / `.txt` 搬進以年月命名的子資料夾，並可選擇刪除過期檔案。內建排程，可駐留系統匣，可隨 Windows 開機啟動。

## 功能

- **檔名識別**（依序比對，月份須為 01～12，不符者不處理）
  1. `YYYY-MM-DD` 開頭，例：`2026-01-01W_log.log`
  2. 12 碼以上數字開頭 `YYMMDDHHmmss`，例：`261120073003.txt`（年份補 `20`）
  3. 剛好 8 碼數字開頭 `YYYYMMDD`，例：`20161202.log`、`20260105刪除紀錄.txt`
- **資料夾結構**：兩層 `YYYY\MM`（預設）或單層 `YYYY-MM`
- **同名檔案**：略過（預設）或覆蓋
- **多個目標資料夾**：可直接輸入路徑或按「瀏覽…」；選取清單項目後可修改並「更新選取」
- **掃描已存在的年份資料夾**（預設關閉）：也處理 `YYYY` 資料夾內直接放著的檔案
- **過期刪除**（預設關閉）：永久刪除修改時間超過 N 日（預設 30）的檔案；不進資源回收筒，無法復原。勾選與執行前各確認一次
- **模擬試跑 (Dry Run)**：只預覽，不搬移、不刪除
- **排程**：每日 / 每週（指定星期）/ 每月（1～28 日）；寫入 Windows 工作排程器（工作名稱 `AutoArchiveFiles`），時間到時由系統啟動 `AutoArchive_x64.exe --run-config`，程式不必常駐
- **系統匣**：以 `--tray` 啟動（開機自動啟動即用此參數）時隱藏於系統匣；右鍵選單為「顯示視窗」「立即執行歸檔」「結束」。按視窗關閉鈕會結束程式，最小化鈕縮到工作列
- **開機自動啟動**：寫入 `HKCU\...\Run`，啟動後直接隱藏至系統匣
- 檔案被占用時記錄錯誤並繼續處理下一筆
- 介面：無邊框深藍卡片、暖琥珀光暈、全自繪控制項（GDI+ 圖形、GDI ClearType 文字），支援 Per-Monitor DPI；拖曳標題列移動；字型 14px；標籤、頁籤、按鈕各自配色
- 鍵盤：Tab / Shift+Tab 切換、方向鍵操作單選鈕／清單／下拉、空白鍵或 Enter 啟動焦點元件；紀錄框支援 Ctrl+A、Ctrl+C
- 不支援螢幕助讀程式

## 編譯

需要 Visual Studio 2022 Build Tools（工作負載「使用 C++ 的桌面開發」，含 Windows SDK）。

```
build.cmd
```

產出 x64 的 `build\AutoArchive_x64.exe`，版本號為時間戳記 `YYYYMMDD_HHMMSS`（顯示於視窗標題與檔案屬性）。細節與簽章請見 [docs/build.md](docs/build.md)。

## 使用

### GUI

無參數啟動。`--tray` 啟動後直接隱藏至系統匣。

### 命令列（不彈視窗）

```
build\AutoArchive_x64.exe --silent --path "D:\Logs" --path "D:\Logs2" --format nested --conflict skip --delete-days 30 --scan-years
```

| 參數 | 說明 |
|---|---|
| `--path "資料夾"` | 目標資料夾，可重複指定 |
| `--format nested\|flat` | 資料夾結構，預設 `nested` |
| `--conflict skip\|overwrite` | 同名檔案處理，預設 `skip` |
| `--delete-days N` | 刪除修改時間超過 N 日的檔案，`0` 或省略為不刪除 |
| `--scan-years` | 也掃描已存在的 `YYYY` 年份資料夾 |
| `--roc-year` | 年份資料夾加註民國年，如 `2024(113)`、`2024(113)-05` |
| `--photo-exif` | 照片（`.jpg/.jpeg/.tif/.tiff/.heic`）依 EXIF 拍攝日期歸檔並改名為 `YYYY.MM.DD-HHMMSS.副檔名` |
| `--silent` | 保留相容；結果只寫入紀錄檔 |

結束碼：`0` 正常、`1` 有處理錯誤、`2` 參數或資料夾無效。

## 執行時產生的檔案（exe 同目錄）

| 檔案 | 說明 |
|---|---|
| `AutoArchive.xml` | 設定檔 |
| `archive_history.log` | 執行紀錄，UTF-8 附加寫入 |

使用本專案建置出的執行檔時，設定檔與紀錄檔位於 `build\`，清理建置輸出時請勿刪除。

## 注意

- 排程由 Windows 工作排程器執行，不需要程式常駐；但電腦需開機且使用者已登入（工作以目前使用者身分「僅在登入時執行」）。錯過的時間不會補跑。移動 exe 後需開啟程式並按「儲存設定」更新工作路徑。
- 啟動時若 exe 所在資料夾不可寫入，會彈出提示與授權指令。
- 自簽的數位簽章不會被其他電腦信任，詳見 [docs/build.md](docs/build.md)。
- Microsoft Defender 可能把本程式報為 `Trojan:Win32/Wacatac.B!ml`（研判為誤判，未經 Microsoft 確認）。檢查結果見 [docs/SECURITY.md](docs/SECURITY.md)。
