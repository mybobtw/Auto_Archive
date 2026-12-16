// AutoArchive - 本地檔案自動歸檔小程式 (Win32 GUI, MSVC x64, C++17)
// 無參數 -> GUI；--tray -> GUI 並隱藏至系統匣；其他參數 -> CLI（不彈視窗）。
// 編譯: build.cmd
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wincodec.h>
#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <regex>
#include <string>
#include <vector>
#include "version.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "advapi32.lib")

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
    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return false;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{}; si.cb = sizeof(si); si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    si.hStdOutput = wr; si.hStdError = wr; si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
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
                   L"\r\n\r\n請將程式移到可寫入的資料夾（例如 D:\\Tools\\AutoArchive），\r\n或在「系統管理員 PowerShell」執行以下指令授權：\r\n\r\n"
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
// GUI
// ====================================================================
enum {
    ID_TAB = 100, ID_LST_PATHS, ID_ED_PATH, ID_BTN_BROWSE, ID_BTN_ADD, ID_BTN_UPD, ID_BTN_REM,
    ID_RB_NESTED, ID_RB_FLAT, ID_RB_SKIP, ID_RB_OVER,
    ID_CHK_SCAN, ID_CHK_DEL, ID_ED_DAYS, ID_CHK_DRY, ID_CHK_PHOTO, ID_CHK_ROC,
    ID_CHK_SCHED, ID_RB_DAILY, ID_RB_WEEKLY, ID_RB_MONTHLY, ID_CB_WEEK, ID_CB_DAY, ID_ED_TIME, ID_CHK_AUTO,
    ID_BTN_RUN, ID_BTN_SAVE, ID_LBL_STAT, ID_ED_LOG,
    ID_LBL_PATHS, ID_LBL_FMT, ID_LBL_CONF, ID_LBL_OPT, ID_LBL_TYPE, ID_LBL_WEEK, ID_LBL_DAY, ID_LBL_TIME, ID_LBL_NEXT,
    ID_LBL_DELTXT, ID_LBL_HINT, ID_LOGO,
    ID_MENU_OPEN = 300, ID_MENU_RUN, ID_MENU_EXIT
};
#define WM_TRAY (WM_APP + 1)
#define IDI_APP 101

static HINSTANCE g_hInst;
static HWND g_hwnd, g_tab;
static HFONT g_font;
static HICON g_icon;
static std::vector<HWND> g_grp0, g_grp1;
static bool g_running = false, g_trayOn = false, g_quit = false;
static UINT g_msgTaskbar;

static HWND Ctl(int id) { return GetDlgItem(g_hwnd, id); }
static ws GetText(HWND h) {
    int n = GetWindowTextLengthW(h);
    ws s(n + 1, 0);
    GetWindowTextW(h, &s[0], n + 1);
    s.resize(n);
    return s;
}
static bool Checked(int id) { return SendMessageW(Ctl(id), BM_GETCHECK, 0, 0) == BST_CHECKED; }
static void SetChecked(int id, bool v) { SendMessageW(Ctl(id), BM_SETCHECK, v ? BST_CHECKED : BST_UNCHECKED, 0); }

static HWND Mk(const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id, std::vector<HWND>* grp) {
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, g_hwnd, (HMENU)(INT_PTR)id, g_hInst, nullptr);
    if (grp) grp->push_back(c);
    return c;
}

