// AutoArchive - 本地檔案自動歸檔小程式 (Win32 GUI, MSVC x64, C++17)
// 無參數 -> GUI；--tray -> GUI 並隱藏至系統匣；其他參數 -> CLI（不彈視窗）。
// 編譯: build.cmd
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <imm.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <regex>
#include <string>
#include <vector>
namespace Gdiplus { using std::min; using std::max; }   // NOMINMAX 下 gdiplus.h 需要
#include <gdiplus.h>
#include "version.h"
#include "ui_theme.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "imm32.lib")

namespace fs = std::filesystem;
typedef std::wstring ws;
typedef std::function<void(const ws&)> Emit;

#define WIDE_(x) L##x
#define WIDE(x) WIDE_(x)
static const wchar_t* kVersion = WIDE(APP_VERSION_STR);

// ====================================================================
// 共用工具
// ====================================================================
static fs::path g_exe, g_baseDir, g_cfgPath, g_logPath;

static ws Utf8ToW(const std::string& s) {
    if (s.empty()) return ws();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    ws w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
static std::string WToUtf8(const ws& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}
static ws AcpToW(const std::string& s) {
    if (s.empty()) return ws();
    int n = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), nullptr, 0);
    ws w(n, 0);
    MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
static ws ErrMsg(const std::error_code& ec) { return AcpToW(ec.message()); }

static bool ReadText(const fs::path& p, ws& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (s.size() >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF)
        s.erase(0, 3);
    out = Utf8ToW(s);
    return true;
}
static bool WriteText(const fs::path& p, const ws& t) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    std::string s = WToUtf8(t);
    f.write(s.data(), (std::streamsize)s.size());
    return (bool)f;
}
static ws ToLower(ws s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return (wchar_t)towlower(c); });
    return s;
}

// ====================================================================
// 設定 (AutoArchive.xml)
// ====================================================================
struct Config {
    std::vector<ws> paths;
    ws format = L"nested";     // nested | flat
    ws conflict = L"skip";     // skip | overwrite
    bool dryRun = false;
    bool scanYears = false;
    bool photoExif = false;
    bool rocYear = false;
    bool deleteOld = false;
    int deleteDays = 30;
    bool schedOn = false;
    ws schedType = L"daily";   // daily | weekly | monthly
    int weekday = 1;           // 0=日 1=一 ... 6=六 (同 SYSTEMTIME.wDayOfWeek)
    int monthDay = 1;          // 1-28
    ws time = L"02:00";        // HH:MM
    bool autostart = false;
};

static ws XmlEsc(const ws& s) {
    ws o;
    for (wchar_t c : s) {
        if (c == L'&') o += L"&amp;";
        else if (c == L'<') o += L"&lt;";
        else if (c == L'>') o += L"&gt;";
        else o += c;
    }
    return o;
}
static ws XmlUnesc(ws s) {
    const wchar_t* from[] = { L"&lt;", L"&gt;", L"&amp;" };
    const wchar_t* to[] = { L"<", L">", L"&" };
    for (int i = 0; i < 3; ++i) {
        size_t p = 0;
        while ((p = s.find(from[i], p)) != ws::npos) { s.replace(p, wcslen(from[i]), to[i]); p += wcslen(to[i]); }
    }
    return s;
}
// 取 <tag>value</tag>，從 pos 起找；成功回傳 true 並更新 pos 到結尾之後
static bool GetTag(const ws& x, const ws& tag, size_t& pos, ws& val) {
    ws a = L"<" + tag + L">", b = L"</" + tag + L">";
    size_t s = x.find(a, pos);
    if (s == ws::npos) return false;
    size_t e = x.find(b, s + a.size());
    if (e == ws::npos) return false;
    val = XmlUnesc(x.substr(s + a.size(), e - s - a.size()));
    pos = e + b.size();
    return true;
}
static ws TagOr(const ws& x, const ws& tag, const ws& def) {
    size_t p = 0; ws v;
    if (!GetTag(x, tag, p, v)) return def;
    while (!v.empty() && iswspace(v.front())) v.erase(v.begin());
    while (!v.empty() && iswspace(v.back())) v.pop_back();
    return v;
}
static int ClampInt(const ws& s, int def, int lo, int hi) {
    if (s.empty()) return def;
    int v = _wtoi(s.c_str());
    return v < lo ? lo : (v > hi ? hi : v);
}

static Config LoadConfig() {
    Config c; ws x;
    if (!ReadText(g_cfgPath, x)) return c;
    size_t p = 0; ws v;
    while (GetTag(x, L"Folder", p, v)) {
        while (!v.empty() && iswspace(v.front())) v.erase(v.begin());
        while (!v.empty() && iswspace(v.back())) v.pop_back();
        if (!v.empty()) c.paths.push_back(v);
    }
    c.format = TagOr(x, L"Format", c.format) == L"flat" ? L"flat" : L"nested";
    c.conflict = TagOr(x, L"Conflict", c.conflict) == L"overwrite" ? L"overwrite" : L"skip";
    c.dryRun = TagOr(x, L"DryRun", L"false") == L"true";
    c.scanYears = TagOr(x, L"ScanYearFolders", L"false") == L"true";
    c.photoExif = TagOr(x, L"PhotoExif", L"false") == L"true";
    c.rocYear = TagOr(x, L"RocYear", L"false") == L"true";
    c.deleteOld = TagOr(x, L"DeleteOld", L"false") == L"true";
    c.deleteDays = ClampInt(TagOr(x, L"DeleteDays", L"30"), 30, 0, 36500);
    c.schedOn = TagOr(x, L"ScheduleEnabled", L"false") == L"true";
    ws t = TagOr(x, L"Schedule", L"daily");
    c.schedType = (t == L"weekly" || t == L"monthly") ? t : L"daily";
    c.weekday = ClampInt(TagOr(x, L"Weekday", L"1"), 1, 0, 6);
    c.monthDay = ClampInt(TagOr(x, L"MonthDay", L"1"), 1, 1, 28);
    c.time = TagOr(x, L"Time", c.time);
    c.autostart = TagOr(x, L"AutoStart", L"false") == L"true";
    return c;
}
static bool SaveConfig(const Config& c) {
    auto b = [](bool v) { return v ? L"true" : L"false"; };
    ws x = L"<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n<AutoArchive>\r\n  <Folders>\r\n";
    for (auto& p : c.paths) x += L"    <Folder>" + XmlEsc(p) + L"</Folder>\r\n";
    x += L"  </Folders>\r\n";
    x += L"  <Format>" + c.format + L"</Format>\r\n";
    x += L"  <Conflict>" + c.conflict + L"</Conflict>\r\n";
    x += ws(L"  <DryRun>") + b(c.dryRun) + L"</DryRun>\r\n";
    x += ws(L"  <ScanYearFolders>") + b(c.scanYears) + L"</ScanYearFolders>\r\n";
    x += ws(L"  <PhotoExif>") + b(c.photoExif) + L"</PhotoExif>\r\n";
    x += ws(L"  <RocYear>") + b(c.rocYear) + L"</RocYear>\r\n";
    x += ws(L"  <DeleteOld>") + b(c.deleteOld) + L"</DeleteOld>\r\n";
    x += L"  <DeleteDays>" + std::to_wstring(c.deleteDays) + L"</DeleteDays>\r\n";
    x += ws(L"  <ScheduleEnabled>") + b(c.schedOn) + L"</ScheduleEnabled>\r\n";
    x += L"  <Schedule>" + c.schedType + L"</Schedule>\r\n";
    x += L"  <Weekday>" + std::to_wstring(c.weekday) + L"</Weekday>\r\n";
    x += L"  <MonthDay>" + std::to_wstring(c.monthDay) + L"</MonthDay>\r\n";
    x += L"  <Time>" + XmlEsc(c.time) + L"</Time>\r\n";
    x += ws(L"  <AutoStart>") + b(c.autostart) + L"</AutoStart>\r\n";
    x += L"</AutoArchive>\r\n";
    return WriteText(g_cfgPath, x);
}

// ====================================================================
// 紀錄
// ====================================================================
static void LogLine(const ws& msg, const Emit& emit) {
    SYSTEMTIME t; GetLocalTime(&t);
    wchar_t ts[40];
    swprintf_s(ts, L"%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    ws line = ws(ts) + msg;
    {
        std::ofstream f(g_logPath, std::ios::binary | std::ios::app);
        if (f) { std::string s = WToUtf8(line + L"\r\n"); f.write(s.data(), (std::streamsize)s.size()); }
    }
    if (emit) emit(line);
}

// ====================================================================
// 歸檔核心
// ====================================================================
struct Stats { int moved = 0, skipped = 0, deleted = 0, error = 0; };

static bool ValidMonth(const ws& m) { return m.size() == 2 && m >= L"01" && m <= L"12"; }

static bool Classify(const ws& name, ws& y, ws& m) {
    static const std::wregex r1(L"^([0-9]{4})-([0-9]{2})-[0-9]{2}");
    static const std::wregex r2(L"^([0-9]{12,})");
    static const std::wregex r3(L"^([0-9]{4})([0-9]{2})[0-9]{2}(?![0-9])");
    std::wsmatch mm;
    if (std::regex_search(name, mm, r1) && ValidMonth(mm[2].str())) { y = mm[1].str(); m = mm[2].str(); return true; }
    if (std::regex_search(name, mm, r2)) {
        ws s = mm[1].str();
        if (ValidMonth(s.substr(2, 2))) { y = L"20" + s.substr(0, 2); m = s.substr(2, 2); return true; }
    }
    if (std::regex_search(name, mm, r3) && ValidMonth(mm[2].str())) { y = mm[1].str(); m = mm[2].str(); return true; }
    return false;
}

static bool IsTarget(const fs::path& p) {
    ws ext = ToLower(p.extension().wstring());
    if (ext != L".log" && ext != L".txt") return false;
    return ToLower(p.filename().wstring()) != L"archive_history.log";
}

static bool IsPhoto(const fs::path& p) {
    ws e = ToLower(p.extension().wstring());
    return e == L".jpg" || e == L".jpeg" || e == L".tif" || e == L".tiff" || e == L".heic";
}

// 以 WIC 讀取 EXIF 拍攝日期（DateTimeOriginal → DateTimeDigitized → DateTime）。成功回傳 true。
static bool ReadExifDate(const fs::path& p, ws& y, ws& mo, ws& d, ws& hms) {
    static const wchar_t* q[] = {
        L"/app1/ifd/exif/{ushort=36867}", L"/app1/ifd/exif/{ushort=36868}", L"/app1/ifd/{ushort=306}",
        L"/ifd/exif/{ushort=36867}", L"/ifd/exif/{ushort=36868}", L"/ifd/{ushort=306}" };
    HRESULT hi = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool ok = false;
    IWICImagingFactory* f = nullptr; IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICMetadataQueryReader* rd = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) &&
        SUCCEEDED(f->CreateDecoderFromFilename(p.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &fr)) && SUCCEEDED(fr->GetMetadataQueryReader(&rd))) {
        for (auto n : q) {
            PROPVARIANT v; PropVariantInit(&v);
            if (SUCCEEDED(rd->GetMetadataByName(n, &v))) {
                ws t;
                if (v.vt == VT_LPSTR && v.pszVal) t = AcpToW(v.pszVal);
                else if (v.vt == VT_LPWSTR && v.pwszVal) t = v.pwszVal;
                // 格式 YYYY:MM:DD HH:MM:SS
                if (t.size() >= 19 && iswdigit(t[0]) && t[4] == L':' && t[7] == L':' && t[10] == L' ' && t[13] == L':' && t[16] == L':') {
                    ws yy = t.substr(0, 4), mm = t.substr(5, 2), dd = t.substr(8, 2);
                    int day = _wtoi(dd.c_str());
                    if (yy != L"0000" && ValidMonth(mm) && day >= 1 && day <= 31) {
                        y = yy; mo = mm; d = dd; hms = t.substr(11, 2) + t.substr(14, 2) + t.substr(17, 2);
                        ok = true;
                    }
                }
            }
            PropVariantClear(&v);
            if (ok) break;
        }
    }
    if (rd) rd->Release(); if (fr) fr->Release(); if (dec) dec->Release(); if (f) f->Release();
    if (SUCCEEDED(hi)) CoUninitialize();
    return ok;
}

static bool OlderThanDays(const fs::path& p, int days) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d)) return false;
    FILETIME now; GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER a, b;
    a.LowPart = d.ftLastWriteTime.dwLowDateTime; a.HighPart = d.ftLastWriteTime.dwHighDateTime;
    b.LowPart = now.dwLowDateTime; b.HighPart = now.dwHighDateTime;
    ULONGLONG span = (ULONGLONG)days * 86400ULL * 10000000ULL;
    return b.QuadPart > a.QuadPart && (b.QuadPart - a.QuadPart) > span;
}

static ws Rel(const fs::path& f, const fs::path& root) {
    return f.lexically_relative(root).wstring();
}

