// ============================================================
//  BootHop - ui.h
//  The window toolkit on plain Win32 (ui.cpp): the dark look of the C#
//  version ("Dark Console") or a light one (SetTheme, setting "theme"),
//  DPI scaling, fonts, controls and callbacks. Only what BootHop uses of
//  the toolkit of WimSmith (no tabs, menus, scrolling pages, number fields).
//    - containers (Panel): child windows with a background color; they
//      route the notifications of their controls to the callbacks
//      (OnClick / OnChange) and call their layout on WM_SIZE;
//    - buttons are owner drawn, check boxes and the progress
//      line are classes of their own;
//    - edits, combo boxes and lists are the Windows controls
//      with the theme's colors (WM_CTLCOLOR*, SetWindowTheme).
//  Sizes are given in pixels at 96 DPI and scaled with S().
// ============================================================
#pragma once
#include "common.h"
#include <functional>
#include <commctrl.h>

namespace ui
{
    using std::wstring;
    typedef std::function<void()> Fn;

    extern float Scale;
    extern HINSTANCE Inst;
    extern HWND Main;                     // the main window (owner of message boxes)
    extern HFONT FontUI, FontBold, FontMono;
    inline int S(int px) { return (int)(px * Scale + (px >= 0 ? 0.5f : -0.5f)); }

    // the colors of the theme: dark by default; SetTheme(false) gives the
    // light set (before the windows are made: they keep the colors they got)
    namespace color
    {
        inline COLORREF Back = RGB(0x17, 0x19, 0x1C);       // window
        inline COLORREF Panel = RGB(0x20, 0x23, 0x28);      // fields, boxes
        inline COLORREF Button = RGB(0x2A, 0x2E, 0x34);
        inline COLORREF ButtonHover = RGB(0x34, 0x39, 0x40);
        inline COLORREF Border = RGB(0x35, 0x3A, 0x40);
        inline COLORREF Line = RGB(0x2C, 0x30, 0x35);
        inline COLORREF Footer = RGB(0x11, 0x13, 0x16);
        inline COLORREF Text = RGB(0xE6, 0xE8, 0xEB);
        inline COLORREF Dim = RGB(0xA0, 0xA6, 0xAE);
        inline COLORREF Accent = RGB(0x3D, 0xD6, 0xC6);
        inline COLORREF AccentText = RGB(0x08, 0x20, 0x1E);
        inline COLORREF AccentSoft = RGB(0x7F, 0xE3, 0xD8);
        inline COLORREF Danger = RGB(0xF4, 0x70, 0x67);
        inline COLORREF DangerText = RGB(0x1A, 0x08, 0x07);
        inline COLORREF Selected = RGB(0x1D, 0x3B, 0x39);
        inline COLORREF Strong = RGB(0xFF, 0xFF, 0xFF);     // the selected row
    }
    extern bool DarkMode;
    void SetTheme(bool dark);
    // the visual style of a control: "DarkMode_X" in the dark theme, "X" in the light one
    const wchar_t* ThemeApp(const wchar_t* darkName);
    HBRUSH Brush(COLORREF c);
    COLORREF Lighter(COLORREF c, float amount);

    // ---- start ----
    void Init(HINSTANCE inst);            // classes, common controls, DPI
    void InitFonts(const wstring& family);
    int MessageLoop();                    // until WM_QUIT; Tab / Enter between controls
    void DarkTitle(HWND top);             // the title bar in the theme (dark or not)

    // ---- callbacks ----
    void OnClick(HWND h, Fn f);           // buttons, check boxes
    void OnChange(HWND h, Fn f);          // text, selection, checked state

