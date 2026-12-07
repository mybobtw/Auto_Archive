# Auto_Archive

Windows 本地檔案自動歸檔小程式（C# WinForms，.NET Framework，單一 exe）。

依檔名中的日期，把資料夾根目錄下的 `.log` / `.txt` 搬進以年月命名的子資料夾，並可選擇刪除過期檔案。

## 功能

- **檔名識別**（依序比對，月份須為 01～12，不符者不處理）
  1. `YYYY-MM-DD` 開頭，例：`2026-01-01W_log.log`
  2. 12 碼以上數字開頭 `YYMMDDHHmmss`，例：`261120073003.txt`（年份補 `20`）
  3. 剛好 8 碼數字開頭 `YYYYMMDD`，例：`20161202.log`、`20260105刪除紀錄.txt`
- **資料夾結構**：兩層 `YYYY\MM`（預設）或單層 `YYYY-MM`
- **同名檔案**：略過（預設）或覆蓋
- **掃描已存在的年份資料夾**（預設關閉）：除根目錄外，也處理 `YYYY` 資料夾內直接放著的檔案並搬入 `YYYY\MM`。不遞迴進月份資料夾
- **多個目標資料夾**：可同時處理兩個以上
- **過期刪除**（預設關閉）：永久刪除修改時間超過 N 日（預設 30）的檔案，範圍為根目錄與已歸檔資料夾內、檔名符合規則的 `.log` / `.txt`。不進資源回收筒，無法復原
- **模擬試跑 (Dry Run)**：只預覽，不建立資料夾、不搬移、不刪除（GUI）
- **排程**：透過 `schtasks` 註冊「每日」或「每月第 N 日（1～28）」的 Windows 工作排程
- 檔案被占用時記錄錯誤並繼續處理下一筆

## 編譯

需要 Windows 內建的 .NET Framework 4 編譯器，不需額外安裝套件。

```
build.cmd
```

產出 `AutoArchive.exe`（含 `app.ico` 圖示）。

## 使用

### GUI

無參數啟動 `AutoArchive.exe`。

### 命令列（供工作排程器呼叫，不彈視窗）

```
AutoArchive.exe --silent --path "D:\Logs" --path "D:\Logs2" --format nested --conflict skip --delete-days 30
```

| 參數 | 說明 |
|---|---|
| `--path "資料夾"` | 目標資料夾，可重複指定 |
| `--format nested\|flat` | 資料夾結構，預設 `nested` |
| `--conflict skip\|overwrite` | 同名檔案處理，預設 `skip` |
| `--delete-days N` | 刪除修改時間超過 N 日的檔案，`0` 或省略為不刪除 |
| `--scan-years` | 也掃描已存在的 `YYYY` 年份資料夾，省略為只掃描根目錄 |
| `--silent` | 保留供排程使用；結果只寫入紀錄檔 |

結束碼：`0` 正常、`1` 有處理錯誤、`2` 參數或資料夾無效。

## 檔案

| 檔案 | 說明 |
|---|---|
| `AutoArchive.xml` | 設定檔，位於 exe 同目錄，GUI 關閉或操作時自動寫入 |
| `archive_history.log` | 執行紀錄，UTF-8 附加寫入，位於 exe 同目錄 |

## 注意

- 排程註冊的指令長度上限約 261 字元，資料夾過多或路徑過長會註冊失敗。
- 排程任務名稱為 `AutoArchiveFiles`，需使用者登入狀態下執行。
- 首次啟用過期刪除前，建議先在 GUI 勾選「模擬試跑」確認結果。