// 刪除：根目錄與歸檔資料夾內、符合命名規則且修改時間超過 days 日的 .log/.txt
static void Purge(const fs::path& root, int days, bool dry, Stats& st, const Emit& emit) {
    static const std::wregex rYM(L"^[0-9]{4}(\\([0-9]{1,3}\\))?-[0-9]{2}$"), rY(L"^[0-9]{4}(\\([0-9]{1,3}\\))?$"), rM(L"^[0-9]{2}$");
    ws tag = dry ? L"[試跑] " : L"";
    std::vector<fs::path> dirs{ root };
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (!it->is_directory(e2)) continue;
        ws n = it->path().filename().wstring();
        if (std::regex_match(n, rYM)) dirs.push_back(it->path());
        else if (std::regex_match(n, rY)) {
            std::error_code e3;
            for (fs::directory_iterator s(it->path(), e3), se; !e3 && s != se; s.increment(e3)) {
                std::error_code e4;
                if (s->is_directory(e4) && std::regex_match(s->path().filename().wstring(), rM)) dirs.push_back(s->path());
            }
        }
    }
    if (ec) { st.error++; LogLine(L"錯誤: 掃描刪除目標失敗: " + ErrMsg(ec), emit); return; }
    for (auto& d : dirs) {
        std::vector<fs::path> files;
        std::error_code e1;
        for (fs::directory_iterator it(d, e1), end; !e1 && it != end; it.increment(e1)) {
            std::error_code e2;
            if (it->is_regular_file(e2)) files.push_back(it->path());
        }
        if (e1) { st.error++; LogLine(L"錯誤: " + d.wstring() + L": " + ErrMsg(e1), emit); continue; }
        std::sort(files.begin(), files.end());
        for (auto& f : files) {
            ws y, m;
            if (!IsTarget(f) || !Classify(f.filename().wstring(), y, m)) continue;
            if (!OlderThanDays(f, days)) continue;
            if (!dry) {
                std::error_code e5;
                fs::remove(f, e5);
                if (e5) { st.error++; LogLine(L"錯誤: 刪除 " + f.filename().wstring() + L": " + ErrMsg(e5), emit); continue; }
            }
            st.deleted++;
            LogLine(tag + L"刪除(超過" + std::to_wstring(days) + L"日): " + Rel(f, root), emit);
        }
    }
}

// 年份資料夾名稱：西元年；啟用時加註民國年，如 2024(113)。西元 1911 年以前不加註。
static ws YearLabel(const ws& y, bool roc) {
    int n = _wtoi(y.c_str()) - 1911;
    return (roc && n >= 1) ? y + L"(" + std::to_wstring(n) + L")" : y;
}

static Stats Archive(const ws& rootS, const ws& fmt, const ws& conflict, bool dry, int delDays, bool scan, bool photoOn, bool roc, const Emit& emit) {
    static const std::wregex rY(L"^[0-9]{4}(\\([0-9]{1,3}\\))?$");
    Stats st;
    fs::path root(rootS);
    ws tag = dry ? L"[試跑] " : L"";
    LogLine(L"=== 開始歸檔 path=" + rootS + L" format=" + fmt + L" conflict=" + conflict +
            L" dry=" + (dry ? L"1" : L"0") + L" deleteDays=" + std::to_wstring(delDays) +
            L" scanYears=" + (scan ? L"1" : L"0") + L" photoExif=" + (photoOn ? L"1" : L"0") + L" roc=" + (roc ? L"1" : L"0") + L" ===", emit);

    std::vector<fs::path> files, yearDirs;
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_regular_file(e2)) files.push_back(it->path());
        else if (scan && it->is_directory(e2) && std::regex_match(it->path().filename().wstring(), rY))
            yearDirs.push_back(it->path());
    }
    if (ec) { st.error++; LogLine(L"錯誤: 無法讀取資料夾: " + ErrMsg(ec), emit); return st; }
    for (auto& d : yearDirs) {
        std::error_code e3;
        for (fs::directory_iterator it(d, e3), end; !e3 && it != end; it.increment(e3)) {
            std::error_code e4;
            if (it->is_regular_file(e4)) files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());

    for (auto& f : files) {
        bool photo = photoOn && IsPhoto(f);
        if (!photo && !IsTarget(f)) continue;
        ws name = f.filename().wstring();
        ws label = Rel(f, root);
        bool fromYearDir = (label != name);
        ws y, mo, dd, hms;
        bool renamed = false;
        if (photo && ReadExifDate(f, y, mo, dd, hms)) renamed = true;
        else if (!Classify(name, y, mo)) {
            if (fromYearDir) continue;   // 年份資料夾內不符規則者：不計、不記
            st.skipped++;
            LogLine(tag + (photo ? L"略過(照片無EXIF日期): " : L"略過(不符規則): ") + label, emit);
            continue;
        }
        ws yl = YearLabel(y, roc);
        ws rel = (fmt == L"flat") ? (yl + L"-" + mo) : (yl + L"\\" + mo);
        fs::path destDir = root / rel, dest = destDir / name;
        if (renamed) {
            // 年.月.日-時分秒.副檔名；同秒不同內容的照片加 -2、-3…；同大小視為重複，依「同名檔案」設定處理
            ws base = y + L"." + mo + L"." + dd + L"-" + hms, ext = f.extension().wstring();
            std::error_code es;
            for (int n = 1; n < 1000; ++n) {
                ws nm = base + (n == 1 ? L"" : L"-" + std::to_wstring(n)) + ext;
                dest = destDir / nm;
                if (!fs::exists(dest, es)) break;
                if (fs::file_size(dest, es) == fs::file_size(f, es)) break;
            }
        }
        std::error_code e1;
        bool exists = fs::exists(dest, e1);
        if (exists && conflict != L"overwrite") {
            st.skipped++;
            LogLine(tag + L"略過(同名已存在): " + label, emit);
            continue;
        }
        if (!dry) {
            std::error_code e2;
            fs::create_directories(destDir, e2);
            if (e2) { st.error++; LogLine(L"錯誤: " + label + L": " + ErrMsg(e2), emit); continue; }
            if (exists) {
                fs::remove(dest, e2);
                if (e2) { st.error++; LogLine(L"錯誤: " + label + L": " + ErrMsg(e2), emit); continue; }
            }
            fs::rename(f, dest, e2);   // 檔案被占用等：記錄後繼續
            if (e2) { st.error++; LogLine(L"錯誤: " + label + L": " + ErrMsg(e2), emit); continue; }
        }
        st.moved++;
        LogLine(tag + L"搬移" + (exists ? L"(覆蓋)" : L"") + L": " + label + L" -> " + rel + (renamed ? L"\\" + dest.filename().wstring() : L""), emit);
    }
    if (delDays > 0) Purge(root, delDays, dry, st, emit);
    LogLine(L"=== 完成 已搬移=" + std::to_wstring(st.moved) + L" 略過=" + std::to_wstring(st.skipped) +
            L" 已刪除=" + std::to_wstring(st.deleted) + L" 錯誤=" + std::to_wstring(st.error) + L" ===", emit);
    return st;
}

// ====================================================================
// 排程計算 / 開機自動啟動 / 環境檢查
// ====================================================================
static bool ParseHHMM(const ws& s, int& hh, int& mm) {
    static const std::wregex r(L"^([01][0-9]|2[0-3]):([0-5][0-9])$");
    std::wsmatch m;
    if (!std::regex_match(s, m, r)) return false;
    hh = _wtoi(m[1].str().c_str()); mm = _wtoi(m[2].str().c_str());
    return true;
}
static time_t NextRun(const Config& c) {
    int hh, mm;
    if (!ParseHHMM(c.time, hh, mm)) return 0;
    time_t now = time(nullptr);
    for (int add = 0; add <= 62; ++add) {
        time_t base = now + (time_t)add * 86400;
        tm t; localtime_s(&t, &base);
        t.tm_hour = hh; t.tm_min = mm; t.tm_sec = 0; t.tm_isdst = -1;
        time_t cand = mktime(&t);   // 同時重算 tm_wday / tm_mday
        if (cand <= now) continue;
        if (c.schedType == L"daily") return cand;
        if (c.schedType == L"weekly" && t.tm_wday == c.weekday) return cand;
        if (c.schedType == L"monthly" && t.tm_mday == c.monthDay) return cand;
    }
    return 0;
}

static void ApplyAutostart(bool on) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, 0,
                        KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return;
    if (on) {
        ws v = L"\"" + g_exe.wstring() + L"\" --tray";
        RegSetValueExW(k, L"AutoArchive", 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(k, L"AutoArchive");
    }
    RegCloseKey(k);
}

// ---- Windows 工作排程器（schtasks.exe）----
// 工作內容只有「<exe> --run-config」，路徑與選項在執行時由 AutoArchive.xml 讀取，不受 /TR 長度限制。
static const wchar_t* kTaskName = L"AutoArchiveFiles";

static bool RunHidden(ws cmd, DWORD& code, ws& out) {
    // 一律執行 System32 的 schtasks.exe，避免誤執行程式資料夾內的同名檔案
    wchar_t sys[MAX_PATH];
    UINT len = GetSystemDirectoryW(sys, MAX_PATH);
    if (!len || len >= MAX_PATH) return false;
    const ws app = ws(sys) + L"\\schtasks.exe";
    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return false;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{}; si.cb = sizeof(si); si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    si.hStdOutput = wr; si.hStdError = wr; si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(app.c_str(), cmd.data(),nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(wr);
    if (!ok) { CloseHandle(rd); return false; }
    std::string buf; char tmp[512]; DWORD n;
    while (ReadFile(rd, tmp, sizeof(tmp), &n, nullptr) && n) buf.append(tmp, n);
    WaitForSingleObject(pi.hProcess, 30000);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread); CloseHandle(rd);
    out = AcpToW(buf);
    return true;
}

// 依設定建立／更新或刪除工作。回傳空字串代表成功，否則為錯誤訊息。
static ws ApplyTaskNow(const Config& c);
static ws ApplyTask(const Config& c) {
    static ws lastSig;   // 設定沒變就不重複呼叫 schtasks
    ws sig = std::to_wstring(c.schedOn) + L"|" + c.schedType + L"|" + std::to_wstring(c.weekday) + L"|" +
             std::to_wstring(c.monthDay) + L"|" + c.time + L"|" + g_exe.wstring();
    if (sig == lastSig) return ws();
    int hh, mm;
    if (c.schedOn && !ParseHHMM(c.time, hh, mm)) return L"時間格式需為 HH:MM（24 小時制）";
    ws r = ApplyTaskNow(c);
    if (r.empty()) lastSig = sig;
    return r;
}
static ws ApplyTaskNow(const Config& c) {
    DWORD code = 0; ws out;
    if (!c.schedOn) {
        if (!RunHidden(L"schtasks.exe /Delete /TN " + ws(kTaskName) + L" /F", code, out)) return L"無法執行 schtasks.exe";
        return ws();   // 工作不存在時回傳非 0，視為正常
    }
    static const wchar_t* wd[] = { L"SUN", L"MON", L"TUE", L"WED", L"THU", L"FRI", L"SAT" };
    ws sc = L"/SC DAILY";
    if (c.schedType == L"weekly") sc = ws(L"/SC WEEKLY /D ") + wd[std::clamp(c.weekday, 0, 6)];
    else if (c.schedType == L"monthly") sc = L"/SC MONTHLY /D " + std::to_wstring(std::clamp(c.monthDay, 1, 28));
    ws cmd = L"schtasks.exe /Create /TN " + ws(kTaskName) + L" /TR \"\\\"" + g_exe.wstring() + L"\\\" --run-config\" " +
             sc + L" /ST " + c.time + L" /F";
    if (!RunHidden(cmd, code, out)) return L"無法執行 schtasks.exe";
    if (code != 0) { while (!out.empty() && (out.back() == L'\r' || out.back() == L'\n')) out.pop_back(); return out.empty() ? L"schtasks 失敗" : out; }
    return ws();
}

// 啟動環境檢查。回傳空字串代表正常。
// 本程式以 /MT 靜態連結 C++ 執行階段，不需要 VC++ Redistributable；實際依賴只有「可寫入的程式資料夾」。
static ws CheckEnvironment() {
    fs::path probe = g_baseDir / L".aa_write_test.tmp";
    {
        std::ofstream f(probe, std::ios::binary | std::ios::trunc);
        if (!f) {
            return L"無法寫入程式所在資料夾，設定檔與紀錄檔將無法儲存：\r\n" + g_baseDir.wstring() +
                   L"\r\n\r\n請將程式移到可寫入的資料夾（例如 D:\\Tools\\AutoArchive），\r\n或在「系統管理員 命令提示字元」執行以下指令授權：\r\n\r\n"
                   L"icacls \"" + g_baseDir.wstring() + L"\" /grant \"%USERNAME%\":(OI)(CI)M";
        }
    }
    std::error_code ec; fs::remove(probe, ec);
    return ws();
}

// ====================================================================
// CLI
// ====================================================================
// 工作排程器入口：讀取 AutoArchive.xml 並依其設定歸檔（不再確認刪除）。
static int RunFromConfig() {
    Config c = LoadConfig();
    LogLine(L"排程觸發(工作排程器)", nullptr);
    if (c.paths.empty()) { LogLine(L"錯誤: 設定檔沒有目標資料夾", nullptr); return 2; }
    int days = c.deleteOld ? c.deleteDays : 0, rc = 0;
    for (auto& p : c.paths) {
        std::error_code ec;
        if (!fs::is_directory(fs::path(p), ec)) { LogLine(L"錯誤: 無效的資料夾: " + p, nullptr); rc = std::max(rc, 2); continue; }
        Stats st = Archive(p, c.format, c.conflict, false, days, c.scanYears, c.photoExif, c.rocYear, nullptr);
        if (st.error > 0) rc = std::max(rc, 1);
    }
    return rc;
}

static int RunCli(int argc, wchar_t** argv) {
    if (argc == 2 && ws(argv[1]) == L"--run-config") return RunFromConfig();
    std::vector<ws> paths; ws fmt = L"nested", conflict = L"skip"; int days = 0; bool scan = false, photo = false, roc = false;
    for (int i = 1; i < argc; ++i) {
        ws a = argv[i];
        auto next = [&](ws& out) { if (i + 1 >= argc) return false; out = argv[++i]; return true; };
        ws v;
        if (a == L"--path") { if (!next(v)) { LogLine(L"錯誤: --path 缺少值", nullptr); return 2; } paths.push_back(v); }
        else if (a == L"--format") { if (!next(fmt)) return 2; }
        else if (a == L"--conflict") { if (!next(conflict)) return 2; }
        else if (a == L"--delete-days") { if (!next(v)) return 2; days = std::max(0, _wtoi(v.c_str())); }
        else if (a == L"--scan-years") scan = true;
        else if (a == L"--photo-exif") photo = true;
        else if (a == L"--roc-year") roc = true;
        else if (a == L"--silent") {}
        else { LogLine(L"錯誤: 未知參數: " + a, nullptr); return 2; }
    }
    if (fmt != L"nested" && fmt != L"flat") { LogLine(L"錯誤: --format 需為 nested|flat", nullptr); return 2; }
    if (conflict != L"skip" && conflict != L"overwrite") { LogLine(L"錯誤: --conflict 需為 skip|overwrite", nullptr); return 2; }
    if (paths.empty()) { LogLine(L"錯誤: 缺少 --path", nullptr); return 2; }
    int rc = 0;
    for (auto& p : paths) {   // 逐一處理；某資料夾無效不影響其他
        std::error_code ec;
        if (!fs::is_directory(fs::path(p), ec)) { LogLine(L"錯誤: 無效的 --path: " + p, nullptr); rc = std::max(rc, 2); continue; }
        Stats st = Archive(p, fmt, conflict, false, days, scan, photo, roc, nullptr);
        if (st.error > 0) rc = std::max(rc, 1);
    }
    return rc;
}