    // ---- windows ----
    HWND TopWindow(const wstring& title, int w, int h, HWND owner, DWORD style = WS_OVERLAPPEDWINDOW);
    HWND Panel(HWND parent, COLORREF back);
    COLORREF BackOf(HWND h);
    void SetLayout(HWND panel, std::function<void(int w, int h)> f);
    void SetMinSize(HWND top, int w, int h);          // 96-DPI pixels of the client area (at most the screen)
    // small screens (a Windows PE without a video driver: 640 x 480, 800 x 600)
    void FitToWorkArea(HWND top);                     // smaller and moved, so that it is on the screen
    void OnClose(HWND top, std::function<bool()> f);  // false: the window stays
    void OnDestroy(HWND top, Fn f);
    void SetTimer(HWND w, UINT_PTR id, UINT ms, Fn f);
    void KillTimer(HWND w, UINT_PTR id);
    void Relayout(HWND panel);

    // ---- controls ----
    HWND Label(HWND parent, const wstring& text, HFONT font = nullptr, COLORREF fore = color::Text, DWORD style = 0);
    HWND Button(HWND parent, const wstring& text);
    void Primary(HWND button, bool danger);            // filled in the accent / danger color
    HWND Edit(HWND parent, DWORD style = 0);
    HWND Combo(HWND parent);
    HWND Check(HWND parent, const wstring& text);
    // a details list (dark; the selected row in the accent tone, also
    // without focus); columns: { title, width at 96 DPI }, right aligned when width < 0
    HWND List(HWND parent, const std::vector<std::pair<wstring, int>>& columns, DWORD style = LVS_SINGLESEL);
    // more notifications of a list (LVN_GETDISPINFO, LVN_COLUMNCLICK, ...); true = handled
    void OnListNotify(HWND list, std::function<bool(NMHDR*, LRESULT&)> f);
    int ListAdd(HWND list, const std::vector<wstring>& cells);
    void ListClear(HWND list);
    int ListSelected(HWND list);                      // -1 = none
    void ListSelect(HWND list, int index);
    void OnListDoubleClick(HWND list, Fn f);          // OnChange: the selection
    HWND Progress(HWND parent);
    void Tooltip(HWND control, const wstring& text);    // also the description for screen readers
    void AccName(HWND h, const wstring& text);          // the name a screen reader reads (a list, ...)

    void SetColor(HWND label, COLORREF fore);
    wstring GetText(HWND h);
    void SetText(HWND h, const wstring& text);
    void Enable(HWND h, bool on);
    void Show(HWND h, bool on);
    bool Checked(HWND h);
    void SetChecked(HWND h, bool on);
    int ComboIndex(HWND h);
    void ComboSelect(HWND h, int index);              // fires OnChange when it changes
    int ComboAdd(HWND h, const wstring& text);
    void ComboClear(HWND h);
    void ProgressMarquee(HWND p, bool on);

    int TextWidth(HFONT font, const wstring& text);
    int CheckWidth(HWND check);                       // box + text
    void Move(HWND h, int x, int y, int w, int hgt);  // in pixels (already scaled)

    // ---- messages and dialogs ----
    void Info(const wstring& text, UINT icon = MB_ICONINFORMATION);
    bool YesNo(const wstring& text, UINT icon = MB_ICONQUESTION);
    // a question whose buttons say what they do (a task dialog): true = yes;
    // MB_ICONQUESTION shows no icon
    // hide: with a check box "do not show this again"; gets its state
    bool Confirm(const wstring& text, UINT icon, const wstring& yes, const wstring& no, const wstring& hideText = wstring(), bool* hide = nullptr);
    // Enter / Esc in a window (IsDialogMessage sends IDOK / IDCANCEL)
    void OnKeys(HWND top, Fn ok, Fn cancel);
    // a window as a modal dialog over Main: returns the value given to EndModal (0 = closed)
    int RunModal(HWND dlg);
    void EndModal(HWND dlg, int result);
    HWND Dialog(const wstring& title, int w, int h);   // fixed size, no taskbar button, over Main

    // the file dialog (filedlg.cpp: a window of this program, no Explorer / shell
    // dialog, so it works in Windows PE); filters: { name, "*.wim;*.esd" } ...;
    // false = cancelled
    typedef std::vector<std::pair<wstring, wstring>> Filters;
    bool OpenFiles(const Filters& filters, const wstring& initialDir, std::vector<wstring>& files);
}
