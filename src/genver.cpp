// 產生 src\version.h。版本號為建置當下的時間戳記：YYYYMMDD_HHMMSS。
// 由 build.cmd 編譯後在專案根目錄執行，寫入 src 子目錄的 version.h。
#include <windows.h>
#include <cstdio>

int main() {
    // 只取一次時間，避免各欄位跨秒或跨日而不一致
    SYSTEMTIME t;
    GetLocalTime(&t);

    char stamp[32];
    snprintf(stamp, sizeof stamp, "%04d%02d%02d_%02d%02d%02d",
             t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);

    // VER_* 以一般十進位整數輸出（不補零，避免被當成八進位）
    char text[256];
    int len = snprintf(text, sizeof text,
                       "#define APP_VERSION_STR \"%s\"\r\n"
                       "#define VER_A %d\r\n"
                       "#define VER_B %d\r\n"
                       "#define VER_C %d\r\n"
                       "#define VER_D %d\r\n",
                       stamp, t.wYear, t.wMonth * 100 + t.wDay, t.wHour * 100 + t.wMinute, t.wSecond);

    // 檔案可能被防毒或索引程式短暫鎖定，因此重試
    for (int i = 0; i < 10; ++i) {
        HANDLE h = CreateFileA("src\\version.h", GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            BOOL ok = WriteFile(h, text, static_cast<DWORD>(len), &written, nullptr);
            CloseHandle(h);
            if (ok && written == static_cast<DWORD>(len)) {
                printf("version = %s\n", stamp);
                return 0;
            }
        }
        Sleep(300);
    }
    fprintf(stderr, "cannot write src\\version.h\n");
    return 1;
}
