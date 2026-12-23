# 安全性檢查紀錄

檢查日期：2026-12-23。對象：版本 `20261223_080151` 的 `AutoArchive_x64.exe`。

SHA-256：`99fcf8caa10caf7ab57db295dff62038a8c8def6258b630a9cec18f554ca3dfc`

## VirusTotal

[報告頁](https://www.virustotal.com/gui/file/99fcf8caa10caf7ab57db295dff62038a8c8def6258b630a9cec18f554ca3dfc)：70 家引擎中 1 家報毒，69 家未偵測到，另 4 家不支援此類型。

| 引擎 | 結果 |
|---|---|
| Microsoft | `Trojan:Win32/Wacatac.B!ml` |

`!ml` 表示機器學習推測。依下方原始碼檢查判斷很可能是誤判，但尚未經 Microsoft 確認。使用 Microsoft Defender 的電腦可能攔截或隔離本程式。

誤判回報：<https://www.microsoft.com/en-us/wdsi/filesubmission>

## 原始碼與匯入表檢查

靜態檢查 `src\`、建置腳本與 exe 匯入表。檢查的建置早於 `schtasks.exe` 路徑修正，修正僅多呼叫 `GetSystemDirectoryW`。

未發現：

- 網路功能（未匯入 `WS2_32`、`WinHTTP`、`WinINet`、`urlmon`）
- 鍵盤側錄、螢幕擷取、讀取剪貼簿（只在複製紀錄時寫入）
- 注入其他行程、下載執行檔、混淆字串

會變更系統的行為（皆為功能所需）：

| 行為 | 觸發條件 |
|---|---|
| 寫入 `HKCU\...\Run` | 勾選「開機自動啟動」 |
| 隱藏呼叫 `System32\schtasks.exe` | 排程設定變更、儲存設定 |
| 駐留系統匣 | `--tray` 啟動 |
| 永久刪除舊 `.log` / `.txt` | 勾選過期刪除；只限檔名帶日期者 |

未勾排程或開機啟動時，儲存或關閉程式仍會刪除工作 `AutoArchiveFiles` 與 `Run` 值 `AutoArchive`。

## 已知弱點

- 排程模式刪檔不再確認。能修改 `AutoArchive.xml` 的人可指定要清理的資料夾。
- 自簽憑證不受其他電腦信任。

## 已修正

- `schtasks.exe` 原本只寫檔名，程式資料夾內的同名檔案會優先被執行。已改用 `System32` 完整路徑。驗證：在 exe 旁放置假 `schtasks.exe`，啟動後關閉，假程式未被執行。

## 未涵蓋

- 未做動態行為分析。
- 未實際建立工作排程做端到端測試。
