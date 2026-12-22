# 建置、版本與簽章

## 環境

- Visual Studio 2022 Build Tools，工作負載「使用 C++ 的桌面開發」（MSVC x64 工具集 + Windows SDK）
- 安裝指令：`winget install Microsoft.VisualStudio.2022.BuildTools`

## 建置

```
build.cmd
```

`build.cmd` 依序執行：

1. 用 vswhere 找 Build Tools，載入 `vcvars64.bat`（x64）
2. 編譯並執行 `src\genver.cpp`：產生 `src\version.h`，版本號為時間戳記 `YYYYMMDD_HHMMSS`
3. `rc` 編譯資源（圖示、manifest、版本資訊），`cl` 以 `/MT /O2 /std:c++17`、`/MACHINE:X64` 連結，輸出 `build\AutoArchive_x64.exe`
4. `signtool` 以憑證簽章

`/MT` 為靜態連結 C++ 執行階段，執行時不需要 VC++ Redistributable。

## 數位簽章

```
tools\make-cert.cmd
```

建立自簽憑證 `CN=AutoArchive Self-Signed`（CurrentUser\My，5 年；`certreq` 依 `tools\make-cert.inf` 建立，憑證已存在則只顯示）。`build.cmd` 會自動以它簽章。

自簽憑證**不會**被其他電腦信任：`signtool verify /pa` 會回報根憑證不受信任，SmartScreen 仍可能警告。正式發佈請：

1. 取得受信任 CA 核發的程式碼簽署憑證
2. 將 `build.cmd` 中 `signtool sign` 的 `/n` 名稱改成該憑證主體
3. 簽章時可加 `/tr <時戳伺服器> /td SHA256`，使簽章在憑證過期後仍有效（目前未加，避免對外連線）

## 檔案

| 檔案 | 說明 |
|---|---|
| `src\AutoArchive.cpp` | 全部原始碼 |
| `src\ui_theme.h` | 介面配色與版面尺寸 |
| `src\AutoArchive.rc` / `src\app.manifest` / `src\app.ico` | 資源、manifest（Common Controls 6、PerMonitorV2 DPI）、圖示 |
| `build.cmd`、`src\genver.cpp`、`tools\make-cert.cmd`、`tools\make-cert.inf` | 建置、版本與簽章工具 |
| `src\version.h` | 由 `genver.cpp` 產生，不納入版控 |
