// ============================================================
//  BootHop - ui.cpp
//  The window toolkit (see ui.h).
// ============================================================
#include "ui.h"
#include <commctrl.h>
#include <uxtheme.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <initguid.h>   // PROPID_ACC_* of oleacc.h are defined here (no lib has them)
#include <oleacc.h>
#include <algorithm>
#include <map>
#include <set>

namespace ui
{
    float Scale = 1.0f;
    HINSTANCE Inst;
    HWND Main;
    HFONT FontUI, FontBold, FontMono;

    static const wchar_t* const PanelClass = L"BootHopPanel";
    static const wchar_t* const TopClass = L"BootHopWindow";
    static const wchar_t* const CheckClass = L"BootHopCheck";
    static const wchar_t* const ProgressClass = L"BootHopProgress";

    // ---------- state of the windows ----------

    struct Handlers
    {
        std::vector<Fn> click, change;
        std::function<LRESULT(NMHDR*)> notify;
    };
    static std::map<HWND, Handlers> handlers;
    static std::map<HWND, COLORREF> foreColors, backColors;
    static std::map<HWND, std::function<void(int, int)>> layouts;
    static std::map<HWND, SIZE> minSizes;
    static std::map<HWND, std::function<bool()>> closers;
    static std::map<HWND, Fn> destroyers;
    static std::map<std::pair<HWND, UINT_PTR>, Fn> timers;
    static std::map<HWND, int> buttonKinds;   // 1 = accent, 2 = danger
    static std::map<COLORREF, HBRUSH> brushes;
    static HWND hovered;
    static std::map<HWND, Fn> listDouble;
    static std::map<HWND, std::function<bool(NMHDR*, LRESULT&)>> listExtra;
    static std::map<HWND, std::pair<Fn, Fn>> keyHandlers;   // Enter / Esc of a window
    static std::map<HWND, int> modalResults;

    HBRUSH Brush(COLORREF c)
    {
        auto it = brushes.find(c);
        if (it != brushes.end()) return it->second;
        HBRUSH b = CreateSolidBrush(c);
        brushes[c] = b;
        return b;
    }

    bool DarkMode = true;

    void SetTheme(bool dark)
    {
        DarkMode = dark;
        using namespace color;
        if (dark)
        {
            Back = RGB(0x17, 0x19, 0x1C); color::Panel = RGB(0x20, 0x23, 0x28);
            color::Button = RGB(0x2A, 0x2E, 0x34); ButtonHover = RGB(0x34, 0x39, 0x40);
            Border = RGB(0x35, 0x3A, 0x40); Line = RGB(0x2C, 0x30, 0x35); Footer = RGB(0x11, 0x13, 0x16);
            Text = RGB(0xE6, 0xE8, 0xEB); Dim = RGB(0xA0, 0xA6, 0xAE);
            Accent = RGB(0x3D, 0xD6, 0xC6); AccentText = RGB(0x08, 0x20, 0x1E); AccentSoft = RGB(0x7F, 0xE3, 0xD8);
            Danger = RGB(0xF4, 0x70, 0x67); DangerText = RGB(0x1A, 0x08, 0x07);
            Selected = RGB(0x1D, 0x3B, 0x39); Strong = RGB(0xFF, 0xFF, 0xFF);
        }
        else
        {
            Back = RGB(0xF3, 0xF4, 0xF6); color::Panel = RGB(0xFF, 0xFF, 0xFF);
            color::Button = RGB(0xE4, 0xE7, 0xEB); ButtonHover = RGB(0xD8, 0xDC, 0xE1);
            Border = RGB(0xB8, 0xBE, 0xC6); Line = RGB(0xD3, 0xD7, 0xDC); Footer = RGB(0xE6, 0xE8, 0xEB);
            Text = RGB(0x1E, 0x22, 0x27); Dim = RGB(0x5C, 0x63, 0x6C);
            // Accent: white on it 5.01:1, it on Back 4.55:1 (0E8A7F was 4.23 / 3.85)
            Accent = RGB(0x0B, 0x7D, 0x73); AccentText = RGB(0xFF, 0xFF, 0xFF); AccentSoft = RGB(0x0A, 0x6E, 0x65);
            Danger = RGB(0xC6, 0x35, 0x2B); DangerText = RGB(0xFF, 0xFF, 0xFF);
            Selected = RGB(0xC8, 0xEC, 0xE7); Strong = RGB(0x00, 0x00, 0x00);
        }
    }

    const wchar_t* ThemeApp(const wchar_t* darkName)
    {
        if (DarkMode || wcsncmp(darkName, L"DarkMode_", 9) != 0) return darkName;
        return darkName + 9;
    }

    COLORREF Lighter(COLORREF c, float a)
    {
        auto up = [a](int v) { return (int)(v + (255 - v) * a); };
        return RGB(up(GetRValue(c)), up(GetGValue(c)), up(GetBValue(c)));
    }

    static COLORREF Darker(COLORREF c, float a)
    {
        auto down = [a](int v) { return (int)(v * (1 - a)); };
        return RGB(down(GetRValue(c)), down(GetGValue(c)), down(GetBValue(c)));
    }

    // ---------- what screen readers get (MSAA dynamic annotation) ----------
    // the controls drawn here have no role / state of their own (a check box
    // is a plain window); names and descriptions are set the same way

    static std::set<HWND> annotated;