// ====================================================================
// GUI（單一無邊框分層視窗，全部自繪 + Hit-Test）
// ====================================================================
enum {
    ID_TAB = 100, ID_LST_PATHS, ID_ED_PATH, ID_BTN_BROWSE, ID_BTN_ADD, ID_BTN_UPD, ID_BTN_REM,
    ID_RB_NESTED, ID_RB_FLAT, ID_RB_SKIP, ID_RB_OVER,
    ID_CHK_SCAN, ID_CHK_DEL, ID_ED_DAYS, ID_CHK_DRY, ID_CHK_PHOTO, ID_CHK_ROC,
    ID_CHK_SCHED, ID_RB_DAILY, ID_RB_WEEKLY, ID_RB_MONTHLY, ID_CB_WEEK, ID_CB_DAY, ID_ED_TIME, ID_CHK_AUTO,
    ID_BTN_RUN, ID_BTN_SAVE, ID_LBL_STAT, ID_ED_LOG,
    ID_LBL_PATHS, ID_LBL_FMT, ID_LBL_CONF, ID_LBL_OPT, ID_LBL_TYPE, ID_LBL_WEEK, ID_LBL_DAY, ID_LBL_TIME, ID_LBL_NEXT,
    ID_LBL_DELTXT, ID_LBL_HINT, ID_LOGO,
    ID_TAB2, ID_BTN_MIN, ID_BTN_CLOSE,
    ID_TAB3, ID_LBL_ABOUT_NAME, ID_LBL_ABOUT_VER, ID_LBL_ABOUT_COPY, ID_LBL_ABOUT_ENV,
    ID_TXT_ABOUT_NAME, ID_TXT_ABOUT_VER, ID_TXT_ABOUT_COPY, ID_TXT_ABOUT_ENV,
    ID_MENU_OPEN = 300, ID_MENU_RUN, ID_MENU_EXIT,
    ID_MENU_COPY, ID_MENU_SELALL
};
#define WM_TRAY (WM_APP + 1)
#define WM_RENDER (WM_APP + 2)    // 合併重繪要求
#define WM_ENDEDIT (WM_APP + 3)   // 輸入框失去作用中狀態（wParam = 世代編號）
#define WM_EDITKEY (WM_APP + 4)   // 輸入框的 Tab / Enter / Esc
#define IDI_APP 101

static const wchar_t* kEditHostClass = L"AutoArchiveEditHost";

// ---- RAII ----
struct GdiDeleter { void operator()(void* o) const { DeleteObject((HGDIOBJ)o); } };
using FontPtr = std::unique_ptr<std::remove_pointer_t<HFONT>, GdiDeleter>;
using BrushPtr = std::unique_ptr<std::remove_pointer_t<HBRUSH>, GdiDeleter>;
struct IconDeleter { void operator()(HICON i) const { DestroyIcon(i); } };
using IconPtr = std::unique_ptr<std::remove_pointer_t<HICON>, IconDeleter>;
struct MenuDeleter { void operator()(HMENU m) const { DestroyMenu(m); } };
using MenuPtr = std::unique_ptr<std::remove_pointer_t<HMENU>, MenuDeleter>;

// 由上而下的 32bpp DIB（預乘 Alpha），GDI+ 畫圖形、GDI 畫文字
struct Surface {
    HDC dc = nullptr;
    HBITMAP bmp = nullptr;
    HGDIOBJ old = nullptr;
    DWORD* bits = nullptr;
    int w = 0, h = 0;
    Surface() = default;
    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;
    ~Surface() { Reset(); }
    void Reset() {
        if (dc && old) SelectObject(dc, old);
        if (bmp) DeleteObject(bmp);
        if (dc) DeleteDC(dc);
        dc = nullptr; bmp = nullptr; old = nullptr; bits = nullptr; w = h = 0;
    }
    bool Resize(int nw, int nh) {
        Reset();
        dc = CreateCompatibleDC(nullptr);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = nw;
        bi.bmiHeader.biHeight = -nh;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* p = nullptr;
        bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &p, nullptr, 0);
        if (!dc || !bmp) return false;
        old = SelectObject(dc, bmp);
        bits = (DWORD*)p; w = nw; h = nh;
        return true;
    }
};

struct GdiplusScope {
    ULONG_PTR token = 0;
    GdiplusScope() { Gdiplus::GdiplusStartupInput in; Gdiplus::GdiplusStartup(&token, &in, nullptr); }
    ~GdiplusScope() { if (token) Gdiplus::GdiplusShutdown(token); }
};

// ---- 元件模型 ----
enum class WT { Label, Text, Tab, TitleBtn, Button, Check, Radio, Edit, Combo, List, Log };
struct Widget {
    int id;
    WT type;
    int page;        // -1 = 所有分頁；-2 = 僅前兩個分頁
    int group;       // 單選鈕群組
    RECT r;          // 邏輯像素，相對於卡片左上角
    ws text;
    bool checked = false;
    bool enabled = true;
    int sel = -1;                // 下拉選單目前索引
    std::vector<ws> items;       // 下拉選單項目
};

// 自繪捲動區（清單與紀錄共用），單位為實際像素
struct ScrollBox { int sx = 0, sy = 0, cw = 0, ch = 0; };
struct ScrollGeo { RECT view, vbar, hbar, vth, hth; bool v, h; };
struct LogPos { int line = 0, col = 0; };

static HINSTANCE g_hInst;
static HWND g_hwnd;
static HICON g_icon;
static bool g_running = false, g_trayOn = false, g_quit = false;
static UINT g_msgTaskbar;

static std::vector<Widget> g_w;
static int g_page = 0, g_focus = 0, g_hover = 0, g_press = 0;
static bool g_focusCue = false, g_renderPosted = false, g_baseDirty = true, g_tracking = false;
static float g_s = 1.0f;
static int g_cardH = theme::kCardMaxH;
static Surface g_surf;
static std::vector<DWORD> g_base;       // 底圖快取（光暈 + 卡片）
static FontPtr g_fUi, g_fUiB, g_fMono;
static IconPtr g_titleIcon;

static std::vector<ws> g_list;          // 目標資料夾
static int g_listSel = -1;
static std::vector<ws> g_log;           // 紀錄（逐行）
static std::vector<int> g_logW;         // 各行像素寬
static size_t g_logChars = 0;
static LogPos g_anchor, g_caret;
static ScrollBox g_sbList, g_sbLog;
static int g_dragId = 0, g_dragAxis = 0, g_dragFrom = 0, g_dragScroll = 0;   // axis: 1=垂直 2=水平 3=選取文字

static HWND g_host = nullptr, g_edit = nullptr;   // 依需要建立的輸入框
static int g_editId = 0, g_editGen = 0;
static BrushPtr g_fieldBrush, g_menuBrush;
static int g_menuCombo = 0;

static void UpdateSchedUi();
static void OnWidget(int id);
static void BeginEdit(int id, int clickX);
static void Render();
static void ShowTab(int i);

static Widget* Wg(int id) {
    for (auto& w : g_w) if (w.id == id) return &w;
    return nullptr;
}
static void Invalidate() {
    if (g_hwnd && !g_renderPosted) g_renderPosted = PostMessageW(g_hwnd, WM_RENDER, 0, 0) != FALSE;
}

static ws GetText(int id) { Widget* w = Wg(id); return w ? w->text : ws(); }
static void SetText(int id, const ws& t) {
    Widget* w = Wg(id);
    if (!w) return;
    w->text = t;
    if (g_edit && g_editId == id) {
        int n = GetWindowTextLengthW(g_edit);
        ws cur(n + 1, 0);
        GetWindowTextW(g_edit, &cur[0], n + 1);
        cur.resize(n);
        if (cur != t) SetWindowTextW(g_edit, t.c_str());
    }
    Invalidate();
}
static bool Checked(int id) { Widget* w = Wg(id); return w && w->checked; }
static void SetChecked(int id, bool v) { if (Widget* w = Wg(id)) { w->checked = v; Invalidate(); } }
static void EnableW(int id, bool v) { if (Widget* w = Wg(id)) { w->enabled = v; Invalidate(); } }

// ---- 座標與字型 ----
static int Px(int v) { return (int)lround(v * g_s); }
static RECT PxRect(const RECT& r) {   // 卡片邏輯座標 -> 視窗像素
    return RECT{ Px(theme::kGlow + r.left), Px(theme::kGlow + r.top), Px(theme::kGlow + r.right), Px(theme::kGlow + r.bottom) };
}
static FontPtr MakeFont(const wchar_t* face, int weight) {
    return FontPtr(CreateFontW(-Px(theme::kFontPx), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                               CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face));
}
static FontPtr MakeMono() {
    FontPtr f = MakeFont(theme::kMonoFont, FW_NORMAL);
    wchar_t face[LF_FACESIZE] = {};
    HGDIOBJ old = SelectObject(g_surf.dc, f.get());
    GetTextFaceW(g_surf.dc, LF_FACESIZE, face);
    SelectObject(g_surf.dc, old);
    if (_wcsicmp(face, theme::kMonoFont) != 0) f = MakeFont(theme::kMonoFallback, FW_NORMAL);
    return f;
}
static int TextWidth(const ws& s, HFONT f) {
    if (!g_surf.dc || s.empty()) return 0;
    HGDIOBJ old = SelectObject(g_surf.dc, f);
    SIZE sz{};
    GetTextExtentPoint32W(g_surf.dc, s.c_str(), (int)s.size(), &sz);
    SelectObject(g_surf.dc, old);
    return sz.cx;
}
static int FontHeight(HFONT f) {
    HGDIOBJ old = SelectObject(g_surf.dc, f);
    TEXTMETRICW tm{};
    GetTextMetricsW(g_surf.dc, &tm);
    SelectObject(g_surf.dc, old);
    return std::max(1, (int)tm.tmHeight);
}

// ---- 捲動區 ----
static RECT BoxInner(int id) {
    RECT r = PxRect(Wg(id)->r);
    InflateRect(&r, -std::max(1, Px(2)), -std::max(1, Px(2)));
    return r;
}
static ScrollBox& Box(int id) { return id == ID_LST_PATHS ? g_sbList : g_sbLog; }
static int LineH(int id) { return id == ID_LST_PATHS ? Px(theme::kRowPx) : FontHeight(g_fMono.get()); }
static void Thumb(const RECT& bar, bool vert, int view, int content, int pos, RECT& out) {
    int len = vert ? bar.bottom - bar.top : bar.right - bar.left;
    int tl = std::min(len, std::max(Px(20), content > 0 ? (int)((long long)len * view / content) : len));
    int tp = content > view ? (int)((long long)(len - tl) * pos / (content - view)) : 0;
    out = bar;
    if (vert) { out.top = bar.top + tp; out.bottom = out.top + tl; }
    else { out.left = bar.left + tp; out.right = out.left + tl; }
}
// 依內容大小決定捲軸，並把捲動位置限制在範圍內
static ScrollGeo Geo(int id) {
    ScrollGeo g{};
    ScrollBox& b = Box(id);
    if (id == ID_LST_PATHS) {
        b.ch = (int)g_list.size() * LineH(id);
        b.cw = 0;
        for (auto& s : g_list) b.cw = std::max(b.cw, TextWidth(s, g_fMono.get()) + Px(12));
    } else {
        b.ch = (int)g_log.size() * LineH(id);
        b.cw = 0;
        for (int w : g_logW) b.cw = std::max(b.cw, w + Px(12));
    }
    RECT in = BoxInner(id);
    int t = Px(theme::kBarPx), w = in.right - in.left, h = in.bottom - in.top;
    g.v = b.ch > h;
    g.h = b.cw > w - (g.v ? t : 0);
    if (g.h && !g.v) g.v = b.ch > h - t;
    g.view = in;
    if (g.v) g.view.right -= t;
    if (g.h) g.view.bottom -= t;
    int vw = g.view.right - g.view.left, vh = g.view.bottom - g.view.top;
    b.sx = std::max(0, std::min(b.sx, b.cw - vw));
    b.sy = std::max(0, std::min(b.sy, b.ch - vh));
    if (g.v) { g.vbar = { g.view.right, g.view.top, in.right, g.view.bottom }; Thumb(g.vbar, true, vh, b.ch, b.sy, g.vth); }
    if (g.h) { g.hbar = { g.view.left, g.view.bottom, g.view.right, in.bottom }; Thumb(g.hbar, false, vw, b.cw, b.sx, g.hth); }
    return g;
}
static void ScrollBy(int id, int dx, int dy) {
    Box(id).sx += dx; Box(id).sy += dy;
    Geo(id);
    Invalidate();
}
static void EnsureListVisible() {
    if (g_listSel < 0 || !g_surf.dc) return;
    ScrollGeo g = Geo(ID_LST_PATHS);
    int lh = LineH(ID_LST_PATHS), top = g_listSel * lh, vh = g.view.bottom - g.view.top;
    if (top < g_sbList.sy) g_sbList.sy = top;
    else if (top + lh > g_sbList.sy + vh) g_sbList.sy = top + lh - vh;
    Geo(ID_LST_PATHS);
}
static void SelectList(int i) {   // 選取項目 -> 帶入輸入欄，可直接修改
    if (i < 0 || i >= (int)g_list.size()) return;
    g_listSel = i;
    EnsureListVisible();
    SetText(ID_ED_PATH, g_list[i]);
}