// ---- 顏色：標籤 / 按鈕 / 頁籤各自不同 ----
struct LblColor { int id; COLORREF bg, fg; };
static const LblColor kLbl[] = {
    { ID_LBL_PATHS, RGB(221, 235, 247), RGB(0, 84, 153) },     // 藍
    { ID_LBL_FMT,   RGB(226, 240, 217), RGB(56, 87, 35) },     // 綠
    { ID_LBL_CONF,  RGB(252, 228, 214), RGB(132, 60, 12) },    // 橘
    { ID_LBL_OPT,   RGB(237, 226, 246), RGB(84, 43, 122) },    // 紫
    { ID_LBL_TYPE,  RGB(255, 230, 235), RGB(150, 30, 60) },    // 粉紅
    { ID_LBL_WEEK,  RGB(237, 226, 246), RGB(94, 50, 130) },    // 紫
    { ID_LBL_DAY,   RGB(255, 242, 204), RGB(127, 96, 0) },     // 琥珀
    { ID_LBL_TIME,  RGB(213, 240, 240), RGB(0, 100, 100) },    // 青
    { ID_LBL_NEXT,  RGB(228, 228, 228), RGB(50, 50, 50) },     // 灰
};
struct BtnColor { int id; COLORREF bg; };
static const BtnColor kBtn[] = {
    { ID_BTN_BROWSE, RGB(0, 120, 212) }, // 藍
    { ID_BTN_ADD,  RGB(0, 128, 128) },   // 青
    { ID_BTN_UPD,  RGB(176, 48, 160) },  // 洋紅
    { ID_BTN_REM,  RGB(232, 118, 0) },   // 橘
    { ID_BTN_SAVE, RGB(94, 80, 160) },   // 紫
    { ID_BTN_RUN,  RGB(16, 137, 62) },   // 綠
};
static const wchar_t* kTabName[] = { L"歸檔設定", L"排程與啟動" };
static const COLORREF kTabColor[] = { RGB(0, 120, 212), RGB(0, 128, 128) };

static COLORREF Darken(COLORREF c, int d) {
    return RGB(std::max(0, GetRValue(c) - d), std::max(0, GetGValue(c) - d), std::max(0, GetBValue(c) - d));
}
static COLORREF Lighten(COLORREF c, int d) {
    return RGB(std::min(255, GetRValue(c) + d), std::min(255, GetGValue(c) + d), std::min(255, GetBValue(c) + d));
}

static void ShowTab(int i) {
    for (HWND h : g_grp0) ShowWindow(h, i == 0 ? SW_SHOW : SW_HIDE);
    for (HWND h : g_grp1) ShowWindow(h, i == 1 ? SW_SHOW : SW_HIDE);
    TabCtrl_SetCurSel(g_tab, i);
    InvalidateRect(g_hwnd, nullptr, TRUE);
}