    static IAccPropServices* AccProps()
    {
        static IAccPropServices* s = nullptr;
        static bool tried = false;
        if (!tried)
        {
            tried = true;
            if (FAILED(CoCreateInstance(__uuidof(CAccPropServices), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IAccPropServices), (void**)&s))) s = nullptr;
        }
        return s;
    }

    static void AccString(HWND h, const MSAAPROPID& prop, const wstring& text)
    {
        IAccPropServices* a = AccProps();
        if (!a) return;
        a->SetHwndPropStr(h, (DWORD)OBJID_CLIENT, CHILDID_SELF, prop, text.c_str());
        annotated.insert(h);
    }

    static void AccNumber(HWND h, const MSAAPROPID& prop, LONG value)
    {
        IAccPropServices* a = AccProps();
        if (!a) return;
        VARIANT v = {};
        v.vt = VT_I4;
        v.lVal = value;
        a->SetHwndProp(h, (DWORD)OBJID_CLIENT, CHILDID_SELF, prop, v);
        annotated.insert(h);
    }

    static void AccClear(HWND h)
    {
        if (!annotated.erase(h)) return;
        MSAAPROPID props[] = { PROPID_ACC_NAME, PROPID_ACC_DESCRIPTION, PROPID_ACC_ROLE, PROPID_ACC_STATE };
        if (IAccPropServices* a = AccProps()) a->ClearHwndProps(h, (DWORD)OBJID_CLIENT, CHILDID_SELF, props, ARRAYSIZE(props));
    }

    void AccName(HWND h, const wstring& text) { AccString(h, PROPID_ACC_NAME, text); }

    static void Fire(HWND h, bool click)
    {
        auto it = handlers.find(h);
        if (it == handlers.end()) return;
        std::vector<Fn> list = click ? it->second.click : it->second.change;   // a copy: a callback may add others
        for (Fn& f : list) f();
    }

    void OnClick(HWND h, Fn f) { handlers[h].click.push_back(f); }
    void OnChange(HWND h, Fn f) { handlers[h].change.push_back(f); }
    // the callbacks of a window and its children (before it is destroyed:
    // a later window may get the same handle)
    static void Forget(HWND h)
    {
        handlers.erase(h); foreColors.erase(h); backColors.erase(h); layouts.erase(h);
        minSizes.erase(h); closers.erase(h); destroyers.erase(h); buttonKinds.erase(h);
        listDouble.erase(h); listExtra.erase(h); keyHandlers.erase(h);
        for (auto it = timers.begin(); it != timers.end();) it = it->first.first == h ? timers.erase(it) : std::next(it);
        if (hovered == h) hovered = nullptr;
        AccClear(h);
    }

    static void ForgetTree(HWND top)
    {
        EnumChildWindows(top, [](HWND c, LPARAM) -> BOOL { Forget(c); return TRUE; }, 0);
        Forget(top);
    }

    COLORREF BackOf(HWND h)
    {
        for (HWND w = h; w; w = GetParent(w))
        {
            auto it = backColors.find(w);
            if (it != backColors.end()) return it->second;
        }
        return color::Back;
    }

    static wstring ClassOf(HWND h)
    {
        wchar_t c[64] = { 0 };
        GetClassNameW(h, c, 64);
        return c;
    }

    static HFONT FontOf(HWND h)
    {
        HFONT f = (HFONT)SendMessageW(h, WM_GETFONT, 0, 0);
        return f ? f : FontUI;
    }

    // ---------- owner-drawn buttons ----------

    static void DrawButton(const DRAWITEMSTRUCT* d)
    {
        HWND h = d->hwndItem;
        auto k = buttonKinds.find(h);
        int kind = k == buttonKinds.end() ? 0 : k->second;
        bool enabled = !(d->itemState & ODS_DISABLED), down = (d->itemState & ODS_SELECTED) != 0, hover = hovered == h;
        COLORREF fill, border, fore;
        if (!enabled) { fill = kind ? color::Button : color::Panel; border = color::Line; fore = color::Dim; }
        else if (kind)
        {
            COLORREF base = kind == 2 ? color::Danger : color::Accent;
            // hover / pressed away from the label color: lighter under the dark
            // label of the dark theme, darker under the white one of the light theme
            auto shade = [base](float a) { return DarkMode ? Lighter(base, a) : Darker(base, a); };
            fill = down ? shade(0.3f) : hover ? shade(0.15f) : base;
            border = base;
            fore = kind == 2 ? color::DangerText : color::AccentText;
        }
        else
        {
            fill = down ? color::Border : hover ? color::ButtonHover : color::Button;
            border = (d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT) ? color::Dim : color::Border;
            fore = color::Text;
        }
        RECT r = d->rcItem;
        FillRect(d->hDC, &r, Brush(fill));
        FrameRect(d->hDC, &r, Brush(border));
        // the focus of a filled button: a ring inside it in the label color
        // (its border stays the fill color)
        if (enabled && kind && (d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT))
        {
            RECT f = r;
            InflateRect(&f, -S(2), -S(2));
            FrameRect(d->hDC, &f, Brush(fore));
        }
        wchar_t text[256] = { 0 };
        GetWindowTextW(h, text, 256);
        SetBkMode(d->hDC, TRANSPARENT);
        SetTextColor(d->hDC, fore);
        HGDIOBJ old = SelectObject(d->hDC, FontOf(h));
        InflateRect(&r, -S(4), 0);
        DrawTextW(d->hDC, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(d->hDC, old);
    }

    static void TrackHover(HWND h, UINT m)
    {
        if (m == WM_MOUSEMOVE && hovered != h)
        {
            HWND before = hovered;
            hovered = h;
            TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 };
            TrackMouseEvent(&t);
            InvalidateRect(h, nullptr, FALSE);
            if (before && IsWindow(before)) InvalidateRect(before, nullptr, FALSE);
        }
        else if (m == WM_MOUSELEAVE && hovered == h)
        {
            hovered = nullptr;
            InvalidateRect(h, nullptr, FALSE);
        }
    }

    static LRESULT CALLBACK ButtonSub(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR)
    {
        if (m == WM_MOUSEMOVE || m == WM_MOUSELEAVE) TrackHover(h, m);
        return DefSubclassProc(h, m, wp, lp);
    }

    // ---------- edits: a 1 px frame in the border color ----------

    static LRESULT CALLBACK EditSub(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR)
    {
        if (m == WM_NCPAINT)
        {
            LRESULT r = DefSubclassProc(h, m, wp, lp);
            HDC dc = GetWindowDC(h);
            RECT rc;
            GetWindowRect(h, &rc);
            OffsetRect(&rc, -rc.left, -rc.top);
            FrameRect(dc, &rc, Brush(GetFocus() == h ? color::Dim : color::Border));
            ReleaseDC(h, dc);
            return r;
        }
        if (m == WM_SETFOCUS || m == WM_KILLFOCUS)
        {
            LRESULT r = DefSubclassProc(h, m, wp, lp);
            SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
            return r;
        }
        return DefSubclassProc(h, m, wp, lp);
    }

    // ---------- routing of the container windows ----------

    static bool Route(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT& r)
    {
        switch (msg)
        {
        case WM_COMMAND:
        {
            HWND c = (HWND)lp;
            if (!c)
            {
                // Enter / Esc (IsDialogMessage): IDOK / IDCANCEL to the window
                auto k = keyHandlers.find(hwnd);
                int id = LOWORD(wp);
                if (k == keyHandlers.end() || (id != IDOK && id != IDCANCEL)) return false;
                Fn f = id == IDOK ? k->second.first : k->second.second;
                if (f) f();
                r = 0;
                return true;
            }
            int code = HIWORD(wp);
            if (code == BN_CLICKED || code == BN_DOUBLECLICKED || code == STN_CLICKED) Fire(c, true);
            else if (code == EN_CHANGE || code == CBN_SELCHANGE || code == CBN_EDITCHANGE)
                Fire(c, false);
            r = 0;
            return true;
        }
        case WM_NOTIFY:
        {
            NMHDR* n = (NMHDR*)lp;
            auto it = handlers.find(n->hwndFrom);
            if (it != handlers.end() && it->second.notify) { r = it->second.notify(n); return true; }
            return false;
        }
        case WM_DRAWITEM:
        {
            const DRAWITEMSTRUCT* d = (const DRAWITEMSTRUCT*)lp;
            if (d->CtlType != ODT_BUTTON) return false;
            DrawButton(d);
            r = TRUE;
            return true;
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        {
            HDC dc = (HDC)wp;
            SetTextColor(dc, color::Text);
            SetBkColor(dc, color::Panel);
            r = (LRESULT)Brush(color::Panel);
            return true;
        }
        case WM_CTLCOLORSTATIC:
        {
            HDC dc = (HDC)wp;
            HWND c = (HWND)lp;
            wstring cls = ClassOf(c);
            bool field = _wcsicmp(cls.c_str(), L"Edit") == 0;
            COLORREF back = field ? color::Panel : BackOf(GetParent(c));
            COLORREF fore = color::Text;
            if (!IsWindowEnabled(c)) fore = color::Dim;
            else if (!field)
            {
                auto it = foreColors.find(c);
                if (it != foreColors.end()) fore = it->second;
            }
            SetTextColor(dc, fore);
            SetBkColor(dc, back);
            r = (LRESULT)Brush(back);
            return true;
        }
        case WM_CTLCOLORBTN:
            r = (LRESULT)Brush(BackOf(hwnd));
            return true;
        case WM_ERASEBKGND:
        {
            RECT rc;
            GetClientRect(hwnd, &rc);
            FillRect((HDC)wp, &rc, Brush(BackOf(hwnd)));
            r = 1;
            return true;
        }
        }
        return false;
    }

    static LRESULT CALLBACK WindowProc(HWND h, UINT m, WPARAM wp, LPARAM lp)
    {
        LRESULT r = 0;
        if (Route(h, m, wp, lp, r)) return r;
        switch (m)
        {
        case WM_SIZE:
        {
            auto it = layouts.find(h);
            if (it != layouts.end() && wp != SIZE_MINIMIZED)
            {
                auto f = it->second;
                f(LOWORD(lp), HIWORD(lp));
            }
            return 0;
        }
        case WM_PAINT:
        {
            PAINTSTRUCT ps;
            BeginPaint(h, &ps);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_GETMINMAXINFO:
        {
            auto it = minSizes.find(h);
            if (it != minSizes.end())
            {
                RECT rc = { 0, 0, S(it->second.cx), S(it->second.cy) };
                AdjustWindowRectEx(&rc, (DWORD)GetWindowLongPtrW(h, GWL_STYLE), FALSE, (DWORD)GetWindowLongPtrW(h, GWL_EXSTYLE));
                MINMAXINFO* mm = (MINMAXINFO*)lp;
                // a screen smaller than that (640 x 480 in a Windows PE): the screen
                MONITORINFO mi = { sizeof mi };
                GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
                mm->ptMinTrackSize.x = std::min(rc.right - rc.left, mi.rcWork.right - mi.rcWork.left);
                mm->ptMinTrackSize.y = std::min(rc.bottom - rc.top, mi.rcWork.bottom - mi.rcWork.top);
            }
            return 0;
        }
        case WM_CLOSE:
        {
            auto it = closers.find(h);
            if (it != closers.end())
            {
                auto f = it->second;
                if (!f()) return 0;
            }
            DestroyWindow(h);
            return 0;
        }
        case WM_DESTROY:
        {
            auto it = destroyers.find(h);
            if (it != destroyers.end())
            {
                Fn f = it->second;
                destroyers.erase(it);
                f();
            }
            return 0;
        }
        case WM_TIMER:
        {
            auto it = timers.find(std::make_pair(h, (UINT_PTR)wp));
            if (it != timers.end())
            {
                Fn f = it->second;
                f();
            }
            return 0;
        }
        }
        return DefWindowProcW(h, m, wp, lp);
    }

    // ---------- check boxes ----------

    struct CheckState
    {
        bool checked = false, down = false;
        HFONT font = nullptr;
    };

    static CheckState* StateOf(HWND h) { return (CheckState*)GetWindowLongPtrW(h, GWLP_USERDATA); }

    // role and state for screen readers: a plain window has neither (it reads
    // as "client"); set again at each change of check, focus or enabled
    static void AccCheckState(HWND h, bool tell)
    {
        CheckState* s = StateOf(h);
        if (!s) return;
        LONG st = STATE_SYSTEM_FOCUSABLE;
        if (s->checked) st |= STATE_SYSTEM_CHECKED;
        if (!IsWindowEnabled(h)) st |= STATE_SYSTEM_UNAVAILABLE;
        if (GetFocus() == h) st |= STATE_SYSTEM_FOCUSED;
        AccNumber(h, PROPID_ACC_ROLE, ROLE_SYSTEM_CHECKBUTTON);
        AccNumber(h, PROPID_ACC_STATE, st);
        if (tell) NotifyWinEvent(EVENT_OBJECT_STATECHANGE, h, OBJID_CLIENT, CHILDID_SELF);
    }

    static void UserToggle(HWND h)
    {
        CheckState* s = StateOf(h);
        if (!s || !IsWindowEnabled(h)) return;
        SetChecked(h, !s->checked);
        Fire(h, true);
    }

    static void PaintCheck(HWND h, HDC target)
    {
        CheckState* s = StateOf(h);
        RECT rc;
        GetClientRect(h, &rc);
        HDC dc = CreateCompatibleDC(target);
        HBITMAP bmp = CreateCompatibleBitmap(target, std::max(1L, rc.right), std::max(1L, rc.bottom));
        HGDIOBJ oldBmp = SelectObject(dc, bmp);
        FillRect(dc, &rc, Brush(BackOf(GetParent(h))));
        bool en = IsWindowEnabled(h) != 0, hover = hovered == h;
        int box = S(14), y = (rc.bottom - box) / 2;
        RECT b = { 0, y, box, y + box };
        // an unchecked box in Dim (7.18:1 dark, 5.52:1 light on Back; Border was 1.54 / 1.70)
        COLORREF edge = !en ? color::Line : (s->checked ? color::Accent : hover ? color::Text : color::Dim);
        FillRect(dc, &b, Brush(s->checked ? (en ? color::Accent : color::Dim) : color::Panel));
        FrameRect(dc, &b, Brush(edge));
        if (s->checked)
        {
            HPEN pen = CreatePen(PS_SOLID, std::max(2, S(2)), color::AccentText);
            HGDIOBJ op = SelectObject(dc, pen);
            POINT p[3] = { { b.left + S(3), b.top + box / 2 }, { b.left + S(6), b.bottom - S(4) }, { b.right - S(3), b.top + S(4) } };
            Polyline(dc, p, 3);
            SelectObject(dc, op);
            DeleteObject(pen);
        }
        wchar_t text[512] = { 0 };
        GetWindowTextW(h, text, 512);
        RECT tr = { box + S(6), 0, rc.right, rc.bottom };
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, en ? color::Text : color::Dim);
        HGDIOBJ of = SelectObject(dc, s->font ? s->font : FontUI);
        DrawTextW(dc, text, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        if (GetFocus() == h)
        {
            RECT fr = tr;
            DrawTextW(dc, text, -1, &fr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
            fr.top = (rc.bottom - (fr.bottom - fr.top)) / 2 - 1;
            fr.bottom = rc.bottom - fr.top;
            fr.left -= 2;
            fr.right = std::min(fr.right + 2, rc.right);
            FrameRect(dc, &fr, Brush(color::Dim));   // Border was 1.54:1 on Back: not seen
        }
        SelectObject(dc, of);
        BitBlt(target, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, oldBmp);
        DeleteObject(bmp);
        DeleteDC(dc);
    }

    static LRESULT CALLBACK CheckProc(HWND h, UINT m, WPARAM wp, LPARAM lp)
    {
        CheckState* s = StateOf(h);
        switch (m)
        {
        case WM_NCCREATE:
            SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)new CheckState());
            break;
        case WM_NCDESTROY:
            delete s;
            SetWindowLongPtrW(h, GWLP_USERDATA, 0);
            break;
        case WM_SETFONT:
            if (s) s->font = (HFONT)wp;
            if (lp) InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_GETFONT:
            return (LRESULT)(s ? s->font : nullptr);
        case WM_GETDLGCODE:
            return DLGC_BUTTON;
        case WM_KEYUP:
            if (wp == VK_SPACE) UserToggle(h);
            return 0;
        case WM_LBUTTONDOWN:
            SetFocus(h);
            SetCapture(h);
            if (s) s->down = true;
            return 0;
        case WM_LBUTTONUP:
            if (s && s->down)
            {
                s->down = false;
                ReleaseCapture();
                POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                RECT rc;
                GetClientRect(h, &rc);
                if (PtInRect(&rc, p)) UserToggle(h);
            }
            return 0;
        case WM_MOUSEMOVE:
        case WM_MOUSELEAVE:
            TrackHover(h, m);
            return 0;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_ENABLE:
            InvalidateRect(h, nullptr, FALSE);
            AccCheckState(h, m == WM_ENABLE);
            return 0;
        case WM_SETTEXT:
        {
            LRESULT r = DefWindowProcW(h, m, wp, lp);
            InvalidateRect(h, nullptr, FALSE);
            return r;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
        {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            PaintCheck(h, dc);
            EndPaint(h, &ps);
            return 0;
        }
        }
        return DefWindowProcW(h, m, wp, lp);
    }

    void SetChecked(HWND h, bool on)
    {
        CheckState* s = StateOf(h);
        if (!s || s->checked == on) return;
        s->checked = on;
        InvalidateRect(h, nullptr, FALSE);
        AccCheckState(h, true);
        Fire(h, false);
    }

    bool Checked(HWND h)
    {
        CheckState* s = StateOf(h);
        return s && s->checked;
    }

    // ---------- progress line ----------

    struct ProgressState
    {
        int phase = 0;
        bool marquee = false, still = false;   // still: animations of Windows off
    };

    static ProgressState* ProgressOf(HWND h) { return (ProgressState*)GetWindowLongPtrW(h, GWLP_USERDATA); }

    static LRESULT CALLBACK ProgressProc(HWND h, UINT m, WPARAM wp, LPARAM lp)
    {
        ProgressState* s = ProgressOf(h);
        switch (m)
        {
        case WM_NCCREATE:
            SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)new ProgressState());
            break;
        case WM_NCDESTROY:
            delete s;
            SetWindowLongPtrW(h, GWLP_USERDATA, 0);
            break;
        case WM_TIMER:
            s->phase = (s->phase + 1) % 120;
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
        {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT rc;
            GetClientRect(h, &rc);
            FillRect(dc, &rc, Brush(color::Line));
            RECT f = rc;
            if (s->marquee)
            {
                int w = std::max(S(40), (int)rc.right / 4);
                // without animations a block that stands in the middle
                f.left = s->still ? ((int)rc.right - w) / 2 : (int)((rc.right + w) * (s->phase / 120.0)) - w;
                f.right = f.left + w;
            }
            if (s->marquee) FillRect(dc, &f, Brush(color::Accent));
            EndPaint(h, &ps);
            return 0;
        }
        }
        return DefWindowProcW(h, m, wp, lp);
    }

    void ProgressMarquee(HWND p, bool on)
    {
        ProgressState* s = ProgressOf(p);
        if (s->marquee == on) return;
        s->marquee = on;
        // "Animation effects" of Windows off (Settings > Accessibility > Visual
        // effects): no moving bar; the text of the window tells it is working
        BOOL anim = TRUE;
        if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &anim, 0)) anim = TRUE;
        s->still = on && !anim;
        if (on && anim) ::SetTimer(p, 1, 30, nullptr); else ::KillTimer(p, 1);
        InvalidateRect(p, nullptr, FALSE);
    }

    // ---------- start ----------

    void Init(HINSTANCE inst)
    {
        Inst = inst;
        INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES };
        InitCommonControlsEx(&icc);
        HDC dc = GetDC(nullptr);
        Scale = GetDeviceCaps(dc, LOGPIXELSY) / 96.0f;
        ReleaseDC(nullptr, dc);

        WNDCLASSEXW wc = { sizeof wc };
        wc.hInstance = inst;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpfnWndProc = WindowProc;
        wc.lpszClassName = PanelClass;
        RegisterClassExW(&wc);
        wc.lpszClassName = TopClass;
        wc.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
        wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
        RegisterClassExW(&wc);
        wc.hIcon = wc.hIconSm = nullptr;
        wc.lpfnWndProc = CheckProc;
        wc.lpszClassName = CheckClass;
        RegisterClassExW(&wc);
        wc.lpfnWndProc = ProgressProc;
        wc.lpszClassName = ProgressClass;
        RegisterClassExW(&wc);
    }

    static int CALLBACK FontExists(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lp)
    {
        *(bool*)lp = true;
        return 0;
    }

    static HFONT MakeFont(const wstring& family, int points, bool bold)
    {
        LOGFONTW lf = {};
        lf.lfHeight = -MulDiv(points, (int)(96 * Scale + 0.5f), 72);
        lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;
        lf.lfCharSet = DEFAULT_CHARSET;
        lf.lfQuality = CLEARTYPE_QUALITY;
        wcsncpy_s(lf.lfFaceName, family.c_str(), _TRUNCATE);
        return CreateFontIndirectW(&lf);
    }

    void InitFonts(const wstring& family)
    {
        wstring f = family;
        LOGFONTW lf = {};
        lf.lfCharSet = DEFAULT_CHARSET;
        wcsncpy_s(lf.lfFaceName, f.c_str(), _TRUNCATE);
        bool found = false;
        HDC dc = GetDC(nullptr);
        EnumFontFamiliesExW(dc, &lf, FontExists, (LPARAM)&found, 0);
        ReleaseDC(nullptr, dc);
        if (!found) f = L"Segoe UI";             // not installed
        for (HFONT* p : { &FontUI, &FontBold, &FontMono }) if (*p) { DeleteObject(*p); *p = nullptr; }
        FontUI = MakeFont(f, 9, false);
        FontBold = MakeFont(f, 9, true);
        FontMono = MakeFont(L"Consolas", 9, false);
    }

    void DarkTitle(HWND top)
    {
        BOOL on = DarkMode ? TRUE : FALSE;
        // DWMWA_USE_IMMERSIVE_DARK_MODE: 20 (Windows 10 2004+), 19 before
        if (FAILED(DwmSetWindowAttribute(top, 20, &on, sizeof on))) DwmSetWindowAttribute(top, 19, &on, sizeof on);
    }

    int MessageLoop()
    {
        MSG msg = {};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0)
        {
            HWND top = GetAncestor(msg.hwnd, GA_ROOT);
            if (!(top && IsDialogMessageW(top, &msg)))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        return (int)msg.wParam;
    }

    // ---------- windows ----------

    HWND TopWindow(const wstring& title, int w, int h, HWND owner, DWORD style)
    {
        RECT rc = { 0, 0, S(w), S(h) };
        AdjustWindowRectEx(&rc, style, FALSE, WS_EX_CONTROLPARENT);
        HWND win = CreateWindowExW(WS_EX_CONTROLPARENT, TopClass, title.c_str(), style | WS_CLIPCHILDREN,
            CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top, owner, nullptr, Inst, nullptr);
        backColors[win] = color::Back;
        DarkTitle(win);
        FitToWorkArea(win);
        return win;
    }

    void FitToWorkArea(HWND top)
    {
        MONITORINFO mi = { sizeof mi };
        GetMonitorInfoW(MonitorFromWindow(top, MONITOR_DEFAULTTONEAREST), &mi);
        RECT work = mi.rcWork, wr;
        GetWindowRect(top, &wr);
        int w = std::min(wr.right - wr.left, work.right - work.left);
        int h = std::min(wr.bottom - wr.top, work.bottom - work.top);
        int x = std::max(work.left, std::min(wr.left, work.right - w));
        int y = std::max(work.top, std::min(wr.top, work.bottom - h));
        if (x != wr.left || y != wr.top || w != wr.right - wr.left || h != wr.bottom - wr.top)
            SetWindowPos(top, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    HWND Panel(HWND parent, COLORREF back)
    {
        HWND p = CreateWindowExW(WS_EX_CONTROLPARENT, PanelClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
            0, 0, 10, 10, parent, nullptr, Inst, nullptr);
        backColors[p] = back;
        return p;
    }

    void SetLayout(HWND panel, std::function<void(int, int)> f) { layouts[panel] = f; }
    void SetMinSize(HWND top, int w, int h) { minSizes[top] = SIZE{ w, h }; }
    void OnClose(HWND top, std::function<bool()> f) { closers[top] = f; }
    void OnDestroy(HWND top, Fn f) { destroyers[top] = f; }
    void SetTimer(HWND w, UINT_PTR id, UINT ms, Fn f) { timers[std::make_pair(w, id)] = f; ::SetTimer(w, id, ms, nullptr); }
    void KillTimer(HWND w, UINT_PTR id) { ::KillTimer(w, id); timers.erase(std::make_pair(w, id)); }
    void Relayout(HWND panel)
    {
        RECT rc;
        GetClientRect(panel, &rc);
        auto it = layouts.find(panel);
        if (it != layouts.end()) { auto f = it->second; f(rc.right, rc.bottom); }
    }

    // ---------- controls ----------

    static HWND Child(const wchar_t* cls, HWND parent, const wstring& text, DWORD style, DWORD ex = 0)
    {
        HWND h = CreateWindowExW(ex, cls, text.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, parent, nullptr, Inst, nullptr);
        SendMessageW(h, WM_SETFONT, (WPARAM)FontUI, FALSE);
        return h;
    }

    HWND Label(HWND parent, const wstring& text, HFONT font, COLORREF fore, DWORD style)
    {
        HWND h = Child(L"STATIC", parent, text, SS_NOPREFIX | (style ? style : SS_LEFT));
        if (font) SendMessageW(h, WM_SETFONT, (WPARAM)font, FALSE);
        foreColors[h] = fore;
        return h;
    }

    void SetColor(HWND label, COLORREF fore) { foreColors[label] = fore; InvalidateRect(label, nullptr, TRUE); }

    HWND Button(HWND parent, const wstring& text)
    {
        HWND h = Child(L"BUTTON", parent, text, WS_TABSTOP | BS_OWNERDRAW);
        SetWindowSubclass(h, ButtonSub, 1, 0);
        return h;
    }

    void Primary(HWND button, bool danger)
    {
        buttonKinds[button] = danger ? 2 : 1;
        SendMessageW(button, WM_SETFONT, (WPARAM)FontBold, TRUE);
    }

    HWND Edit(HWND parent, DWORD style)
    {
        HWND h = Child(L"EDIT", parent, L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL | style);
        // dark scroll bars; a single line edit keeps the classic look, so that
        // WM_CTLCOLORSTATIC colors it when disabled (the theme would draw it grey)
        SetWindowTheme(h, style & ES_MULTILINE ? ThemeApp(L"DarkMode_Explorer") : L"", style & ES_MULTILINE ? nullptr : L"");
        SetWindowSubclass(h, EditSub, 1, 0);
        return h;
    }

    HWND Combo(HWND parent)
    {
        HWND h = Child(L"COMBOBOX", parent, L"", WS_TABSTOP | WS_VSCROLL | CBS_AUTOHSCROLL | CBS_DROPDOWNLIST);
        SetWindowTheme(h, ThemeApp(L"DarkMode_CFD"), nullptr);
        return h;
    }

    HWND Check(HWND parent, const wstring& text)
    {
        HWND h = Child(CheckClass, parent, text, WS_TABSTOP);
        AccCheckState(h, false);
        return h;
    }

    // the list draws its rows itself; a selected row gets the accent tone
    // (also without focus), a bold row the bold font
    static LRESULT ListDraw(HWND list, NMLVCUSTOMDRAW* cd)
    {
        int row = (int)cd->nmcd.dwItemSpec;
        switch (cd->nmcd.dwDrawStage)
        {
        case CDDS_PREPAINT:
            return CDRF_NOTIFYITEMDRAW;
        case CDDS_ITEMPREPAINT:
            // a selected row is drawn cell by cell below (the theme would draw it blue),
            // its marks after it (CDDS_ITEMPOSTPAINT)
            if (ListView_GetItemState(list, row, LVIS_SELECTED)) return CDRF_NOTIFYSUBITEMDRAW | CDRF_NOTIFYPOSTPAINT;
            cd->clrTextBk = color::Panel;
            cd->clrText = color::Text;
            return CDRF_DODEFAULT;
        case CDDS_ITEMPREPAINT | CDDS_SUBITEM:
        {
            int col = cd->iSubItem;
            RECT r;
            ListView_GetSubItemRect(list, row, col, col == 0 ? LVIR_LABEL : LVIR_BOUNDS, &r);
            if (col == 0)
            {
                // the first column: from the left edge of the row
                RECT whole;
                ListView_GetItemRect(list, row, &whole, LVIR_BOUNDS);
                r.left = whole.left;
            }
            HDC dc = cd->nmcd.hdc;
            FillRect(dc, &r, Brush(color::Selected));
            if (col == 0)
            {
                LVITEMW it = {};
                it.mask = LVIF_IMAGE;
                it.iItem = row;
                HIMAGELIST il = ListView_GetImageList(list, LVSIL_SMALL);
                if (il && ListView_GetItem(list, &it) && it.iImage >= 0)
                {
                    int cx = 16, cy = 16;
                    ImageList_GetIconSize(il, &cx, &cy);
                    ImageList_Draw(il, it.iImage, dc, r.left + S(4), r.top + (r.bottom - r.top - cy) / 2, ILD_TRANSPARENT);
                    r.left += S(4) + cx;
                }
            }
            wchar_t text[512] = { 0 };
            ListView_GetItemText(list, row, col, text, 512);
            LVCOLUMNW c = {};
            c.mask = LVCF_FMT;
            ListView_GetColumn(list, col, &c);
            RECT t = { r.left + S(6), r.top, r.right - S(6), r.bottom };
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, color::Strong);
            HGDIOBJ o = SelectObject(dc, FontUI);
            DrawTextW(dc, text, -1, &t, DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX
                | ((c.fmt & LVCFMT_JUSTIFYMASK) == LVCFMT_RIGHT ? DT_RIGHT : DT_LEFT));
            SelectObject(dc, o);
            return CDRF_SKIPDEFAULT;
        }
        case CDDS_ITEMPOSTPAINT:
        {
            // the selected row is not told by its tone alone (Selected on Panel is
            // only 1.30:1): a bar in the accent color at its leading edge, and a
            // frame around it while the list has the focus (no other focus mark:
            // UISF_HIDEFOCUS)
            if (!ListView_GetItemState(list, row, LVIS_SELECTED)) return CDRF_DODEFAULT;
            RECT whole;
            ListView_GetItemRect(list, row, &whole, LVIR_BOUNDS);
            HDC dc = cd->nmcd.hdc;
            RECT bar = whole;
            bar.right = bar.left + S(3);
            FillRect(dc, &bar, Brush(color::Accent));
            if (GetFocus() == list) FrameRect(dc, &whole, Brush(color::Dim));
            return CDRF_DODEFAULT;
        }
        }
        return CDRF_DODEFAULT;
    }

    // the header of a list: drawn here (the dark theme leaves its text dark);
    // its WM_DRAWITEM goes to the list, its parent
    static LRESULT CALLBACK ListSub(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR)
    {
        if (m == WM_SETFOCUS || m == WM_KILLFOCUS)
        {
            // the focus frame of the selected row (ListDraw) comes and goes
            LRESULT r = DefSubclassProc(h, m, wp, lp);
            InvalidateRect(h, nullptr, FALSE);
            return r;
        }
        if (m == WM_DRAWITEM)
        {
            const DRAWITEMSTRUCT* d = (const DRAWITEMSTRUCT*)lp;
            if (d->CtlType != ODT_HEADER) return DefSubclassProc(h, m, wp, lp);
            RECT r = d->rcItem;
            FillRect(d->hDC, &r, Brush(color::Button));
            RECT sep = { r.right - 1, r.top + S(4), r.right, r.bottom - S(4) };
            FillRect(d->hDC, &sep, Brush(color::Border));
            RECT line = { r.left, r.bottom - 1, r.right, r.bottom };
            FillRect(d->hDC, &line, Brush(color::Border));
            wchar_t text[256] = { 0 };
            HDITEMW it = {};
            it.mask = HDI_TEXT | HDI_FORMAT;
            it.pszText = text;
            it.cchTextMax = 256;
            Header_GetItem(d->hwndItem, d->itemID, &it);
            RECT t = { r.left + S(6), r.top, r.right - S(6), r.bottom };
            SetBkMode(d->hDC, TRANSPARENT);
            SetTextColor(d->hDC, color::Dim);
            HGDIOBJ o = SelectObject(d->hDC, FontUI);
            DrawTextW(d->hDC, text, -1, &t, DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX
                | ((it.fmt & HDF_JUSTIFYMASK) == HDF_RIGHT ? DT_RIGHT : DT_LEFT));
            SelectObject(d->hDC, o);
            return TRUE;
        }
        if (m == WM_NOTIFY)
        {
            // the empty part right of the last column
            NMHDR* n = (NMHDR*)lp;
            if (n->code == NM_CUSTOMDRAW && n->hwndFrom == ListView_GetHeader(h))
            {
                NMCUSTOMDRAW* cd = (NMCUSTOMDRAW*)lp;
                if (cd->dwDrawStage == CDDS_PREPAINT)
                {
                    RECT rc;
                    GetClientRect(n->hwndFrom, &rc);
                    FillRect(cd->hdc, &rc, Brush(color::Button));
                    return CDRF_DODEFAULT;
                }
            }
        }
        return DefSubclassProc(h, m, wp, lp);
    }

    void OnListNotify(HWND list, std::function<bool(NMHDR*, LRESULT&)> f) { listExtra[list] = f; }

    HWND List(HWND parent, const std::vector<std::pair<wstring, int>>& columns, DWORD style)
    {
        HWND h = Child(WC_LISTVIEWW, parent, L"", WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS | style);
        ListView_SetExtendedListViewStyle(h, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        SetWindowTheme(h, ThemeApp(L"DarkMode_Explorer"), nullptr);
        HWND header = ListView_GetHeader(h);
        if (header) SetWindowTheme(header, ThemeApp(L"DarkMode_ItemsView"), nullptr);
        ListView_SetBkColor(h, color::Panel);
        ListView_SetTextBkColor(h, color::Panel);
        ListView_SetTextColor(h, color::Text);
        for (size_t i = 0; i < columns.size(); i++)
        {
            LVCOLUMNW c = {};
            c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
            c.fmt = columns[i].second < 0 ? LVCFMT_RIGHT : LVCFMT_LEFT;
            c.cx = S(columns[i].second < 0 ? -columns[i].second : columns[i].second);
            c.pszText = (LPWSTR)columns[i].first.c_str();
            ListView_InsertColumn(h, (int)i, &c);
            if (header)
            {
                HDITEMW hi = {};
                hi.mask = HDI_FORMAT;
                Header_GetItem(header, (int)i, &hi);
                hi.fmt |= HDF_OWNERDRAW;
                Header_SetItem(header, (int)i, &hi);
            }
        }
        SetWindowSubclass(h, ListSub, 1, 0);
        // no dotted focus frame around the selected row
        SendMessageW(h, WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0);
        handlers[h].notify = [h](NMHDR* n) -> LRESULT
        {
            if (n->code == NM_CUSTOMDRAW) return ListDraw(h, (NMLVCUSTOMDRAW*)n);
            auto x = listExtra.find(h);
            if (x != listExtra.end())
            {
                LRESULT r = 0;
                auto f = x->second;
                if (f(n, r)) return r;
            }
            // an owner data list tells a range of selected rows at once
            if (n->code == LVN_ODSTATECHANGED) Fire(h, false);
            if (n->code == LVN_ITEMCHANGED)
            {
                NMLISTVIEW* lv = (NMLISTVIEW*)n;
                if ((lv->uChanged & LVIF_STATE) && ((lv->uOldState ^ lv->uNewState) & LVIS_SELECTED)) Fire(h, false);
            }
            if (n->code == NM_DBLCLK)
            {
                auto it = listDouble.find(h);
                if (it != listDouble.end()) { Fn f = it->second; f(); }
            }
            return 0;
        };
        return h;
    }

    int ListAdd(HWND list, const std::vector<wstring>& cells)
    {
        LVITEMW it = {};
        it.mask = LVIF_TEXT;
        it.iItem = ListView_GetItemCount(list);
        it.pszText = (LPWSTR)(cells.empty() ? L"" : cells[0].c_str());
        int row = ListView_InsertItem(list, &it);
        for (size_t i = 1; i < cells.size(); i++) ListView_SetItemText(list, row, (int)i, (LPWSTR)cells[i].c_str());
        return row;
    }

    void ListClear(HWND list)
    {
        ListView_DeleteAllItems(list);
    }

    int ListSelected(HWND list) { return ListView_GetNextItem(list, -1, LVNI_SELECTED); }

    void ListSelect(HWND list, int index)
    {
        ListView_SetItemState(list, index, LVIS_SELECTED, LVIS_SELECTED);
        ListView_EnsureVisible(list, index, FALSE);
    }

    void OnListDoubleClick(HWND list, Fn f) { listDouble[list] = f; }

    HWND Progress(HWND parent)
    {
        return CreateWindowExW(0, ProgressClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, parent, nullptr, Inst, nullptr);
    }

    void Tooltip(HWND control, const wstring& text)
    {
        HWND tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, GetAncestor(control, GA_ROOT), nullptr, Inst, nullptr);
        TOOLINFOW ti = { sizeof ti };
        ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        ti.hwnd = GetParent(control);
        ti.uId = (UINT_PTR)control;
        ti.lpszText = (LPWSTR)text.c_str();
        SendMessageW(tip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
        SendMessageW(tip, TTM_SETMAXTIPWIDTH, 0, S(520));
        // a tooltip shows only under the mouse: the same text is the description
        // a screen reader reads when the control gets the focus
        AccString(control, PROPID_ACC_DESCRIPTION, text);
        SendMessageW(tip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 30000);
    }

    wstring GetText(HWND h)
    {
        int n = GetWindowTextLengthW(h);
        wstring s((size_t)n + 1, L'\0');
        n = GetWindowTextW(h, &s[0], n + 1);
        s.resize(n);
        return s;
    }

    void SetText(HWND h, const wstring& text)
    {
        if (GetText(h) == text) return;
        SetWindowTextW(h, text.c_str());
        if (ClassOf(h) == L"Static") InvalidateRect(h, nullptr, TRUE);
    }

    void Enable(HWND h, bool on)
    {
        if ((IsWindowEnabled(h) != 0) == on) return;
        EnableWindow(h, on);
        if (!on && hovered == h) hovered = nullptr;
    }

    void Show(HWND h, bool on)
    {
        ShowWindow(h, on ? SW_SHOWNA : SW_HIDE);
    }

    int ComboIndex(HWND h) { return (int)SendMessageW(h, CB_GETCURSEL, 0, 0); }

    void ComboSelect(HWND h, int index)
    {
        if (ComboIndex(h) == index) return;
        SendMessageW(h, CB_SETCURSEL, (WPARAM)index, 0);
        Fire(h, false);
    }

    int ComboAdd(HWND h, const wstring& text) { return (int)SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)text.c_str()); }

    void ComboClear(HWND h)
    {
        bool had = ComboIndex(h) >= 0;
        SendMessageW(h, CB_RESETCONTENT, 0, 0);
        if (had) Fire(h, false);
    }

    int TextWidth(HFONT font, const wstring& text)
    {
        HDC dc = GetDC(nullptr);
        HGDIOBJ o = SelectObject(dc, font ? font : FontUI);
        RECT r = { 0, 0, 0, 0 };
        DrawTextW(dc, text.c_str(), (int)text.size(), &r, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, o);
        ReleaseDC(nullptr, dc);
        return r.right;
    }

    int CheckWidth(HWND check) { return S(14) + S(6) + TextWidth(FontOf(check), GetText(check)) + S(4); }

    void Move(HWND h, int x, int y, int w, int hgt)
    {
        // a combo box: the height of its list
        if (ClassOf(h) == L"ComboBox") hgt = S(300);
        MoveWindow(h, x, y, std::max(0, w), std::max(0, hgt), TRUE);
    }

    // ---------- messages and dialogs ----------

    static HWND ActiveOwner()
    {
        HWND a = GetActiveWindow();
        return a && IsWindowEnabled(a) ? a : Main;
    }

    // without a window (the boot-once of the right-click menu): to the front
    static UINT Front(HWND owner) { return owner ? 0 : MB_SETFOREGROUND | MB_TOPMOST; }

    void Info(const wstring& text, UINT icon) { HWND o = ActiveOwner(); MessageBoxW(o, text.c_str(), L"BootHop", MB_OK | icon | Front(o)); }

    bool YesNo(const wstring& text, UINT icon)
    {
        HWND o = ActiveOwner();
        return MessageBoxW(o, text.c_str(), L"BootHop", MB_YESNO | icon | Front(o)) == IDYES;
    }

    // without a window: to the front, as MB_SETFOREGROUND | MB_TOPMOST does
    static HRESULT CALLBACK ConfirmProc(HWND h, UINT n, WPARAM, LPARAM, LONG_PTR front)
    {
        if (n == TDN_CREATED && front)
        {
            SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            SetForegroundWindow(h);
        }
        return S_OK;
    }

    bool Confirm(const wstring& text, UINT icon, const wstring& yes, const wstring& no, const wstring& hideText, bool* hide)
    {
        HWND o = ActiveOwner();
        TASKDIALOG_BUTTON b[2] = { { 100, yes.c_str() }, { 101, no.c_str() } };
        TASKDIALOGCONFIG c = { sizeof c };
        c.hwndParent = o;
        c.hInstance = Inst;
        // TDF_SIZE_TO_CONTENT: as wide as the longest line, so a long path is
        // shown whole (a narrow task dialog cuts it in the middle with "...")
        c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW | TDF_SIZE_TO_CONTENT;
        c.pszWindowTitle = L"BootHop";
        c.pszMainIcon = icon == MB_ICONWARNING ? TD_WARNING_ICON : icon == MB_ICONERROR ? TD_ERROR_ICON
            : icon == MB_ICONINFORMATION ? TD_INFORMATION_ICON : nullptr;
        c.pszContent = text.c_str();
        c.cButtons = 2;
        c.pButtons = b;
        c.nDefaultButton = 100;
        c.pfCallback = ConfirmProc;
        c.lpCallbackData = o ? 0 : 1;
        if (hide) c.pszVerificationText = hideText.c_str();
        int pressed = 0;
        BOOL ticked = FALSE;
        HRESULT hr = TaskDialogIndirect(&c, &pressed, nullptr, &ticked);
        if (hide) *hide = SUCCEEDED(hr) && ticked;
        if (FAILED(hr)) return YesNo(text, icon);
        return pressed == 100;   // Esc / the close box: IDCANCEL
    }

    void OnKeys(HWND top, Fn ok, Fn cancel) { keyHandlers[top] = std::make_pair(ok, cancel); }

    void EndModal(HWND dlg, int result) { modalResults[dlg] = result; }

    HWND Dialog(const wstring& title, int w, int h)
    {
        HWND d = TopWindow(title, w, h, Main, WS_POPUP | WS_CAPTION | WS_SYSMENU);
        RECT o, me;
        // no main window: in the middle of the screen
        if (!Main || !GetWindowRect(Main, &o)) SystemParametersInfoW(SPI_GETWORKAREA, 0, &o, 0);
        GetWindowRect(d, &me);
        SetWindowPos(d, nullptr, o.left + ((o.right - o.left) - (me.right - me.left)) / 2,
            o.top + ((o.bottom - o.top) - (me.bottom - me.top)) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
        OnClose(d, [d] { EndModal(d, 0); return false; });
        return d;
    }

    int RunModal(HWND dlg)
    {
        HWND owner = GetWindow(dlg, GW_OWNER);
        modalResults.erase(dlg);
        if (owner) EnableWindow(owner, FALSE);
        FitToWorkArea(dlg);
        ShowWindow(dlg, SW_SHOW);
        SetForegroundWindow(dlg);
        MSG msg = {};
        bool quit = false;
        while (modalResults.find(dlg) == modalResults.end())
        {
            if (GetMessageW(&msg, nullptr, 0, 0) <= 0) { quit = true; break; }
            if (IsDialogMessageW(dlg, &msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        int result = quit ? 0 : modalResults[dlg];
        modalResults.erase(dlg);
        if (owner) EnableWindow(owner, TRUE);
        ForgetTree(dlg);
        DestroyWindow(dlg);
        if (owner) SetActiveWindow(owner);
        if (quit) PostQuitMessage((int)msg.wParam);
        return result;
    }

    // (the file dialogs are in filedlg.cpp)
}
