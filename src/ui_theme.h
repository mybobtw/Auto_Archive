#pragma once
// ui_theme.h - 介面配色與版面尺寸（96 DPI 的邏輯像素）。
#include <windows.h>

namespace theme {

constexpr int kCardW = 740;
constexpr int kCardMaxH = 712;
constexpr int kCardMinH = 568;
constexpr int kGlow = 12;        // 卡片四周保留給暖琥珀光暈的透明邊
constexpr int kRadius = 16;      // 卡片圓角
constexpr int kTitleH = 48;      // 標題列高度（可拖曳）
constexpr int kFontPx = 14;
constexpr int kBarPx = 10;       // 自繪捲軸寬度
constexpr int kRowPx = 20;       // 清單列高

constexpr const wchar_t* kUiFont = L"Microsoft JhengHei UI";
constexpr const wchar_t* kMonoFont = L"Cascadia Mono";
constexpr const wchar_t* kMonoFallback = L"Consolas";

constexpr COLORREF kNavyTop = RGB(20, 38, 66);      // #142642
constexpr COLORREF kNavy = RGB(15, 30, 54);         // #0F1E36
constexpr COLORREF kText = RGB(203, 213, 225);      // #CBD5E1
constexpr COLORREF kDim = RGB(110, 125, 148);       // 停用文字、提示字
constexpr COLORREF kAccent = RGB(255, 209, 102);    // #FFD166
constexpr COLORREF kBlue = RGB(96, 165, 250);       // #60A5FA
constexpr COLORREF kField = RGB(11, 23, 41);        // #0B1729
constexpr COLORREF kGlowColor = RGB(255, 176, 60);
constexpr COLORREF kSelect = RGB(37, 78, 140);      // 清單／紀錄的選取底色
constexpr COLORREF kWhite = RGB(255, 255, 255);
constexpr int kGlowAlpha = 48;
constexpr int kBorderAlpha = 31;

// 標籤：色塊底色（半透明疊在卡片上）與文字色
struct Pill { COLORREF tint, fg; };
constexpr Pill kPillPaths = { RGB(96, 165, 250), RGB(147, 197, 253) };   // 藍
constexpr Pill kPillFmt = { RGB(74, 222, 128), RGB(134, 239, 172) };     // 綠
constexpr Pill kPillConf = { RGB(251, 146, 60), RGB(253, 186, 116) };    // 橘
constexpr Pill kPillOpt = { RGB(192, 132, 252), RGB(216, 180, 254) };    // 紫
constexpr Pill kPillType = { RGB(244, 114, 182), RGB(249, 168, 212) };   // 粉紅
constexpr Pill kPillWeek = { RGB(129, 140, 248), RGB(165, 180, 252) };   // 靛
constexpr Pill kPillDay = { RGB(251, 191, 36), RGB(252, 211, 77) };      // 琥珀
constexpr Pill kPillTime = { RGB(45, 212, 191), RGB(94, 234, 212) };     // 青
constexpr Pill kPillNext = { RGB(148, 163, 184), RGB(226, 232, 240) };   // 灰

// 按鈕：填色與文字色
struct Btn { COLORREF bg, fg; };
constexpr Btn kBtnBrowse = { RGB(37, 99, 235), kWhite };      // 藍
constexpr Btn kBtnAdd = { RGB(13, 128, 118), kWhite };        // 青
constexpr Btn kBtnUpdate = { RGB(232, 121, 249), kNavy };     // 洋紅 #E879F9
constexpr Btn kBtnRemove = { RGB(251, 146, 60), kNavy };      // 橘
constexpr Btn kBtnSave = { RGB(124, 58, 237), kWhite };       // 紫
constexpr Btn kBtnRun = { kAccent, kNavy };                   // 實心琥珀

constexpr COLORREF kTabColor[] = { RGB(37, 99, 235), RGB(13, 128, 118), RGB(124, 58, 237) };   // 藍、青、紫

}  // namespace theme