// ---- 設定 <-> 控制項 ----
static Config Collect() {
    Config c;
    int n = (int)SendMessageW(Ctl(ID_LST_PATHS), LB_GETCOUNT, 0, 0);
    for (int i = 0; i < n; ++i) {
        int len = (int)SendMessageW(Ctl(ID_LST_PATHS), LB_GETTEXTLEN, i, 0);
        ws s(len + 1, 0);
        SendMessageW(Ctl(ID_LST_PATHS), LB_GETTEXT, i, (LPARAM)&s[0]);
        s.resize(len);
        c.paths.push_back(s);
    }
    c.format = Checked(ID_RB_FLAT) ? L"flat" : L"nested";
    c.conflict = Checked(ID_RB_OVER) ? L"overwrite" : L"skip";
    c.dryRun = Checked(ID_CHK_DRY);
    c.scanYears = Checked(ID_CHK_SCAN);
    c.photoExif = Checked(ID_CHK_PHOTO);
    c.rocYear = Checked(ID_CHK_ROC);
    c.deleteOld = Checked(ID_CHK_DEL);
    c.deleteDays = _wtoi(GetText(Ctl(ID_ED_DAYS)).c_str());
    c.schedOn = Checked(ID_CHK_SCHED);
    c.schedType = Checked(ID_RB_WEEKLY) ? L"weekly" : (Checked(ID_RB_MONTHLY) ? L"monthly" : L"daily");
    int wi = (int)SendMessageW(Ctl(ID_CB_WEEK), CB_GETCURSEL, 0, 0);
    c.weekday = ((wi < 0 ? 0 : wi) + 1) % 7;               // 索引 0=週一 ... 6=週日
    int di = (int)SendMessageW(Ctl(ID_CB_DAY), CB_GETCURSEL, 0, 0);
    c.monthDay = (di < 0 ? 0 : di) + 1;
    c.time = GetText(Ctl(ID_ED_TIME));
    c.autostart = Checked(ID_CHK_AUTO);
    return c;
}
static void Apply(const Config& c) {
    for (auto& p : c.paths) SendMessageW(Ctl(ID_LST_PATHS), LB_ADDSTRING, 0, (LPARAM)p.c_str());
    SetChecked(ID_RB_NESTED, c.format != L"flat"); SetChecked(ID_RB_FLAT, c.format == L"flat");
    SetChecked(ID_RB_SKIP, c.conflict != L"overwrite"); SetChecked(ID_RB_OVER, c.conflict == L"overwrite");
    SetChecked(ID_CHK_DRY, c.dryRun); SetChecked(ID_CHK_SCAN, c.scanYears); SetChecked(ID_CHK_PHOTO, c.photoExif); SetChecked(ID_CHK_ROC, c.rocYear); SetChecked(ID_CHK_DEL, c.deleteOld);
    SetWindowTextW(Ctl(ID_ED_DAYS), std::to_wstring(c.deleteDays).c_str());
    SetChecked(ID_CHK_SCHED, c.schedOn);
    SetChecked(ID_RB_DAILY, c.schedType == L"daily"); SetChecked(ID_RB_WEEKLY, c.schedType == L"weekly");
    SetChecked(ID_RB_MONTHLY, c.schedType == L"monthly");
    SendMessageW(Ctl(ID_CB_WEEK), CB_SETCURSEL, (c.weekday + 6) % 7, 0);
    SendMessageW(Ctl(ID_CB_DAY), CB_SETCURSEL, c.monthDay - 1, 0);
    SetWindowTextW(Ctl(ID_ED_TIME), c.time.c_str());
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

static void AppendLog(const ws& line) {
    HWND e = Ctl(ID_ED_LOG);
    if (GetWindowTextLengthW(e) > 200000) SetWindowTextW(e, L"");
    int n = GetWindowTextLengthW(e);
    SendMessageW(e, EM_SETSEL, n, n);
    ws l = line + L"\r\n";
    SendMessageW(e, EM_REPLACESEL, FALSE, (LPARAM)l.c_str());
}
static void Pump() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        if (!IsDialogMessageW(g_hwnd, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
}

static void UpdateSchedUi() {
    Config c = Collect();
    EnableWindow(Ctl(ID_CB_WEEK), c.schedType == L"weekly");
    EnableWindow(Ctl(ID_CB_DAY), c.schedType == L"monthly");
    ws t;
    if (!c.schedOn) t = L"排程未啟用";
    else {
        time_t n = NextRun(c);
        if (!n) t = L"時間格式錯誤，無法計算下次執行";
        else { tm tt; localtime_s(&tt, &n); wchar_t b[64]; wcsftime(b, 64, L"%Y-%m-%d %H:%M", &tt); t = ws(L"下次執行: ") + b; }
    }
    SetWindowTextW(Ctl(ID_LBL_NEXT), t.c_str());
}

static void SetRunning(bool r) {
    g_running = r;
    EnableWindow(Ctl(ID_BTN_RUN), !r);
    EnableWindow(Ctl(ID_BTN_SAVE), !r);
    EnableWindow(Ctl(ID_BTN_BROWSE), !r);
    EnableWindow(Ctl(ID_BTN_ADD), !r);
    EnableWindow(Ctl(ID_BTN_UPD), !r);
    EnableWindow(Ctl(ID_BTN_REM), !r);
}

static void RunArchive(bool interactive) {
    if (g_running) return;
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
    if (interactive) SetWindowTextW(Ctl(ID_ED_LOG), L"");
    Stats tot; int cnt = 0;
    Emit emit = [&](const ws& l) { AppendLog(l); if (interactive && (++cnt % 25 == 0)) Pump(); };
    for (auto& p : c.paths) {
        Stats s = Archive(p, c.format, c.conflict, c.dryRun, days, c.scanYears, c.photoExif, c.rocYear, emit);
        tot.moved += s.moved; tot.skipped += s.skipped; tot.deleted += s.deleted; tot.error += s.error;
    }
    ws st = L"已搬移: " + std::to_wstring(tot.moved) + L"   略過: " + std::to_wstring(tot.skipped) +
            L"   已刪除: " + std::to_wstring(tot.deleted) + L"   錯誤: " + std::to_wstring(tot.error);
    SetWindowTextW(Ctl(ID_LBL_STAT), st.c_str());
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
    HWND lb = Ctl(ID_LST_PATHS);
    int len = (int)SendMessageW(lb, LB_GETTEXTLEN, i, 0);
    if (len <= 0) return ws();
    ws s(len + 1, 0);
    SendMessageW(lb, LB_GETTEXT, i, (LPARAM)&s[0]);
    s.resize(len);
    return s;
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
    ws p = NormPath(GetText(Ctl(ID_ED_PATH)));
    if (p.empty()) { MessageBoxW(owner, L"請輸入資料夾路徑，或按「瀏覽…」選取", L"路徑", MB_OK | MB_ICONINFORMATION); return false; }
    std::error_code ec;
    if (!fs::is_directory(fs::path(p), ec)) {
        MessageBoxW(owner, (L"資料夾不存在:\r\n" + p).c_str(), L"路徑", MB_OK | MB_ICONERROR);
        return false;
    }
    int n = (int)SendMessageW(Ctl(ID_LST_PATHS), LB_GETCOUNT, 0, 0);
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

static void BuildUi() {
    // 頁籤列（自繪，各頁籤不同顏色）
    g_tab = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TCS_OWNERDRAWFIXED,
                            10, 8, 720, 34, g_hwnd, (HMENU)(INT_PTR)ID_TAB, g_hInst, nullptr);
    for (int i = 0; i < 2; ++i) {
        TCITEMW it{}; it.mask = TCIF_TEXT; it.pszText = (LPWSTR)kTabName[i];
        TabCtrl_InsertItem(g_tab, i, &it);
    }
    TabCtrl_SetItemSize(g_tab, 150, 30);

    // Logo（右上角，32x32，取自 exe 內嵌圖示）
    HWND logo = Mk(L"STATIC", L"", SS_ICON, 692, 8, 32, 32, ID_LOGO, nullptr);
    HICON lg = (HICON)LoadImageW(g_hInst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
    if (lg) SendMessageW(logo, STM_SETIMAGE, IMAGE_ICON, (LPARAM)lg);

    const DWORD LBL = SS_CENTER | SS_CENTERIMAGE;
    // ---- 分頁一：歸檔設定 ----
    Mk(L"STATIC", L"目標資料夾", LBL, 20, 56, 100, 26, ID_LBL_PATHS, &g_grp0);
    HWND lb = Mk(L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | WS_HSCROLL | LBS_NOINTEGRALHEIGHT | WS_TABSTOP, 130, 54, 470, 78, ID_LST_PATHS, &g_grp0);
    SendMessageW(lb, LB_SETHORIZONTALEXTENT, 1500, 0);
    // 路徑輸入列：可直接輸入路徑，或按「瀏覽…」選取；選取清單項目時會帶入此欄以便修改
    HWND ep = Mk(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, 130, 138, 350, 26, ID_ED_PATH, &g_grp0);
    SendMessageW(ep, EM_SETCUEBANNER, TRUE, (LPARAM)L"輸入資料夾路徑，再按「新增」或「更新選取」");
    Mk(L"BUTTON", L"瀏覽…", BS_OWNERDRAW | WS_TABSTOP, 486, 136, 114, 30, ID_BTN_BROWSE, &g_grp0);
    Mk(L"BUTTON", L"新增", BS_OWNERDRAW | WS_TABSTOP, 610, 54, 110, 30, ID_BTN_ADD, &g_grp0);
    Mk(L"BUTTON", L"更新選取", BS_OWNERDRAW | WS_TABSTOP, 610, 90, 110, 30, ID_BTN_UPD, &g_grp0);
    Mk(L"BUTTON", L"移除選取", BS_OWNERDRAW | WS_TABSTOP, 610, 126, 110, 30, ID_BTN_REM, &g_grp0);

    Mk(L"STATIC", L"資料夾結構", LBL, 20, 178, 100, 26, ID_LBL_FMT, &g_grp0);
    Mk(L"BUTTON", L"兩層 YYYY\\MM（預設）", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 130, 178, 250, 26, ID_RB_NESTED, &g_grp0);
    Mk(L"BUTTON", L"單層 YYYY-MM", BS_AUTORADIOBUTTON, 390, 178, 200, 26, ID_RB_FLAT, &g_grp0);

    Mk(L"STATIC", L"同名檔案", LBL, 20, 212, 100, 26, ID_LBL_CONF, &g_grp0);
    Mk(L"BUTTON", L"略過不處理（預設）", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 130, 212, 250, 26, ID_RB_SKIP, &g_grp0);
    Mk(L"BUTTON", L"覆蓋同名檔案", BS_AUTORADIOBUTTON, 390, 212, 200, 26, ID_RB_OVER, &g_grp0);

    // 其他選項：單欄、同一左緣 (x=130)、等距 30px，每列一項
    Mk(L"STATIC", L"其他選項", LBL, 20, 250, 100, 26, ID_LBL_OPT, &g_grp0);
    Mk(L"BUTTON", L"掃描已存在的年份資料夾 (YYYY)", BS_AUTOCHECKBOX | WS_GROUP | WS_TABSTOP, 130, 250, 590, 26, ID_CHK_SCAN, &g_grp0);
    Mk(L"BUTTON", L"年資料夾加註民國年，例如 2024(113)", BS_AUTOCHECKBOX | WS_TABSTOP, 130, 280, 590, 26, ID_CHK_ROC, &g_grp0);
    Mk(L"BUTTON", L"照片依 EXIF 拍攝日期歸檔並改名", BS_AUTOCHECKBOX | WS_TABSTOP, 130, 310, 590, 26, ID_CHK_PHOTO, &g_grp0);
    Mk(L"BUTTON", L"模擬試跑 (Dry Run)", BS_AUTOCHECKBOX | WS_TABSTOP, 130, 340, 590, 26, ID_CHK_DRY, &g_grp0);
    Mk(L"BUTTON", L"刪除修改時間超過", BS_AUTOCHECKBOX | WS_TABSTOP, 130, 370, 160, 26, ID_CHK_DEL, &g_grp0);
    Mk(L"EDIT", L"30", WS_BORDER | ES_CENTER | ES_NUMBER | WS_TABSTOP, 294, 370, 50, 26, ID_ED_DAYS, &g_grp0);
    Mk(L"STATIC", L"日的 .log/.txt（永久刪除）", SS_CENTERIMAGE, 352, 370, 368, 26, ID_LBL_DELTXT, &g_grp0);

    // ---- 分頁二：排程與啟動 ----
    Mk(L"BUTTON", L"啟用排程（寫入 Windows 工作排程器；關閉本程式後仍會在時間到時執行）", BS_AUTOCHECKBOX | WS_TABSTOP, 20, 56, 600, 26, ID_CHK_SCHED, &g_grp1);
    Mk(L"STATIC", L"排程類型", LBL, 20, 94, 100, 26, ID_LBL_TYPE, &g_grp1);
    Mk(L"BUTTON", L"每日", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 130, 94, 80, 26, ID_RB_DAILY, &g_grp1);
    Mk(L"BUTTON", L"每週", BS_AUTORADIOBUTTON, 220, 94, 80, 26, ID_RB_WEEKLY, &g_grp1);
    Mk(L"BUTTON", L"每月", BS_AUTORADIOBUTTON, 310, 94, 80, 26, ID_RB_MONTHLY, &g_grp1);
    Mk(L"STATIC", L"每週星期", LBL, 20, 130, 100, 26, ID_LBL_WEEK, &g_grp1);
    HWND cw = Mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_GROUP | WS_TABSTOP, 130, 128, 110, 220, ID_CB_WEEK, &g_grp1);
    const wchar_t* wd[] = { L"週一", L"週二", L"週三", L"週四", L"週五", L"週六", L"週日" };
    for (auto s : wd) SendMessageW(cw, CB_ADDSTRING, 0, (LPARAM)s);
    Mk(L"STATIC", L"每月日期", LBL, 20, 166, 100, 26, ID_LBL_DAY, &g_grp1);
    HWND cd = Mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 130, 164, 110, 220, ID_CB_DAY, &g_grp1);
    for (int i = 1; i <= 28; ++i) SendMessageW(cd, CB_ADDSTRING, 0, (LPARAM)(std::to_wstring(i) + L" 日").c_str());
    Mk(L"STATIC", L"執行時間", LBL, 20, 202, 100, 26, ID_LBL_TIME, &g_grp1);
    HWND et = Mk(L"EDIT", L"02:00", WS_BORDER | ES_CENTER | WS_TABSTOP, 130, 200, 70, 26, ID_ED_TIME, &g_grp1);
    SendMessageW(et, EM_SETLIMITTEXT, 5, 0);
    Mk(L"STATIC", L"HH:MM（24 小時制）", SS_CENTERIMAGE, 210, 200, 300, 26, ID_LBL_HINT, &g_grp1);
    Mk(L"BUTTON", L"隨 Windows 開機自動啟動（啟動後隱藏至系統匣）", BS_AUTOCHECKBOX | WS_TABSTOP, 130, 238, 560, 26, ID_CHK_AUTO, &g_grp1);
    Mk(L"STATIC", L"", LBL, 130, 276, 420, 26, ID_LBL_NEXT, &g_grp1);

    // ---- 共用：按鈕、統計、紀錄 ----
    Mk(L"STATIC", L"已搬移: 0   略過: 0   已刪除: 0   錯誤: 0", SS_CENTERIMAGE, 20, 412, 460, 26, ID_LBL_STAT, nullptr);
    Mk(L"BUTTON", L"儲存設定", BS_OWNERDRAW | WS_TABSTOP, 500, 408, 110, 34, ID_BTN_SAVE, nullptr);
    Mk(L"BUTTON", L"開始歸檔", BS_OWNERDRAW | WS_TABSTOP, 620, 408, 110, 34, ID_BTN_RUN, nullptr);
    Mk(L"EDIT", L"", WS_BORDER | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL,
       10, 452, 720, 204, ID_ED_LOG, nullptr);

    // 全域字型 14px
    EnumChildWindows(g_hwnd, [](HWND h, LPARAM) -> BOOL { SendMessageW(h, WM_SETFONT, (WPARAM)g_font, TRUE); return TRUE; }, 0);
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == g_msgTaskbar && g_msgTaskbar != 0) { if (g_trayOn) { g_trayOn = false; TrayAdd(); } return 0; }
    switch (m) {
    case WM_CREATE:
        g_hwnd = h;
        BuildUi();
        return 0;

    case WM_NOTIFY: {
        NMHDR* n = (NMHDR*)l;
        if (n->idFrom == ID_TAB && n->code == TCN_SELCHANGE) ShowTab(TabCtrl_GetCurSel(g_tab));
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(w), code = HIWORD(w);
        switch (id) {
        case ID_LST_PATHS: if (code == LBN_SELCHANGE) {   // 選取項目 -> 帶入輸入欄，可直接修改
            int i = (int)SendMessageW(Ctl(ID_LST_PATHS), LB_GETCURSEL, 0, 0);
            if (i >= 0) SetWindowTextW(Ctl(ID_ED_PATH), ListItem(i).c_str());
        } break;
        case ID_BTN_BROWSE: if (code == BN_CLICKED) {
            ws p;
            if (PickFolder(h, p)) SetWindowTextW(Ctl(ID_ED_PATH), p.c_str());
        } break;
        case ID_BTN_ADD: if (code == BN_CLICKED) {
            ws p;
            if (!CheckPathInput(h, -1, p)) break;
            HWND lb = Ctl(ID_LST_PATHS);
            int idx = (int)SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)p.c_str());
            SendMessageW(lb, LB_SETCURSEL, idx, 0);
            SaveAll(false);
        } break;
        case ID_BTN_UPD: if (code == BN_CLICKED) {
            HWND lb = Ctl(ID_LST_PATHS);
            int i = (int)SendMessageW(lb, LB_GETCURSEL, 0, 0);
            if (i < 0) { MessageBoxW(h, L"請先在清單中選取要修改的項目", L"更新選取", MB_OK | MB_ICONINFORMATION); break; }
            ws p;
            if (!CheckPathInput(h, i, p)) break;
            SendMessageW(lb, LB_DELETESTRING, i, 0);
            SendMessageW(lb, LB_INSERTSTRING, i, (LPARAM)p.c_str());
            SendMessageW(lb, LB_SETCURSEL, i, 0);
            SaveAll(false);
        } break;
        case ID_BTN_REM: if (code == BN_CLICKED) {
            HWND lb = Ctl(ID_LST_PATHS);
            int i = (int)SendMessageW(lb, LB_GETCURSEL, 0, 0);
            if (i >= 0) {
                SendMessageW(lb, LB_DELETESTRING, i, 0);
                SetWindowTextW(Ctl(ID_ED_PATH), L"");
                SaveAll(false);
            }
        } break;
        case ID_BTN_SAVE: if (code == BN_CLICKED) SaveAll(true); break;
        case ID_BTN_RUN: if (code == BN_CLICKED) { SaveAll(false); RunArchive(true); } break;
        case ID_CHK_DEL: if (code == BN_CLICKED && Checked(ID_CHK_DEL)) {
            if (MessageBoxW(h, L"啟用後，執行時會永久刪除修改時間超過指定日數的 .log/.txt 檔案\r\n（不經資源回收筒，無法復原）。\r\n\r\n確定要啟用過期刪除？",
                            L"確認啟用過期刪除", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
                SetChecked(ID_CHK_DEL, false);
        } break;
        case ID_CHK_SCHED: case ID_RB_DAILY: case ID_RB_WEEKLY: case ID_RB_MONTHLY:
            if (code == BN_CLICKED) UpdateSchedUi(); break;
        case ID_ED_TIME: if (code == EN_CHANGE) UpdateSchedUi(); break;
        case ID_MENU_OPEN: RestoreFromTray(); break;
        case ID_MENU_RUN: if (!g_running) { LogLine(L"系統匣: 手動執行", nullptr); RunArchive(false); } break;
        case ID_MENU_EXIT: g_quit = true; DestroyWindow(h); break;
        }
        return 0;
    }

    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)w; int id = GetDlgCtrlID((HWND)l);
        static std::vector<std::pair<COLORREF, HBRUSH>> cache;
        auto brush = [&](COLORREF c) {
            for (auto& p : cache) if (p.first == c) return p.second;
            HBRUSH b = CreateSolidBrush(c); cache.push_back({ c, b }); return b;
        };
        for (auto& lc : kLbl) if (lc.id == id) {
            SetTextColor(dc, lc.fg); SetBkColor(dc, lc.bg); return (LRESULT)brush(lc.bg);
        }
        SetTextColor(dc, RGB(40, 40, 40)); SetBkColor(dc, RGB(255, 255, 255));
        return (LRESULT)brush(RGB(255, 255, 255));
    }

    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* d = (DRAWITEMSTRUCT*)l;
        if (d->CtlID == ID_TAB) {
            int i = (int)d->itemID; bool sel = (d->itemState & ODS_SELECTED) != 0;
            COLORREF base = kTabColor[i < 2 ? i : 0];
            COLORREF bg = sel ? base : Lighten(base, 140);
            HBRUSH b = CreateSolidBrush(bg); FillRect(d->hDC, &d->rcItem, b); DeleteObject(b);
            SetBkMode(d->hDC, TRANSPARENT);
            SetTextColor(d->hDC, sel ? RGB(255, 255, 255) : Darken(base, 40));
            SelectObject(d->hDC, g_font);
            DrawTextW(d->hDC, kTabName[i < 2 ? i : 0], -1, &d->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            return TRUE;
        }
        for (auto& bc : kBtn) if (bc.id == (int)d->CtlID) {
            bool dis = (d->itemState & ODS_DISABLED) != 0, press = (d->itemState & ODS_SELECTED) != 0;
            COLORREF bg = dis ? RGB(170, 170, 170) : (press ? Darken(bc.bg, 40) : bc.bg);
            HBRUSH b = CreateSolidBrush(bg); FillRect(d->hDC, &d->rcItem, b); DeleteObject(b);
            SetBkMode(d->hDC, TRANSPARENT); SetTextColor(d->hDC, RGB(255, 255, 255));
            SelectObject(d->hDC, g_font);
            ws t = GetText(d->hwndItem);
            DrawTextW(d->hDC, t.c_str(), -1, &d->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            if (d->itemState & ODS_FOCUS) { RECT r = d->rcItem; InflateRect(&r, -3, -3); DrawFocusRect(d->hDC, &r); }
            return TRUE;
        }
        break;
    }

    case WM_TRAY:
        if (l == WM_LBUTTONDBLCLK) RestoreFromTray();
        else if (l == WM_RBUTTONUP) {
            HMENU mn = CreatePopupMenu();
            AppendMenuW(mn, MF_STRING, ID_MENU_OPEN, L"開啟視窗");
            AppendMenuW(mn, MF_STRING | (g_running ? MF_GRAYED : 0), ID_MENU_RUN, L"立即執行歸檔");
            AppendMenuW(mn, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(mn, MF_STRING, ID_MENU_EXIT, L"結束程式");
            POINT p; GetCursorPos(&p);
            SetForegroundWindow(h);
            TrackPopupMenu(mn, TPM_RIGHTBUTTON, p.x, p.y, 0, h, nullptr);
            PostMessageW(h, WM_NULL, 0, 0);
            DestroyMenu(mn);
        }
        return 0;

    case WM_CLOSE:
        if (g_running && !g_quit) return 0;
        SaveAll(false);
        DestroyWindow(h);
        return 0;

    case WM_DESTROY:
        TrayRemove();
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
    INITCOMMONCONTROLSEX ic{ sizeof(ic), ICC_TAB_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&ic);

    ws env = CheckEnvironment();
    if (!env.empty()) MessageBoxW(nullptr, env.c_str(), L"環境檢查", MB_OK | MB_ICONWARNING);

    g_hInst = hi;
    g_icon = LoadIconW(hi, MAKEINTRESOURCEW(IDI_APP));
    g_font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                         CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft JhengHei UI");
    g_msgTaskbar = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc); wc.lpfnWndProc = WndProc; wc.hInstance = hi;
    wc.hIcon = g_icon; wc.hIconSm = g_icon; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH); wc.lpszClassName = L"AutoArchiveWnd";
    RegisterClassExW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc{ 0, 0, 740, 666 };
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    ws title = ws(L"檔案自動歸檔  v") + kVersion;
    HWND hw = CreateWindowExW(0, L"AutoArchiveWnd", title.c_str(), style, CW_USEDEFAULT, CW_USEDEFAULT,
                              rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr, hi, nullptr);
    if (!hw) return 1;

    Config c = LoadConfig();
    Apply(c);
    ShowTab(0);
    UpdateSchedUi();

    if (startTray) HideToTray();
    else ShowWindow(hw, nShow);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hw, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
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