// ---- 紀錄 ----
static void ClearLog() {
    g_log.clear(); g_logW.clear(); g_logChars = 0;
    g_anchor = g_caret = LogPos{};
    g_sbLog = ScrollBox{};
    Invalidate();
}
static bool LogBefore(const LogPos& a, const LogPos& b) { return a.line < b.line || (a.line == b.line && a.col < b.col); }
static ws LogSelection() {
    LogPos a = g_anchor, b = g_caret;
    if (LogBefore(b, a)) std::swap(a, b);
    ws out;
    for (int i = a.line; i <= b.line && i < (int)g_log.size(); ++i) {
        int from = i == a.line ? a.col : 0;
        int to = i == b.line ? b.col : (int)g_log[i].size();
        out += g_log[i].substr(from, to - from);
        if (i < b.line) out += L"\r\n";
    }
    return out;
}
static void SelectAllLog() { g_anchor = LogPos{}; g_caret = LogPos{ (int)g_log.size(), 0 }; Invalidate(); }
static void CopyLog() {
    ws s = LogSelection();
    if (s.empty() || !OpenClipboard(g_hwnd)) return;
    EmptyClipboard();
    HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * sizeof(wchar_t));
    if (m) {
        if (void* p = GlobalLock(m)) {
            memcpy(p, s.c_str(), (s.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(m);
        }
        if (!SetClipboardData(CF_UNICODETEXT, m)) GlobalFree(m);
    }
    CloseClipboard();
}
static LogPos LogHit(POINT pt) {
    LogPos p;
    if (g_log.empty()) return p;
    ScrollGeo g = Geo(ID_ED_LOG);
    int lh = LineH(ID_ED_LOG), y = pt.y - g.view.top + g_sbLog.sy;
    if (y < 0) return p;
    p.line = y / lh;
    if (p.line >= (int)g_log.size()) return LogPos{ (int)g_log.size(), 0 };
    const ws& s = g_log[p.line];
    int x = pt.x - g.view.left - Px(4) + g_sbLog.sx;
    if (x <= 0 || s.empty()) return p;
    HGDIOBJ old = SelectObject(g_surf.dc, g_fMono.get());
    std::vector<int> dx(s.size());
    SIZE sz{}; int fit = 0;
    GetTextExtentExPointW(g_surf.dc, s.c_str(), (int)s.size(), INT_MAX, &fit, dx.data(), &sz);
    SelectObject(g_surf.dc, old);
    int col = 0;
    while (col < (int)s.size() && x > ((col ? dx[col - 1] : 0) + dx[col]) / 2) ++col;
    if (col > 0 && col < (int)s.size() && s[col] >= 0xDC00 && s[col] <= 0xDFFF) ++col;
    p.col = col;
    return p;
}
static void AppendLog(const ws& line) {
    if (g_logChars > 200000) ClearLog();
    size_t at = 0;
    for (;;) {
        size_t e = line.find(L'\n', at);
        ws part = line.substr(at, e == ws::npos ? ws::npos : e - at);
        if (!part.empty() && part.back() == L'\r') part.pop_back();
        g_logChars += part.size() + 2;
        g_logW.push_back(TextWidth(part, g_fMono.get()));
        g_log.push_back(std::move(part));
        if (e == ws::npos) break;
        at = e + 1;
    }
    g_anchor = g_caret = LogPos{ (int)g_log.size(), 0 };
    g_sbLog.sx = 0;
    g_sbLog.sy = INT_MAX / 2;   // 捲到最後
    if (g_surf.dc) Geo(ID_ED_LOG);
    Invalidate();
}

// ---- 繪圖 ----
struct TextCmd { RECT r, clip; ws t; HFONT f; COLORREF c; UINT flags; bool fill; };

static Gdiplus::Color Gc(COLORREF c, int a = 255) {
    return Gdiplus::Color((BYTE)a, GetRValue(c), GetGValue(c), GetBValue(c));
}
static COLORREF Mix(COLORREF a, COLORREF b, int pct) {   // a 與 b 混合，pct = b 所占百分比
    return RGB((GetRValue(a) * (100 - pct) + GetRValue(b) * pct) / 100,
               (GetGValue(a) * (100 - pct) + GetGValue(b) * pct) / 100,
               (GetBValue(a) * (100 - pct) + GetBValue(b) * pct) / 100);
}
static Gdiplus::RectF Rf(const RECT& r) {
    return Gdiplus::RectF((float)r.left, (float)r.top, (float)(r.right - r.left), (float)(r.bottom - r.top));
}
static void RoundPath(Gdiplus::GraphicsPath& p, const Gdiplus::RectF& r, float rad) {
    float d = std::min(rad * 2, std::min(r.Width, r.Height));
    if (d <= 0) { p.AddRectangle(r); return; }
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    p.CloseFigure();
}
static void FillRound(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float rad, const Gdiplus::Color& c) {
    Gdiplus::GraphicsPath p; RoundPath(p, r, rad);
    Gdiplus::SolidBrush b(c);
    g.FillPath(&b, &p);
}
static void StrokeRound(Gdiplus::Graphics& g, Gdiplus::RectF r, float rad, const Gdiplus::Color& c, float width) {
    r.Inflate(-width / 2, -width / 2);
    Gdiplus::GraphicsPath p; RoundPath(p, r, rad);
    Gdiplus::Pen pen(c, width);
    g.DrawPath(&pen, &p);
}

// 底圖：依到卡片（圓角矩形）的距離逐像素計算光暈，再畫卡片
static void RenderBase() {
    const int W = g_surf.w, H = g_surf.h;
    const float rad = (float)theme::kRadius;
    const float hw = theme::kCardW / 2.0f, hh = g_cardH / 2.0f;
    for (int y = 0; y < H; ++y) {
        DWORD* row = g_surf.bits + (size_t)y * W;
        float ly = (y + 0.5f) / g_s - theme::kGlow - hh;
        for (int x = 0; x < W; ++x) {
            float lx = (x + 0.5f) / g_s - theme::kGlow - hw;
            float qx = fabsf(lx) - (hw - rad), qy = fabsf(ly) - (hh - rad);
            float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
            float d = sqrtf(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - rad;
            DWORD v = 0;
            if (d < theme::kGlow) {
                float t = 1.0f - std::max(d, 0.0f) / theme::kGlow;
                int a = (int)(theme::kGlowAlpha * t * t + 0.5f);
                v = ((DWORD)a << 24) | ((DWORD)(GetRValue(theme::kGlowColor) * a / 255) << 16) |
                    ((DWORD)(GetGValue(theme::kGlowColor) * a / 255) << 8) | (DWORD)(GetBValue(theme::kGlowColor) * a / 255);
            }
            row[x] = v;
        }
    }
    {
        Gdiplus::Bitmap bm(W, H, W * 4, PixelFormat32bppPARGB, (BYTE*)g_surf.bits);
        Gdiplus::Graphics g(&bm);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        RECT card{ 0, 0, theme::kCardW, g_cardH };
        Gdiplus::RectF cr = Rf(PxRect(card));
        Gdiplus::GraphicsPath cp; RoundPath(cp, cr, rad * g_s);
        Gdiplus::LinearGradientBrush gb(Gdiplus::PointF(0, cr.Y - 1), Gdiplus::PointF(0, cr.Y + cr.Height + 1),
                                        Gc(theme::kNavyTop), Gc(theme::kNavy));
        g.FillPath(&gb, &cp);
        StrokeRound(g, cr, rad * g_s, Gc(theme::kWhite, theme::kBorderAlpha), std::max(1.0f, (float)Px(1)));
        RECT sep{ 16, theme::kTitleH, theme::kCardW - 16, theme::kTitleH + 1 };
        Gdiplus::SolidBrush line(Gc(theme::kWhite, 24));
        g.FillRectangle(&line, Rf(PxRect(sep)));
        g.Flush(Gdiplus::FlushIntentionSync);
    }
    g_base.assign(g_surf.bits, g_surf.bits + (size_t)W * H);
    g_baseDirty = false;
}

static const theme::Pill& PillOf(int id) {
    switch (id) {
    case ID_LBL_PATHS: return theme::kPillPaths;
    case ID_LBL_FMT: return theme::kPillFmt;
    case ID_LBL_CONF: return theme::kPillConf;
    case ID_LBL_OPT: return theme::kPillOpt;
    case ID_LBL_TYPE: return theme::kPillType;
    case ID_LBL_WEEK: return theme::kPillWeek;
    case ID_LBL_DAY: return theme::kPillDay;
    case ID_LBL_TIME: return theme::kPillTime;
    case ID_LBL_ABOUT_NAME: return theme::kPillPaths;
    case ID_LBL_ABOUT_VER: return theme::kPillFmt;
    case ID_LBL_ABOUT_COPY: return theme::kPillDay;
    case ID_LBL_ABOUT_ENV: return theme::kPillTime;
    default: return theme::kPillNext;
    }
}
static const theme::Btn& BtnOf(int id) {
    switch (id) {
    case ID_BTN_BROWSE: return theme::kBtnBrowse;
    case ID_BTN_ADD: return theme::kBtnAdd;
    case ID_BTN_UPD: return theme::kBtnUpdate;
    case ID_BTN_REM: return theme::kBtnRemove;
    case ID_BTN_SAVE: return theme::kBtnSave;
    default: return theme::kBtnRun;
    }
}
static bool Visible(const Widget& w) { return w.page == -1 || (w.page == -2 && g_page < 2) || w.page == g_page; }

static void DrawBars(Gdiplus::Graphics& g, const ScrollGeo& sg) {
    auto bar = [&](const RECT& track, RECT th) {
        FillRound(g, Rf(track), 0, Gc(theme::kWhite, 14));
        InflateRect(&th, -std::max(1, Px(2)), -std::max(1, Px(2)));
        FillRound(g, Rf(th), Px(3) * 1.0f, Gc(theme::kText, 130));
    };
    if (sg.v) bar(sg.vbar, sg.vth);
    if (sg.h) bar(sg.hbar, sg.hth);
}

static void DrawWidget(Gdiplus::Graphics& g, const Widget& w, std::vector<TextCmd>& out) {
    RECT r = PxRect(w.r);
    Gdiplus::RectF rf = Rf(r);
    const bool hov = g_hover == w.id && w.enabled, prs = g_press == w.id && hov;
    const float one = std::max(1.0f, (float)Px(1));
    auto text = [&](RECT tr, const ws& t, HFONT f, COLORREF c, UINT align) {
        out.push_back({ tr, tr, t, f, c, align | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, false });
    };
    const COLORREF fg = w.enabled ? theme::kText : theme::kDim;
    switch (w.type) {
    case WT::Label: {
        const theme::Pill& p = PillOf(w.id);
        FillRound(g, rf, Px(8) * 1.0f, Gc(p.tint, 38));
        text(r, w.text, g_fUi.get(), p.fg, DT_CENTER);
        break;
    }
    case WT::Text:
        text(r, w.text, w.id == ID_LBL_STAT ? g_fMono.get() : g_fUi.get(), w.id == ID_LBL_STAT ? theme::kAccent : theme::kText, DT_LEFT);
        break;
    case WT::Tab: {
        const int tab = w.id == ID_TAB ? 0 : w.id == ID_TAB2 ? 1 : 2;
        COLORREF base = theme::kTabColor[tab];
        bool sel = tab == g_page;
        FillRound(g, rf, Px(8) * 1.0f, sel ? Gc(base) : Gc(base, hov ? 90 : 48));
        if (!sel) StrokeRound(g, rf, Px(8) * 1.0f, Gc(base, 160), one);
        text(r, w.text, sel ? g_fUiB.get() : g_fUi.get(), sel ? theme::kWhite : theme::kText, DT_CENTER);
        break;
    }
    case WT::TitleBtn: {
        if (hov) FillRound(g, rf, Px(8) * 1.0f, w.id == ID_BTN_CLOSE ? Gc(RGB(239, 68, 68), 210) : Gc(theme::kWhite, prs ? 60 : 36));
        Gdiplus::Pen pen(Gc(hov && w.id == ID_BTN_CLOSE ? theme::kWhite : theme::kText), 1.6f * g_s);
        pen.SetStartCap(Gdiplus::LineCapRound); pen.SetEndCap(Gdiplus::LineCapRound);
        float cx = rf.X + rf.Width / 2, cy = rf.Y + rf.Height / 2, d = 5.5f * g_s;
        if (w.id == ID_BTN_MIN) g.DrawLine(&pen, cx - d, cy + 3 * g_s, cx + d, cy + 3 * g_s);
        else { g.DrawLine(&pen, cx - d, cy - d, cx + d, cy + d); g.DrawLine(&pen, cx + d, cy - d, cx - d, cy + d); }
        break;
    }
    case WT::Button: {
        const theme::Btn& b = BtnOf(w.id);
        COLORREF bg = b.bg, tc = b.fg;
        if (!w.enabled) { bg = Mix(theme::kNavy, RGB(120, 130, 145), 40); tc = theme::kDim; tc = Mix(tc, theme::kWhite, 25); }
        else if (prs) bg = Mix(bg, RGB(0, 0, 0), 22);
        else if (hov) bg = Mix(bg, theme::kWhite, 16);
        FillRound(g, rf, Px(8) * 1.0f, Gc(bg));
        text(r, w.text, w.id == ID_BTN_RUN ? g_fUiB.get() : g_fUi.get(), tc, DT_CENTER);
        break;
    }
    case WT::Check:
    case WT::Radio: {
        float bs = 16 * g_s;
        Gdiplus::RectF box((float)(r.left + Px(3)), rf.Y + (rf.Height - bs) / 2, bs, bs);
        Gdiplus::Color edge = Gc(hov ? theme::kAccent : theme::kText, hov ? 255 : 150);
        if (w.type == WT::Check) {
            FillRound(g, box, 4 * g_s, w.checked ? Gc(theme::kAccent) : Gc(theme::kField));
            StrokeRound(g, box, 4 * g_s, w.checked ? Gc(theme::kAccent) : edge, 1.2f * g_s);
            if (w.checked) {
                Gdiplus::Pen tick(Gc(theme::kNavy), 2.2f * g_s);
                tick.SetLineJoin(Gdiplus::LineJoinRound);
                tick.SetStartCap(Gdiplus::LineCapRound); tick.SetEndCap(Gdiplus::LineCapRound);
                Gdiplus::PointF pts[3] = { { box.X + 3.5f * g_s, box.Y + 8.5f * g_s }, { box.X + 6.5f * g_s, box.Y + 11.5f * g_s },
                                           { box.X + 12.5f * g_s, box.Y + 4.5f * g_s } };
                g.DrawLines(&tick, pts, 3);
            }
        } else {
            Gdiplus::SolidBrush field(Gc(theme::kField)), dot(Gc(theme::kAccent));
            g.FillEllipse(&field, box);
            Gdiplus::Pen ring(w.checked ? Gc(theme::kAccent) : edge, 1.4f * g_s);
            g.DrawEllipse(&ring, box.X + 0.7f * g_s, box.Y + 0.7f * g_s, bs - 1.4f * g_s, bs - 1.4f * g_s);
            if (w.checked) g.FillEllipse(&dot, box.X + 4 * g_s, box.Y + 4 * g_s, bs - 8 * g_s, bs - 8 * g_s);
        }
        RECT tr = r; tr.left += Px(26);
        text(tr, w.text, g_fUi.get(), hov ? theme::kAccent : fg, DT_LEFT);
        break;
    }
    case WT::Edit:
    case WT::Combo: {
        bool editing = g_editId == w.id;
        FillRound(g, rf, Px(6) * 1.0f, w.enabled ? Gc(theme::kField) : Gc(theme::kField, 110));
        StrokeRound(g, rf, Px(6) * 1.0f, editing ? Gc(theme::kAccent) : Gc(theme::kWhite, hov ? 110 : 56), one);
        RECT tr = r; tr.left += Px(6); tr.right -= Px(6);
        if (w.type == WT::Combo) {
            tr.left += Px(2); tr.right -= Px(16);
            Gdiplus::Pen pen(Gc(fg), 1.6f * g_s);
            float cx = (float)(r.right - Px(13)), cy = rf.Y + rf.Height / 2, d = 4 * g_s;
            g.DrawLine(&pen, cx - d, cy - d / 2, cx, cy + d / 2);
            g.DrawLine(&pen, cx, cy + d / 2, cx + d, cy - d / 2);
            ws t = w.sel >= 0 && w.sel < (int)w.items.size() ? w.items[w.sel] : ws();
            text(tr, t, g_fUi.get(), fg, DT_LEFT);
        } else if (!editing) {
            if (w.id == ID_ED_PATH && w.text.empty()) text(tr, L"輸入資料夾路徑，再按「新增」或「更新選取」", g_fUi.get(), theme::kDim, DT_LEFT);
            else text(tr, w.text, g_fMono.get(), fg, w.id == ID_ED_PATH ? DT_LEFT : DT_CENTER);
        }
        break;
    }
    case WT::List:
    case WT::Log: {
        FillRound(g, rf, Px(6) * 1.0f, Gc(theme::kField));
        StrokeRound(g, rf, Px(6) * 1.0f, Gc(theme::kWhite, 56), one);
        ScrollGeo sg = Geo(w.id);
        DrawBars(g, sg);
        const ScrollBox& b = Box(w.id);
        const int lh = LineH(w.id), n = (int)(w.type == WT::List ? g_list.size() : g_log.size());
        LogPos a = g_anchor, c = g_caret;
        if (LogBefore(c, a)) std::swap(a, c);
        for (int i = b.sy / lh; i < n; ++i) {
            int y = sg.view.top + i * lh - b.sy;
            if (y >= sg.view.bottom) break;
            const ws& s = w.type == WT::List ? g_list[i] : g_log[i];
            int x = sg.view.left + Px(4) - b.sx;
            RECT tr{ x, y, x + std::max(b.cw, (int)(sg.view.right - sg.view.left)), y + lh };
            COLORREF col = theme::kText;
            if (w.type == WT::List && i == g_listSel) {
                RECT hl{ sg.view.left, y, sg.view.right, y + lh };
                out.push_back({ hl, sg.view, ws(), nullptr, theme::kSelect, 0, true });
                col = theme::kWhite;
            }
            if (w.type == WT::Log && i >= a.line && i <= c.line && LogBefore(a, c)) {
                int from = i == a.line ? a.col : 0, to = i == c.line ? c.col : (int)s.size();
                int x0 = x + TextWidth(s.substr(0, from), g_fMono.get());
                int x1 = x + TextWidth(s.substr(0, to), g_fMono.get()) + (i < c.line ? Px(6) : 0);
                if (x1 > x0) out.push_back({ { x0, y, x1, y + lh }, sg.view, ws(), nullptr, theme::kSelect, 0, true });
            }
            out.push_back({ tr, sg.view, s, g_fMono.get(), col, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, false });
        }
        break;
    }
    }
    if (g_focusCue && g_focus == w.id && w.enabled) {
        Gdiplus::RectF fr = rf;
        fr.Inflate(2 * g_s, 2 * g_s);
        StrokeRound(g, fr, Px(9) * 1.0f, Gc(theme::kAccent), 1.6f * g_s);
    }
}

// GDI 文字畫在不透明表面上；GDI 會把 Alpha 清為 0，畫完在該範圍補回 255
static void DrawTextCmds(const std::vector<TextCmd>& cmds) {
    HDC dc = g_surf.dc;
    SetBkMode(dc, TRANSPARENT);
    for (auto& c : cmds) {
        RECT clip, bound{ 0, 0, g_surf.w, g_surf.h };
        if (!IntersectRect(&clip, &c.clip, &bound)) continue;
        RECT area;
        if (!IntersectRect(&area, &clip, &c.r)) continue;
        int saved = SaveDC(dc);
        IntersectClipRect(dc, area.left, area.top, area.right, area.bottom);
        if (c.fill) {
            BrushPtr b(CreateSolidBrush(c.c));
            FillRect(dc, &c.r, b.get());
        } else {
            SelectObject(dc, c.f);
            SetTextColor(dc, c.c);
            RECT tr = c.r;
            DrawTextW(dc, c.t.c_str(), (int)c.t.size(), &tr, c.flags);
        }
        RestoreDC(dc, saved);
        GdiFlush();
        for (int y = area.top; y < area.bottom; ++y) {
            DWORD* row = g_surf.bits + (size_t)y * g_surf.w;
            for (int x = area.left; x < area.right; ++x) row[x] |= 0xFF000000;
        }
    }
}

static void RenderFrame() {
    if (g_baseDirty) RenderBase();
    GdiFlush();
    memcpy(g_surf.bits, g_base.data(), g_base.size() * sizeof(DWORD));
    std::vector<TextCmd> cmds;
    {
        Gdiplus::Bitmap bm(g_surf.w, g_surf.h, g_surf.w * 4, PixelFormat32bppPARGB, (BYTE*)g_surf.bits);
        Gdiplus::Graphics g(&bm);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        for (auto& w : g_w) if (Visible(w)) DrawWidget(g, w, cmds);
        g.Flush(Gdiplus::FlushIntentionSync);
    }
    RECT title = PxRect(RECT{ 56, 0, 640, theme::kTitleH });
    cmds.push_back({ title, title, ws(L"檔案自動歸檔  v") + kVersion, g_fUiB.get(), theme::kAccent,
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, false });
    DrawTextCmds(cmds);
    if (g_titleIcon) {
        RECT ir = PxRect(RECT{ 16, 8, 48, 40 });
        DrawIconEx(g_surf.dc, ir.left, ir.top, g_titleIcon.get(), ir.right - ir.left, ir.bottom - ir.top, 0, nullptr, DI_NORMAL);
        GdiFlush();
        for (int y = ir.top; y < ir.bottom; ++y)
            for (int x = ir.left; x < ir.right; ++x) g_surf.bits[(size_t)y * g_surf.w + x] |= 0xFF000000;
    }
}

static void Render() {
    if (!g_hwnd || !g_surf.bits || IsIconic(g_hwnd)) return;
    RenderFrame();
    POINT src{ 0, 0 };
    SIZE sz{ g_surf.w, g_surf.h };
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(g_hwnd, nullptr, nullptr, &sz, g_surf.dc, &src, 0, &bf, ULW_ALPHA);
}

// ---- 版面（依 DPI 與工作區高度） ----
static SIZE Layout(UINT dpi, HMONITOR mon) {
    g_s = dpi / 96.0f;
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(mon, &mi);
    int avail = (int)((mi.rcWork.bottom - mi.rcWork.top) / g_s) - 2 * theme::kGlow;
    g_cardH = std::clamp(avail, theme::kCardMinH, theme::kCardMaxH);   // 只有紀錄區跟著縮
    if (Widget* lg = Wg(ID_ED_LOG)) lg->r.bottom = g_cardH - 14;
    SIZE sz{ Px(theme::kCardW + 2 * theme::kGlow), Px(g_cardH + 2 * theme::kGlow) };
    g_surf.Resize(sz.cx, sz.cy);
    g_fUi = MakeFont(theme::kUiFont, FW_NORMAL);
    g_fUiB = MakeFont(theme::kUiFont, FW_BOLD);
    g_fMono = MakeMono();
    g_titleIcon.reset((HICON)LoadImageW(g_hInst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, Px(32), Px(32), LR_DEFAULTCOLOR));
    for (size_t i = 0; i < g_log.size(); ++i) g_logW[i] = TextWidth(g_log[i], g_fMono.get());
    g_sbLog.sy = INT_MAX / 2;
    g_baseDirty = true;
    return sz;
}

// ---- 輸入框（只在編輯時建立的浮動視窗，內含原生 EDIT） ----
static void EndEdit() {
    if (!g_host) return;
    HWND host = g_host;
    g_host = g_edit = nullptr;
    g_editId = 0;
    ++g_editGen;
    bool active = GetActiveWindow() == host;
    DestroyWindow(host);
    if (active) SetFocus(g_hwnd);
    Invalidate();
}
static LRESULT CALLBACK EditSubProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR sid, DWORD_PTR) {
    switch (m) {
    case WM_KEYDOWN:
        if (w == VK_TAB || w == VK_RETURN || w == VK_ESCAPE) {
            PostMessageW(g_hwnd, WM_EDITKEY, w, (GetKeyState(VK_SHIFT) & 0x8000) ? 1 : 0);
            return 0;
        }
        if (w == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) { SendMessageW(h, EM_SETSEL, 0, -1); return 0; }
        break;
    case WM_CHAR:
        if (w == VK_TAB || w == VK_RETURN || w == VK_ESCAPE || w == 1) return 0;   // 避免嗶聲
        break;
    case WM_NCDESTROY:
        RemoveWindowSubclass(h, EditSubProc, sid);
        break;
    }
    return DefSubclassProc(h, m, w, l);
}
static LRESULT CALLBACK EditHostProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_COMMAND:
        if (HIWORD(w) == EN_CHANGE && h == g_host && (HWND)l == g_edit) {
            if (Widget* wg = Wg(g_editId)) {
                int n = GetWindowTextLengthW(g_edit);
                ws s(n + 1, 0);
                GetWindowTextW(g_edit, &s[0], n + 1);
                s.resize(n);
                wg->text = s;
                if (g_editId == ID_ED_TIME) UpdateSchedUi();
                Invalidate();
            }
        }
        return 0;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)w, theme::kText);
        SetBkColor((HDC)w, theme::kField);
        return (LRESULT)g_fieldBrush.get();
    case WM_CLOSE:   // 編輯中按 Alt+F4：等同關閉主視窗（不可只銷毀輸入框）
        PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE && h == g_host) PostMessageW(g_hwnd, WM_ENDEDIT, g_editGen, 0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
// clickX：滑鼠點擊的視窗 X 座標；-1 表示以鍵盤進入（全選）
static void BeginEdit(int id, int clickX) {
    if (g_host && g_editId == id) { SetFocus(g_edit); return; }
    EndEdit();
    Widget* w = Wg(id);
    if (!w || !w->enabled || !Visible(*w) || !IsWindowVisible(g_hwnd) || IsIconic(g_hwnd)) return;
    RECT r = PxRect(w->r);
    int th = FontHeight(g_fMono.get());
    RECT tr{ r.left + Px(6), r.top + (r.bottom - r.top - th) / 2, r.right - Px(6), 0 };
    tr.bottom = tr.top + th;
    RECT wr; GetWindowRect(g_hwnd, &wr);
    HWND host = CreateWindowExW(WS_EX_TOOLWINDOW, kEditHostClass, L"", WS_POPUP, wr.left + tr.left, wr.top + tr.top,
                                tr.right - tr.left, th, g_hwnd, nullptr, g_hInst, nullptr);
    if (!host) return;
    DWORD style = WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL;
    if (id == ID_ED_DAYS) style |= ES_CENTER | ES_NUMBER;
    if (id == ID_ED_TIME) style |= ES_CENTER;
    HWND e = CreateWindowExW(0, L"EDIT", w->text.c_str(), style, 0, 0, tr.right - tr.left, th, host, nullptr, g_hInst, nullptr);
    SendMessageW(e, WM_SETFONT, (WPARAM)g_fMono.get(), FALSE);
    SendMessageW(e, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
    if (id == ID_ED_TIME) SendMessageW(e, EM_SETLIMITTEXT, 5, 0);
    if (id == ID_ED_PATH) SendMessageW(e, EM_SETCUEBANNER, TRUE, (LPARAM)L"輸入資料夾路徑，再按「新增」或「更新選取」");
    SetWindowSubclass(e, EditSubProc, 1, 0);
    g_host = host; g_edit = e; g_editId = id;
    ShowWindow(host, SW_SHOW);
    SetFocus(e);
    if (clickX < 0) SendMessageW(e, EM_SETSEL, 0, -1);
    else {
        int x = std::max(0, std::min<int>(clickX - tr.left, tr.right - tr.left - 1));
        int pos = LOWORD(SendMessageW(e, EM_CHARFROMPOS, 0, MAKELPARAM(x, th / 2)));
        SendMessageW(e, EM_SETSEL, pos, pos);
    }
    Invalidate();
}

// ---- 下拉選單與右鍵選單 ----
static void ShowCombo(int id) {
    EndEdit();
    Widget* w = Wg(id);
    if (!w || !w->enabled) return;
    MenuPtr mn(CreatePopupMenu());
    for (int i = 0; i < (int)w->items.size(); ++i) AppendMenuW(mn.get(), MF_OWNERDRAW, i + 1, (LPCWSTR)(INT_PTR)i);
    MENUINFO mi{ sizeof(mi) };
    mi.fMask = MIM_BACKGROUND;
    mi.hbrBack = g_menuBrush.get();
    SetMenuInfo(mn.get(), &mi);
    RECT r = PxRect(w->r);
    POINT p{ r.left, r.bottom };
    ClientToScreen(g_hwnd, &p);
    g_menuCombo = id;
    int cmd = (int)TrackPopupMenu(mn.get(), TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, 0, g_hwnd, nullptr);
    g_menuCombo = 0;
    if (cmd > 0) w->sel = cmd - 1;
    Invalidate();
}
static void LogMenu(POINT screen) {
    EndEdit();
    MenuPtr mn(CreatePopupMenu());
    AppendMenuW(mn.get(), MF_STRING | (LogSelection().empty() ? MF_GRAYED : 0), ID_MENU_COPY, L"複製\tCtrl+C");
    AppendMenuW(mn.get(), MF_STRING | (g_log.empty() ? MF_GRAYED : 0), ID_MENU_SELALL, L"全選\tCtrl+A");
    int cmd = (int)TrackPopupMenu(mn.get(), TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, g_hwnd, nullptr);
    if (cmd == ID_MENU_COPY) CopyLog();
    else if (cmd == ID_MENU_SELALL) SelectAllLog();
}

static void ShowTab(int i) {
    EndEdit();
    g_page = i;
    Widget* f = Wg(g_focus);
    if (f && !Visible(*f)) g_focus = i == 0 ? ID_TAB : i == 1 ? ID_TAB2 : ID_TAB3;
    Invalidate();
}

// ---- 設定 <-> 控制項 ----
static Config Collect() {
    Config c;
    c.paths = g_list;
    c.format = Checked(ID_RB_FLAT) ? L"flat" : L"nested";
    c.conflict = Checked(ID_RB_OVER) ? L"overwrite" : L"skip";
    c.dryRun = Checked(ID_CHK_DRY);
    c.scanYears = Checked(ID_CHK_SCAN);
    c.photoExif = Checked(ID_CHK_PHOTO);
    c.rocYear = Checked(ID_CHK_ROC);
    c.deleteOld = Checked(ID_CHK_DEL);
    c.deleteDays = _wtoi(GetText(ID_ED_DAYS).c_str());
    c.schedOn = Checked(ID_CHK_SCHED);
    c.schedType = Checked(ID_RB_WEEKLY) ? L"weekly" : (Checked(ID_RB_MONTHLY) ? L"monthly" : L"daily");
    int wi = Wg(ID_CB_WEEK)->sel;
    c.weekday = ((wi < 0 ? 0 : wi) + 1) % 7;               // 索引 0=週一 ... 6=週日
    int di = Wg(ID_CB_DAY)->sel;
    c.monthDay = (di < 0 ? 0 : di) + 1;
    c.time = GetText(ID_ED_TIME);
    c.autostart = Checked(ID_CHK_AUTO);
    return c;
}
static void Apply(const Config& c) {
    for (auto& p : c.paths) g_list.push_back(p);
    SetChecked(ID_RB_NESTED, c.format != L"flat"); SetChecked(ID_RB_FLAT, c.format == L"flat");
    SetChecked(ID_RB_SKIP, c.conflict != L"overwrite"); SetChecked(ID_RB_OVER, c.conflict == L"overwrite");
    SetChecked(ID_CHK_DRY, c.dryRun); SetChecked(ID_CHK_SCAN, c.scanYears); SetChecked(ID_CHK_PHOTO, c.photoExif); SetChecked(ID_CHK_ROC, c.rocYear); SetChecked(ID_CHK_DEL, c.deleteOld);
    SetText(ID_ED_DAYS, std::to_wstring(c.deleteDays));
    SetChecked(ID_CHK_SCHED, c.schedOn);
    SetChecked(ID_RB_DAILY, c.schedType == L"daily"); SetChecked(ID_RB_WEEKLY, c.schedType == L"weekly");
    SetChecked(ID_RB_MONTHLY, c.schedType == L"monthly");
    Wg(ID_CB_WEEK)->sel = (c.weekday + 6) % 7;
    Wg(ID_CB_DAY)->sel = c.monthDay - 1;
    SetText(ID_ED_TIME, c.time);
    SetChecked(ID_CHK_AUTO, c.autostart);
}

static bool Validate(const Config& c, ws& err) {
    if (c.paths.empty()) { err = L"請先新增至少一個目標資料夾"; return false; }
    for (auto& p : c.paths) {
        std::error_code ec;
        if (!fs::is_directory(fs::path(p), ec)) { err = L"資料夾不存在:\r\n" + p; return false; }
    }
    if (c.deleteOld && c.deleteDays < 1) { err = L"刪除天數需為 1 以上的整數"; return false; }
    int hh, mm;
    if (c.schedOn && !ParseHHMM(c.time, hh, mm)) { err = L"時間格式需為 HH:MM（24 小時制）"; return false; }
    return true;
}

static void Pump() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        // WM_QUIT 不可在此吃掉：重新送回佇列，讓歸檔做完後由主訊息迴圈結束程式
        if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); break; }
        TranslateMessage(&m); DispatchMessageW(&m);
    }
}

static void UpdateSchedUi() {
    Config c = Collect();
    EnableW(ID_CB_WEEK, c.schedType == L"weekly");
    EnableW(ID_CB_DAY, c.schedType == L"monthly");
    ws t;
    if (!c.schedOn) t = L"排程未啟用";
    else {
        time_t n = NextRun(c);
        if (!n) t = L"時間格式錯誤，無法計算下次執行";
        else { tm tt; localtime_s(&tt, &n); wchar_t b[64]; wcsftime(b, 64, L"%Y-%m-%d %H:%M", &tt); t = ws(L"下次執行: ") + b; }
    }
    SetText(ID_LBL_NEXT, t);
}

static void SetRunning(bool r) {
    g_running = r;
    EnableW(ID_BTN_RUN, !r);
    EnableW(ID_BTN_SAVE, !r);
    EnableW(ID_BTN_BROWSE, !r);
    EnableW(ID_BTN_ADD, !r);
    EnableW(ID_BTN_UPD, !r);
    EnableW(ID_BTN_REM, !r);
    Render();   // 停用狀態立即顯示（歸檔期間不一定很快就處理到訊息）
}

static void RunArchive(bool interactive) {
    if (g_running) return;
    EndEdit();
    Config c = Collect();
    ws err;
    if (!Validate(c, err)) {
        if (interactive) MessageBoxW(g_hwnd, err.c_str(), L"錯誤", MB_OK | MB_ICONERROR);
        else LogLine(L"排程略過: " + err, nullptr);
        return;
    }
    int days = c.deleteOld ? c.deleteDays : 0;
    if (interactive && days > 0 && !c.dryRun &&
        MessageBoxW(g_hwnd, (L"將永久刪除修改時間超過 " + std::to_wstring(days) +
            L" 日的 .log/.txt 檔案（不經資源回收筒，無法復原）。\r\n建議先勾選「模擬試跑」確認。\r\n\r\n確定執行？").c_str(),
            L"確認刪除", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
    SetRunning(true);
    if (interactive) ClearLog();
    Stats tot; int cnt = 0;
    Emit emit = [&](const ws& l) { AppendLog(l); if (interactive && (++cnt % 25 == 0)) Pump(); };
    for (auto& p : c.paths) {
        Stats s = Archive(p, c.format, c.conflict, c.dryRun, days, c.scanYears, c.photoExif, c.rocYear, emit);
        tot.moved += s.moved; tot.skipped += s.skipped; tot.deleted += s.deleted; tot.error += s.error;
    }
    ws st = L"已搬移: " + std::to_wstring(tot.moved) + L"   略過: " + std::to_wstring(tot.skipped) +
            L"   已刪除: " + std::to_wstring(tot.deleted) + L"   錯誤: " + std::to_wstring(tot.error);
    SetText(ID_LBL_STAT, st);
    SetRunning(false);
}

static bool SaveAll(bool showMsg) {
    Config c = Collect();
    bool ok = SaveConfig(c);
    ApplyAutostart(c.autostart);
    ws terr = ApplyTask(c);
    if (!terr.empty()) {
        LogLine(L"工作排程器設定失敗: " + terr, nullptr);
        if (showMsg) MessageBoxW(g_hwnd, (L"無法設定 Windows 工作排程器：\r\n" + terr).c_str(), L"排程", MB_OK | MB_ICONERROR);
    }
    UpdateSchedUi();
    if (showMsg && terr.empty()) {
        if (ok) MessageBoxW(g_hwnd, (L"設定已儲存至:\r\n" + g_cfgPath.wstring()).c_str(), L"儲存設定", MB_OK | MB_ICONINFORMATION);
        else MessageBoxW(g_hwnd, (L"無法寫入設定檔:\r\n" + g_cfgPath.wstring() + L"\r\n請確認資料夾寫入權限。").c_str(), L"儲存設定", MB_OK | MB_ICONERROR);
    }
    return ok;
}

// ---- 系統匣 ----
static void TrayAdd() {
    NOTIFYICONDATAW n{}; n.cbSize = sizeof(n); n.hWnd = g_hwnd; n.uID = 1;
    n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; n.uCallbackMessage = WM_TRAY; n.hIcon = g_icon;
    wcscpy_s(n.szTip, L"檔案自動歸檔 - 待命中");
    g_trayOn = Shell_NotifyIconW(NIM_ADD, &n) != FALSE;
}
static void TrayRemove() {
    if (!g_trayOn) return;
    NOTIFYICONDATAW n{}; n.cbSize = sizeof(n); n.hWnd = g_hwnd; n.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &n);
    g_trayOn = false;
}
static void HideToTray() { TrayAdd(); ShowWindow(g_hwnd, SW_HIDE); }
static void RestoreFromTray() {
    TrayRemove();
    ShowWindow(g_hwnd, SW_SHOW);
    ShowWindow(g_hwnd, SW_RESTORE);
    SetForegroundWindow(g_hwnd);
    Render();
}

static bool PickFolder(HWND h, ws& out) {
    BROWSEINFOW bi{}; bi.hwndOwner = h; bi.lpszTitle = L"選擇目標資料夾";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE p = SHBrowseForFolderW(&bi);
    if (!p) return false;
    wchar_t buf[MAX_PATH]; bool ok = SHGetPathFromIDListW(p, buf) != FALSE;
    CoTaskMemFree(p);
    if (ok) out = buf;
    return ok;
}

static ws ListItem(int i) {
    return i >= 0 && i < (int)g_list.size() ? g_list[i] : ws();
}
// 去除前後空白與引號、結尾的 \ 或 /（保留 "C:\" 這種磁碟根目錄）
static ws NormPath(ws x) {
    auto trimWs = [](ws& s) { while (!s.empty() && iswspace(s.front())) s.erase(s.begin()); while (!s.empty() && iswspace(s.back())) s.pop_back(); };
    trimWs(x);
    if (x.size() >= 2 && x.front() == L'"' && x.back() == L'"') { x = x.substr(1, x.size() - 2); trimWs(x); }
    while (x.size() > 3 && (x.back() == L'\\' || x.back() == L'/')) x.pop_back();
    return x;
}
// 讀取輸入欄並驗證（非空、為既有資料夾、不與清單重複；skip 為更新時略過的索引）。失敗時已彈出提示。
static bool CheckPathInput(HWND owner, int skip, ws& out) {
    ws p = NormPath(GetText(ID_ED_PATH));
    if (p.empty()) { MessageBoxW(owner, L"請輸入資料夾路徑，或按「瀏覽…」選取", L"路徑", MB_OK | MB_ICONINFORMATION); return false; }
    std::error_code ec;
    if (!fs::is_directory(fs::path(p), ec)) {
        MessageBoxW(owner, (L"資料夾不存在:\r\n" + p).c_str(), L"路徑", MB_OK | MB_ICONERROR);
        return false;
    }
    int n = (int)g_list.size();
    for (int i = 0; i < n; ++i) {
        if (i == skip) continue;
        if (ToLower(NormPath(ListItem(i))) == ToLower(p)) {
            MessageBoxW(owner, L"此資料夾已在清單中", L"路徑", MB_OK | MB_ICONINFORMATION);
            return false;
        }
    }
    out = p;
    return true;
}

// 元件清單；順序即 Tab 鍵順序
static void BuildUi() {
    g_w.clear();
    auto add = [](int id, WT type, int page, int x, int y, int w, int h, const wchar_t* text, int group = 0) {
        Widget v{ id, type, page, group, { x, y, x + w, y + h }, text };
        g_w.push_back(v);
    };
    add(ID_TAB, WT::Tab, -1, 20, 54, 150, 30, L"歸檔設定");
    add(ID_TAB2, WT::Tab, -1, 174, 54, 150, 30, L"排程與啟動");
    add(ID_TAB3, WT::Tab, -1, 328, 54, 150, 30, L"版權");

    // ---- 分頁一：歸檔設定 ----
    add(ID_LBL_PATHS, WT::Label, 0, 20, 102, 100, 26, L"目標資料夾");
    add(ID_LST_PATHS, WT::List, 0, 130, 100, 470, 78, L"");
    // 路徑輸入列：可直接輸入路徑，或按「瀏覽…」選取；選取清單項目時會帶入此欄以便修改
    add(ID_ED_PATH, WT::Edit, 0, 130, 184, 350, 26, L"");
    add(ID_BTN_BROWSE, WT::Button, 0, 486, 182, 114, 30, L"瀏覽…");
    add(ID_BTN_ADD, WT::Button, 0, 610, 100, 110, 30, L"新增");
    add(ID_BTN_UPD, WT::Button, 0, 610, 136, 110, 30, L"更新選取");
    add(ID_BTN_REM, WT::Button, 0, 610, 172, 110, 30, L"移除選取");

    add(ID_LBL_FMT, WT::Label, 0, 20, 224, 100, 26, L"資料夾結構");
    add(ID_RB_NESTED, WT::Radio, 0, 130, 224, 250, 26, L"兩層 YYYY\\MM（預設）", 1);
    add(ID_RB_FLAT, WT::Radio, 0, 390, 224, 200, 26, L"單層 YYYY-MM", 1);

    add(ID_LBL_CONF, WT::Label, 0, 20, 258, 100, 26, L"同名檔案");
    add(ID_RB_SKIP, WT::Radio, 0, 130, 258, 250, 26, L"略過不處理（預設）", 2);
    add(ID_RB_OVER, WT::Radio, 0, 390, 258, 200, 26, L"覆蓋同名檔案", 2);

    // 其他選項：單欄、同一左緣 (x=130)、等距 30px，每列一項
    add(ID_LBL_OPT, WT::Label, 0, 20, 296, 100, 26, L"其他選項");
    add(ID_CHK_SCAN, WT::Check, 0, 130, 296, 590, 26, L"掃描已存在的年份資料夾 (YYYY)");
    add(ID_CHK_ROC, WT::Check, 0, 130, 326, 590, 26, L"年資料夾加註民國年，例如 2024(113)");
    add(ID_CHK_PHOTO, WT::Check, 0, 130, 356, 590, 26, L"照片依 EXIF 拍攝日期歸檔並改名");
    add(ID_CHK_DRY, WT::Check, 0, 130, 386, 590, 26, L"模擬試跑 (Dry Run)");
    add(ID_CHK_DEL, WT::Check, 0, 130, 416, 160, 26, L"刪除修改時間超過");
    add(ID_ED_DAYS, WT::Edit, 0, 294, 416, 50, 26, L"30");
    add(ID_LBL_DELTXT, WT::Text, 0, 352, 416, 368, 26, L"日的 .log/.txt（永久刪除）");

    // ---- 分頁二：排程與啟動 ----
    add(ID_CHK_SCHED, WT::Check, 1, 20, 102, 600, 26, L"啟用排程（寫入 Windows 工作排程器；關閉本程式後仍會在時間到時執行）");
    add(ID_LBL_TYPE, WT::Label, 1, 20, 140, 100, 26, L"排程類型");
    add(ID_RB_DAILY, WT::Radio, 1, 130, 140, 80, 26, L"每日", 3);
    add(ID_RB_WEEKLY, WT::Radio, 1, 220, 140, 80, 26, L"每週", 3);
    add(ID_RB_MONTHLY, WT::Radio, 1, 310, 140, 80, 26, L"每月", 3);
    add(ID_LBL_WEEK, WT::Label, 1, 20, 176, 100, 26, L"每週星期");
    add(ID_CB_WEEK, WT::Combo, 1, 130, 174, 110, 26, L"");
    for (auto s : { L"週一", L"週二", L"週三", L"週四", L"週五", L"週六", L"週日" }) g_w.back().items.push_back(s);
    add(ID_LBL_DAY, WT::Label, 1, 20, 212, 100, 26, L"每月日期");
    add(ID_CB_DAY, WT::Combo, 1, 130, 210, 110, 26, L"");
    for (int i = 1; i <= 28; ++i) g_w.back().items.push_back(std::to_wstring(i) + L" 日");
    add(ID_LBL_TIME, WT::Label, 1, 20, 248, 100, 26, L"執行時間");
    add(ID_ED_TIME, WT::Edit, 1, 130, 246, 70, 26, L"02:00");
    add(ID_LBL_HINT, WT::Text, 1, 210, 246, 300, 26, L"HH:MM（24 小時制）");
    add(ID_CHK_AUTO, WT::Check, 1, 130, 284, 560, 26, L"隨 Windows 開機自動啟動（啟動後隱藏至系統匣）");
    add(ID_LBL_NEXT, WT::Label, 1, 130, 322, 420, 26, L"");

    // ---- 分頁三：版權 ----
    add(ID_LBL_ABOUT_NAME, WT::Label, 2, 20, 110, 100, 26, L"程式名稱");
    add(ID_TXT_ABOUT_NAME, WT::Text, 2, 130, 110, 590, 26, L"檔案自動歸檔 (AutoArchive)");
    add(ID_LBL_ABOUT_VER, WT::Label, 2, 20, 150, 100, 26, L"版本");
    add(ID_TXT_ABOUT_VER, WT::Text, 2, 130, 150, 590, 26, kVersion);
    add(ID_LBL_ABOUT_COPY, WT::Label, 2, 20, 190, 100, 26, L"版權");
    add(ID_TXT_ABOUT_COPY, WT::Text, 2, 130, 190, 590, 26, L"Copyright © 2026. All rights reserved.");
    add(ID_LBL_ABOUT_ENV, WT::Label, 2, 20, 230, 100, 26, L"執行環境");
    add(ID_TXT_ABOUT_ENV, WT::Text, 2, 130, 230, 590, 26, L"Windows 64 位元 (x64)");

    // ---- 前兩個分頁共用：按鈕、統計、紀錄；標題列按鈕所有分頁都有 ----
    add(ID_LBL_STAT, WT::Text, -2, 20, 458, 460, 26, L"已搬移: 0   略過: 0   已刪除: 0   錯誤: 0");
    add(ID_BTN_SAVE, WT::Button, -2, 490, 454, 110, 34, L"儲存設定");
    add(ID_BTN_RUN, WT::Button, -2, 610, 454, 110, 34, L"開始歸檔");
    add(ID_ED_LOG, WT::Log, -2, 20, 498, 700, theme::kCardMaxH - 512, L"");
    add(ID_BTN_MIN, WT::TitleBtn, -1, 656, 8, 32, 32, L"");
    add(ID_BTN_CLOSE, WT::TitleBtn, -1, 696, 8, 32, 32, L"");
}

// 使用者操作元件（滑鼠點擊或鍵盤啟動）
static void OnWidget(int id) {
    EndEdit();
    Widget* w = Wg(id);
    if (!w || !w->enabled) return;
    if (w->type == WT::Check) w->checked = !w->checked;
    else if (w->type == WT::Radio) {
        for (auto& o : g_w) if (o.type == WT::Radio && o.group == w->group) o.checked = false;
        w->checked = true;
    }
    Invalidate();
    HWND h = g_hwnd;
    switch (id) {
    case ID_TAB: ShowTab(0); break;
    case ID_TAB2: ShowTab(1); break;
    case ID_TAB3: ShowTab(2); break;
    case ID_BTN_MIN: ShowWindow(h, SW_MINIMIZE); break;
    case ID_BTN_CLOSE: PostMessageW(h, WM_CLOSE, 0, 0); break;
    case ID_BTN_BROWSE: {
        ws p;
        if (PickFolder(h, p)) SetText(ID_ED_PATH, p);
    } break;
    case ID_BTN_ADD: {
        ws p;
        if (!CheckPathInput(h, -1, p)) break;
        g_list.push_back(p);
        g_listSel = (int)g_list.size() - 1;
        EnsureListVisible();
        SaveAll(false);
    } break;
    case ID_BTN_UPD: {
        int i = g_listSel;
        if (i < 0) { MessageBoxW(h, L"請先在清單中選取要修改的項目", L"更新選取", MB_OK | MB_ICONINFORMATION); break; }
        ws p;
        if (!CheckPathInput(h, i, p)) break;
        g_list[i] = p;
        g_listSel = i;
        SaveAll(false);
    } break;
    case ID_BTN_REM: {
        int i = g_listSel;
        if (i >= 0) {
            g_list.erase(g_list.begin() + i);
            g_listSel = -1;
            SetText(ID_ED_PATH, L"");
            SaveAll(false);
        }
    } break;
    case ID_BTN_SAVE: SaveAll(true); break;
    case ID_BTN_RUN: SaveAll(false); RunArchive(true); break;
    case ID_CHK_DEL: if (Checked(ID_CHK_DEL)) {
        if (MessageBoxW(h, L"啟用後，執行時會永久刪除修改時間超過指定日數的 .log/.txt 檔案\r\n（不經資源回收筒，無法復原）。\r\n\r\n確定要啟用過期刪除？",
                        L"確認啟用過期刪除", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
            SetChecked(ID_CHK_DEL, false);
    } break;
    case ID_CHK_SCHED: case ID_RB_DAILY: case ID_RB_WEEKLY: case ID_RB_MONTHLY:
        UpdateSchedUi(); break;
    }
}

// ---- 滑鼠與鍵盤 ----
static bool Interactive(const Widget& w) { return w.type != WT::Label && w.type != WT::Text; }
static int Hit(POINT p) {
    for (auto& w : g_w) {
        if (!Visible(w) || !w.enabled || !Interactive(w)) continue;
        RECT r = PxRect(w.r);
        if (PtInRect(&r, p)) return w.id;
    }
    return 0;
}
static void FocusWidget(int id) {
    EndEdit();
    g_focus = id;
    Widget* w = Wg(id);
    if (w && w->type == WT::Edit) BeginEdit(id, -1);
    Invalidate();
}
// Tab 停駐點：目前頁面上可用的元件；每組單選鈕只停一次（停在已選者）
static void MoveFocus(int dir) {
    std::vector<int> order;
    for (auto& w : g_w) {
        if (!Visible(w) || !w.enabled || !Interactive(w)) continue;
        if (w.type == WT::Radio && !w.checked) {
            bool stop = true;
            for (auto& o : g_w) if (o.type == WT::Radio && o.group == w.group && (o.checked || (&o < &w))) stop = false;
            if (!stop) continue;
        }
        order.push_back(w.id);
    }
    if (order.empty()) return;
    int n = (int)order.size(), pos = -1;
    for (int i = 0; i < n; ++i) if (order[i] == g_focus) pos = i;
    pos = pos < 0 ? (dir > 0 ? 0 : n - 1) : (pos + dir + n) % n;
    g_focusCue = true;
    FocusWidget(order[pos]);
}
static void OnKey(WPARAM key, LPARAM l) {
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (key == VK_TAB) { MoveFocus((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1); return; }
    Widget* w = Wg(g_focus);
    if (!w || !Visible(*w) || !w->enabled) return;
    const int id = w->id;
    const bool activate = key == VK_SPACE || key == VK_RETURN;
    const bool repeat = (l & (1 << 30)) != 0;
    switch (w->type) {
    case WT::Radio: {
        int dir = (key == VK_LEFT || key == VK_UP) ? -1 : (key == VK_RIGHT || key == VK_DOWN) ? 1 : 0;
        if (dir) {
            std::vector<int> g;
            for (auto& o : g_w) if (o.type == WT::Radio && o.group == w->group) g.push_back(o.id);
            int i = (int)(std::find(g.begin(), g.end(), id) - g.begin()), n = (int)g.size();
            g_focusCue = true;
            g_focus = g[(i + dir + n) % n];
            OnWidget(g_focus);
        } else if (activate && !repeat) OnWidget(id);
        break;
    }
    case WT::Combo: {
        int n = (int)w->items.size(), s = w->sel;
        if (key == VK_F4 || (activate && !repeat)) { ShowCombo(id); break; }
        if (key == VK_UP || key == VK_LEFT) s = std::max(0, s - 1);
        else if (key == VK_DOWN || key == VK_RIGHT) s = std::min(n - 1, s + 1);
        else if (key == VK_HOME) s = 0;
        else if (key == VK_END) s = n - 1;
        else break;
        w->sel = s;
        Invalidate();
        break;
    }
    case WT::List: {
        int n = (int)g_list.size();
        if (key == VK_LEFT) ScrollBy(id, -Px(40), 0);
        else if (key == VK_RIGHT) ScrollBy(id, Px(40), 0);
        else if (n) {
            int s = g_listSel;
            if (key == VK_UP) s = std::max(0, s - 1);
            else if (key == VK_DOWN) s = std::min(n - 1, s + 1);
            else if (key == VK_HOME) s = 0;
            else if (key == VK_END) s = n - 1;
            else if (key == VK_PRIOR) s = std::max(0, s - 3);
            else if (key == VK_NEXT) s = std::min(n - 1, s + 3);
            else break;
            SelectList(std::max(0, s));
        }
        break;
    }
    case WT::Log: {
        ScrollGeo g = Geo(id);
        int page = g.view.bottom - g.view.top, lh = LineH(id);
        if (ctrl && (key == 'C' || key == VK_INSERT)) CopyLog();
        else if (ctrl && key == 'A') SelectAllLog();
        else if (key == VK_UP) ScrollBy(id, 0, -lh);
        else if (key == VK_DOWN) ScrollBy(id, 0, lh);
        else if (key == VK_LEFT) ScrollBy(id, -Px(40), 0);
        else if (key == VK_RIGHT) ScrollBy(id, Px(40), 0);
        else if (key == VK_PRIOR) ScrollBy(id, 0, -page);
        else if (key == VK_NEXT) ScrollBy(id, 0, page);
        else if (key == VK_HOME) { g_sbLog.sx = 0; ScrollBy(id, 0, -g_sbLog.sy); }
        else if (key == VK_END) ScrollBy(id, 0, g_sbLog.ch);
        break;
    }
    case WT::Edit:
        if (activate) BeginEdit(id, -1);
        break;
    default:
        if (activate && !repeat) OnWidget(id);
        break;
    }
}
static void OnMouseDown(POINT p) {
    EndEdit();
    SetFocus(g_hwnd);
    g_focusCue = false;
    int id = Hit(p);
    Widget* w = Wg(id);
    if (!w) { Invalidate(); return; }
    g_focus = id;
    switch (w->type) {
    case WT::Edit: BeginEdit(id, p.x); break;
    case WT::Combo: ShowCombo(id); break;
    case WT::List:
    case WT::Log: {
        ScrollGeo g = Geo(id);
        ScrollBox& b = Box(id);
        if (g.v && PtInRect(&g.vbar, p)) {
            if (PtInRect(&g.vth, p)) { g_dragId = id; g_dragAxis = 1; g_dragFrom = p.y; g_dragScroll = b.sy; SetCapture(g_hwnd); }
            else ScrollBy(id, 0, (p.y < g.vth.top ? -1 : 1) * (g.view.bottom - g.view.top));
        } else if (g.h && PtInRect(&g.hbar, p)) {
            if (PtInRect(&g.hth, p)) { g_dragId = id; g_dragAxis = 2; g_dragFrom = p.x; g_dragScroll = b.sx; SetCapture(g_hwnd); }
            else ScrollBy(id, (p.x < g.hth.left ? -1 : 1) * (g.view.right - g.view.left), 0);
        } else if (PtInRect(&g.view, p)) {
            if (w->type == WT::List) SelectList((p.y - g.view.top + b.sy) / LineH(id));
            else {
                LogPos at = LogHit(p);
                if (!(GetKeyState(VK_SHIFT) & 0x8000)) g_anchor = at;
                g_caret = at;
                g_dragId = id; g_dragAxis = 3;
                SetCapture(g_hwnd);
            }
        }
        break;
    }
    default:
        g_press = id;
        SetCapture(g_hwnd);
        break;
    }
    Invalidate();
}
static void OnDrag(POINT p) {
    ScrollGeo g = Geo(g_dragId);
    ScrollBox& b = Box(g_dragId);
    if (g_dragAxis == 3) {
        if (p.y < g.view.top) b.sy -= LineH(g_dragId);
        else if (p.y > g.view.bottom) b.sy += LineH(g_dragId);
        if (p.x < g.view.left) b.sx -= Px(20);
        else if (p.x > g.view.right) b.sx += Px(20);
        Geo(g_dragId);
        g_caret = LogHit(p);
    } else {
        bool vert = g_dragAxis == 1;
        RECT bar = vert ? g.vbar : g.hbar, th = vert ? g.vth : g.hth;
        int room = vert ? (bar.bottom - bar.top) - (th.bottom - th.top) : (bar.right - bar.left) - (th.right - th.left);
        int range = vert ? b.ch - (g.view.bottom - g.view.top) : b.cw - (g.view.right - g.view.left);
        if (room > 0) (vert ? b.sy : b.sx) = g_dragScroll + (int)((long long)((vert ? p.y : p.x) - g_dragFrom) * range / room);
        Geo(g_dragId);
    }
    Invalidate();
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == g_msgTaskbar && g_msgTaskbar != 0) { if (g_trayOn) { g_trayOn = false; TrayAdd(); } return 0; }
    switch (m) {
    case WM_CREATE:
        g_hwnd = h;
        BuildUi();
        return 0;

    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(h, &ps);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_RENDER: g_renderPosted = false; Render(); return 0;
    case WM_SHOWWINDOW: if (w) Invalidate(); else EndEdit(); break;
    case WM_SIZE: if (w == SIZE_MINIMIZED) EndEdit(); else Invalidate(); return 0;
    case WM_ENTERSIZEMOVE: EndEdit(); break;

    case WM_DPICHANGED: {
        const RECT* r = (const RECT*)l;
        EndEdit();
        SIZE sz = Layout(HIWORD(w), MonitorFromRect(r, MONITOR_DEFAULTTONEAREST));
        SetWindowPos(h, nullptr, r->left, r->top, sz.cx, sz.cy, SWP_NOZORDER | SWP_NOACTIVATE);
        Render();
        return 0;
    }

    case WM_NCHITTEST: {
        POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ScreenToClient(h, &p);
        RECT title = PxRect(RECT{ 0, 0, theme::kCardW, theme::kTitleH });
        if (PtInRect(&title, p) && !Hit(p)) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_NCLBUTTONDOWN: EndEdit(); break;
    case WM_SYSCOMMAND:
        if ((w & 0xFFF0) == SC_MAXIMIZE) return 0;
        if ((w & 0xFFF0) == SC_MINIMIZE) EndEdit();
        break;

    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT) {
            Widget* hw = Wg(g_hover);
            LPCWSTR cur = IDC_ARROW;
            if (hw && (hw->type == WT::Edit || hw->type == WT::Log)) cur = IDC_IBEAM;
            else if (hw && hw->type != WT::List) cur = IDC_HAND;
            SetCursor(LoadCursorW(nullptr, cur));
            return TRUE;
        }
        break;

    case WM_MOUSEMOVE: {
        POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        if (!g_tracking) {
            TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, h, 0 };
            g_tracking = TrackMouseEvent(&t) != FALSE;
        }
        if (g_dragAxis) OnDrag(p);
        int id = Hit(p);
        if (id != g_hover) { g_hover = id; Invalidate(); }
        return 0;
    }
    case WM_MOUSELEAVE: g_tracking = false; g_hover = 0; Invalidate(); return 0;
    case WM_LBUTTONDOWN: OnMouseDown(POINT{ GET_X_LPARAM(l), GET_Y_LPARAM(l) }); return 0;
    case WM_LBUTTONUP: {
        int pr = g_press, up = Hit(POINT{ GET_X_LPARAM(l), GET_Y_LPARAM(l) });
        g_press = 0; g_dragAxis = 0;
        ReleaseCapture();
        Invalidate();
        if (pr && pr == up) OnWidget(pr);
        return 0;
    }
    case WM_CAPTURECHANGED: g_press = 0; g_dragAxis = 0; Invalidate(); return 0;
    case WM_RBUTTONUP: {
        POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        if (Hit(p) == ID_ED_LOG) {
            g_focus = ID_ED_LOG;
            ClientToScreen(h, &p);
            LogMenu(p);
        }
        return 0;
    }
    case WM_CONTEXTMENU:
        if (GET_X_LPARAM(l) == -1 && GET_Y_LPARAM(l) == -1 && g_focus == ID_ED_LOG) {   // Shift+F10 / 選單鍵
            RECT r = PxRect(Wg(ID_ED_LOG)->r);
            POINT p{ r.left + Px(8), r.top + Px(8) };
            ClientToScreen(h, &p);
            LogMenu(p);
        }
        return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ScreenToClient(h, &p);
        int id = Hit(p);
        if (id != ID_LST_PATHS && id != ID_ED_LOG) id = g_focus;
        Widget* t = Wg(id);
        if (!t || !Visible(*t) || (t->type != WT::List && t->type != WT::Log)) return 0;
        int step = -GET_WHEEL_DELTA_WPARAM(w) * 3 * LineH(id) / WHEEL_DELTA;
        if (m == WM_MOUSEHWHEEL) ScrollBy(id, -step, 0);
        else if (GET_KEYSTATE_WPARAM(w) & MK_SHIFT) ScrollBy(id, step, 0);
        else ScrollBy(id, 0, step);
        return 0;
    }

    case WM_KEYDOWN: OnKey(w, l); return 0;
    case WM_SYSKEYDOWN: {
        Widget* f = Wg(g_focus);
        if (w == VK_DOWN && f && f->type == WT::Combo && Visible(*f)) { ShowCombo(f->id); return 0; }
        break;
    }
    case WM_EDITKEY:
        EndEdit();
        if (w == VK_TAB) MoveFocus(l ? -1 : 1);
        else g_focusCue = true;
        Invalidate();
        return 0;
    case WM_ENDEDIT: if ((int)w == g_editGen) EndEdit(); return 0;

    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT* mi = (MEASUREITEMSTRUCT*)l;
        if (mi->CtlType != ODT_MENU) break;
        mi->itemWidth = Px(96);
        mi->itemHeight = Px(22);
        return TRUE;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* d = (DRAWITEMSTRUCT*)l;
        Widget* c = Wg(g_menuCombo);
        if (d->CtlType != ODT_MENU || !c) break;
        int i = (int)d->itemData;
        if (i < 0 || i >= (int)c->items.size()) break;
        bool hi = (d->itemState & ODS_SELECTED) != 0;
        BrushPtr bg(CreateSolidBrush(hi ? theme::kSelect : theme::kField));
        FillRect(d->hDC, &d->rcItem, bg.get());
        SetBkMode(d->hDC, TRANSPARENT);
        SetTextColor(d->hDC, i == c->sel ? theme::kAccent : theme::kText);
        HGDIOBJ old = SelectObject(d->hDC, i == c->sel ? g_fUiB.get() : g_fUi.get());
        RECT r = d->rcItem; r.left += Px(10);
        DrawTextW(d->hDC, c->items[i].c_str(), -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(d->hDC, old);
        return TRUE;
    }

    case WM_COMMAND:
        switch (LOWORD(w)) {
        case ID_MENU_OPEN: RestoreFromTray(); break;
        case ID_MENU_RUN: if (!g_running) { LogLine(L"系統匣: 手動執行", nullptr); RunArchive(false); } break;
        case ID_MENU_EXIT: g_quit = true; DestroyWindow(h); break;
        }
        return 0;

    case WM_TRAY:
        if (l == WM_LBUTTONDBLCLK) RestoreFromTray();
        else if (l == WM_RBUTTONUP) {
            EndEdit();
            MenuPtr mn(CreatePopupMenu());
            AppendMenuW(mn.get(), MF_STRING, ID_MENU_OPEN, L"顯示視窗");
            AppendMenuW(mn.get(), MF_STRING | (g_running ? MF_GRAYED : 0), ID_MENU_RUN, L"立即執行歸檔");
            AppendMenuW(mn.get(), MF_SEPARATOR, 0, nullptr);
            AppendMenuW(mn.get(), MF_STRING, ID_MENU_EXIT, L"結束");
            POINT p; GetCursorPos(&p);
            SetForegroundWindow(h);
            TrackPopupMenu(mn.get(), TPM_RIGHTBUTTON, p.x, p.y, 0, h, nullptr);
            PostMessageW(h, WM_NULL, 0, 0);
        }
        return 0;

    case WM_CLOSE:
        if (g_running && !g_quit) return 0;
        EndEdit();
        SaveAll(false);
        DestroyWindow(h);
        return 0;

    case WM_DESTROY:
        EndEdit();
        TrayRemove();
        g_hwnd = nullptr;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static int RunGui(HINSTANCE hi, int nShow, bool startTray) {
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\AutoArchive_SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {   // 已在執行：喚醒既有視窗
        HWND ex = FindWindowW(L"AutoArchiveWnd", nullptr);
        if (ex) { ShowWindow(ex, SW_SHOW); ShowWindow(ex, SW_RESTORE); SetForegroundWindow(ex); }
        return 0;
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX ic{ sizeof(ic), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&ic);

    ws env = CheckEnvironment();
    if (!env.empty()) MessageBoxW(nullptr, env.c_str(), L"環境檢查", MB_OK | MB_ICONWARNING);

    GdiplusScope gdiplus;   // 須比所有 GDI+ 物件晚解構
    g_hInst = hi;
    g_icon = LoadIconW(hi, MAKEINTRESOURCEW(IDI_APP));
    g_fieldBrush.reset(CreateSolidBrush(theme::kField));
    g_menuBrush.reset(CreateSolidBrush(theme::kField));
    g_msgTaskbar = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc); wc.lpfnWndProc = WndProc; wc.hInstance = hi;
    wc.hIcon = g_icon; wc.hIconSm = g_icon; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"AutoArchiveWnd";
    RegisterClassExW(&wc);
    WNDCLASSEXW ec{}; ec.cbSize = sizeof(ec); ec.lpfnWndProc = EditHostProc; ec.hInstance = hi;
    ec.hCursor = LoadCursorW(nullptr, IDC_IBEAM); ec.lpszClassName = kEditHostClass;
    RegisterClassExW(&ec);

    POINT origin{ 0, 0 };
    HMONITOR mon = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(mon, &mi);
    const RECT wa = mi.rcWork;
    ws title = ws(L"檔案自動歸檔  v") + kVersion;
    HWND hw = CreateWindowExW(WS_EX_LAYERED | WS_EX_APPWINDOW, L"AutoArchiveWnd", title.c_str(),
                              WS_POPUP | WS_CLIPCHILDREN | WS_SYSMENU | WS_MINIMIZEBOX,
                              (wa.left + wa.right) / 2, (wa.top + wa.bottom) / 2, 0, 0, nullptr, nullptr, hi, nullptr);
    if (!hw) return 1;
    ImmAssociateContext(hw, nullptr);   // 主視窗不組字；輸入框有自己的輸入法內容
    SIZE sz = Layout(GetDpiForWindow(hw), mon);
    SetWindowPos(hw, nullptr, wa.left + std::max<int>(0, (wa.right - wa.left - sz.cx) / 2),
                 wa.top + std::max<int>(0, (wa.bottom - wa.top - sz.cy) / 2), sz.cx, sz.cy, SWP_NOZORDER | SWP_NOACTIVATE);

    Config c = LoadConfig();
    Apply(c);
    ShowTab(0);
    UpdateSchedUi();
    Render();   // 分層視窗須先有內容，顯示時才看得到

    if (startTray) HideToTray();
    else ShowWindow(hw, nShow);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    g_surf.Reset();
    g_base.clear();
    g_fUi.reset(); g_fUiB.reset(); g_fMono.reset();
    g_fieldBrush.reset(); g_menuBrush.reset();
    g_titleIcon.reset();
    if (mutex) CloseHandle(mutex);
    return (int)msg.wParam;
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR, int nShow) {
    wchar_t buf[MAX_PATH * 2];
    GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    g_exe = buf;
    g_baseDir = g_exe.parent_path();
    g_cfgPath = g_baseDir / L"AutoArchive.xml";
    g_logPath = g_baseDir / L"archive_history.log";

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool tray = (argc == 2 && ws(argv[1]) == L"--tray");
    int rc;
    if (argc <= 1 || tray) rc = RunGui(hi, nShow, tray);
    else rc = RunCli(argc, argv);
    if (argv) LocalFree(argv);
    return rc;
}
