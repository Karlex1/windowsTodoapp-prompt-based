/*
 * TodoWidget - Native Windows 11-style To-Do Widget
 * Built with pure Win32 API + GDI+
 * Zero runtime dependencies | ~1MB executable | Instant startup
 *
 * Compile (MinGW):  see build.bat
 * Compile (MSVC):   see build_msvc.bat
 */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <windowsx.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <dwmapi.h>

#include <string>
#include <vector>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <ctime>
#include <functional>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(linker, "/subsystem:windows")

using namespace Gdiplus;

// ─── Constants ───────────────────────────────────────────────────────────────

#define WND_CLASS_NAME   L"TodoWidgetWnd"
#define APP_TITLE        L"To-Do Widget"
#define TRAY_ICON_ID     1
#define WM_TRAYICON      (WM_USER + 1)
#define TIMER_ANIM       100
#define TIMER_CLOCK      101
#define ANIM_FPS         60

// Widget dimensions
constexpr int W  = 340;
constexpr int H  = 520;
constexpr int R  = 16;   // corner radius

// Colors (ARGB)
constexpr DWORD C_BG         = 0xCC0D1421;   // dark navy, 80% opaque
constexpr DWORD C_SURFACE    = 0x18FFFFFF;
constexpr DWORD C_SURF_HOV   = 0x22FFFFFF;
constexpr DWORD C_BORDER     = 0x18FFFFFF;
constexpr DWORD C_BORDER_S   = 0x30FFFFFF;
constexpr DWORD C_TEXT_PRI   = 0xF2FFFFFF;
constexpr DWORD C_TEXT_SEC   = 0x88FFFFFF;
constexpr DWORD C_TEXT_MUT   = 0x44FFFFFF;
constexpr DWORD C_TEXT_DONE  = 0x40FFFFFF;
constexpr DWORD C_ACCENT     = 0xFF4FC3F7;
constexpr DWORD C_ACCENT_DIM = 0x224FC3F7;
constexpr DWORD C_RED        = 0xFFFF6B6B;
constexpr DWORD C_YELLOW     = 0xFFFFD43B;
constexpr DWORD C_GREEN      = 0xFF69DB7C;

// ─── Data Structures ─────────────────────────────────────────────────────────

enum class Priority { Low = 0, Mid = 1, High = 2 };
enum class Filter   { All = 0, Active = 1, Done = 2 };

struct TodoItem {
    int      id;
    std::wstring text;
    bool     done;
    Priority priority;
};

// ─── App State ───────────────────────────────────────────────────────────────

struct AppState {
    std::vector<TodoItem> todos;
    Filter filter       = Filter::All;
    Priority newPrio    = Priority::Low;
    int nextId          = 1;
    int scrollY         = 0;
    int hoverItem       = -1;   // id of hovered todo
    int hoverDeleteId   = -1;
    bool inputFocus     = false;
    std::wstring inputText;
    int caretPos        = 0;
    bool caretVisible   = true;

    // Animation
    float checkAnim[1024] = {};   // per-id progress 0..1 (indexed by id%1024)
    float deleteAnim[1024]= {};
    float addAnim        = 0.f;

    // Drag
    bool  dragging       = false;
    POINT dragOffset     = {};

    // Layout cache
    struct ItemRect { int id; RECT r; RECT delBtn; };
    std::vector<ItemRect> itemRects;
    RECT addInputRect    = {};
    RECT tabRects[3]     = {};
    RECT prioRects[3]    = {};
    RECT clearRect       = {};
};

static AppState g_state;
static HWND     g_hwnd  = nullptr;
static ULONG_PTR g_gdiToken = 0;
static NOTIFYICONDATA g_nid = {};

// ─── Helpers ─────────────────────────────────────────────────────────────────

static Color ArgbToColor(DWORD argb) {
    return Color((argb >> 24) & 0xFF,
                 (argb >> 16) & 0xFF,
                 (argb >>  8) & 0xFF,
                  argb        & 0xFF);
}

static std::wstring GetDataPath() {
    wchar_t path[MAX_PATH];
    SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, path);
    return std::wstring(path) + L"\\TodoWidget\\todos.dat";
}

static void EnsureDir(const std::wstring& path) {
    std::wstring dir = path.substr(0, path.rfind(L'\\'));
    CreateDirectoryW(dir.c_str(), nullptr);
}

static void SaveTodos() {
    std::wstring path = GetDataPath();
    EnsureDir(path);
    std::wofstream f(path);
    if (!f) return;
    f << g_state.nextId << L"\n";
    for (auto& t : g_state.todos) {
        f << t.id << L"|" << (int)t.done << L"|" << (int)t.priority << L"|" << t.text << L"\n";
    }
}

static void LoadTodos() {
    std::wifstream f(GetDataPath());
    if (!f) {
        // Default sample todos
        g_state.todos = {
            { g_state.nextId++, L"Review quarterly report",   false, Priority::High },
            { g_state.nextId++, L"Team standup at 10am",      true,  Priority::Mid  },
            { g_state.nextId++, L"Push feature branch",       false, Priority::Mid  },
            { g_state.nextId++, L"Buy groceries",             false, Priority::Low  },
        };
        return;
    }
    f >> g_state.nextId;
    std::wstring line;
    std::getline(f, line); // consume newline
    while (std::getline(f, line)) {
        if (line.empty()) continue;
        size_t p1 = line.find(L'|');
        size_t p2 = line.find(L'|', p1+1);
        size_t p3 = line.find(L'|', p2+1);
        if (p3 == std::wstring::npos) continue;
        TodoItem t;
        t.id       = std::stoi(line.substr(0, p1));
        t.done     = std::stoi(line.substr(p1+1, p2-p1-1)) != 0;
        t.priority = (Priority)std::stoi(line.substr(p2+1, p3-p2-1));
        t.text     = line.substr(p3+1);
        g_state.todos.push_back(t);
    }
}

static std::wstring GetTodayStr() {
    wchar_t buf[64];
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t day[32], mon[16];
    GetDateFormatW(LOCALE_USER_DEFAULT, 0, &st, L"dddd", day, 32);
    GetDateFormatW(LOCALE_USER_DEFAULT, 0, &st, L"MMM d", mon, 16);
    wsprintfW(buf, L"%s, %s", day, mon);
    return buf;
}

static DWORD PrioColor(Priority p) {
    switch(p) {
        case Priority::High: return C_RED;
        case Priority::Mid:  return C_YELLOW;
        default:             return C_GREEN;
    }
}

// ─── GDI+ Drawing Utilities ──────────────────────────────────────────────────

static void DrawRoundRect(Graphics& g, Brush& b, float x, float y, float w, float h, float r) {
    GraphicsPath path;
    path.AddArc(x,       y,       r*2, r*2, 180, 90);
    path.AddArc(x+w-r*2, y,       r*2, r*2, 270, 90);
    path.AddArc(x+w-r*2, y+h-r*2, r*2, r*2,   0, 90);
    path.AddArc(x,       y+h-r*2, r*2, r*2,  90, 90);
    path.CloseFigure();
    g.FillPath(&b, &path);
}

static void StrokeRoundRect(Graphics& g, Pen& p, float x, float y, float w, float h, float r) {
    GraphicsPath path;
    path.AddArc(x,       y,       r*2, r*2, 180, 90);
    path.AddArc(x+w-r*2, y,       r*2, r*2, 270, 90);
    path.AddArc(x+w-r*2, y+h-r*2, r*2, r*2,   0, 90);
    path.AddArc(x,       y+h-r*2, r*2, r*2,  90, 90);
    path.CloseFigure();
    g.DrawPath(&p, &path);
}

static void DrawText_(Graphics& g, const std::wstring& text, Font& font,
                      float x, float y, float w, float h,
                      DWORD color, StringAlignment ha = StringAlignmentNear,
                      StringAlignment va = StringAlignmentCenter) {
    SolidBrush br(ArgbToColor(color));
    StringFormat sf;
    sf.SetAlignment(ha);
    sf.SetLineAlignment(va);
    sf.SetTrimming(StringTrimmingEllipsisCharacter);
    sf.SetFormatFlags(StringFormatFlagsNoWrap);
    RectF r(x, y, w, h);
    g.DrawString(text.c_str(), -1, &font, r, &sf, &br);
}

static float Lerp(float a, float b, float t) { return a + (b - a) * t; }

// ─── Main Render ─────────────────────────────────────────────────────────────

static void Render(HDC hdc) {
    int cw = W, ch = H;

    // Create offscreen bitmap
    Bitmap bmp(cw, ch, PixelFormat32bppARGB);
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

    // ── Background (frosted glass effect via layered window) ──
    {
        // Outer glow
        for (int i = 4; i >= 0; i--) {
            int a = 8 - i*1;
            SolidBrush glow(Color(a, 79, 195, 247));
            DrawRoundRect(g, glow, (float)i*1.5f, (float)i*1.5f,
                          cw - i*3.f, ch - i*3.f, R + i);
        }
        // Main bg
        SolidBrush bg(ArgbToColor(C_BG));
        DrawRoundRect(g, bg, 0, 0, (float)cw, (float)ch, (float)R);

        // Subtle gradient overlay
        LinearGradientBrush grad(PointF(0,0), PointF(0,(float)ch),
            Color(20, 255,255,255), Color(0, 255,255,255));
        DrawRoundRect(g, grad, 0, 0, (float)cw, (float)ch, (float)R);

        // Border
        Pen borderPen(ArgbToColor(C_BORDER_S), 1.f);
        StrokeRoundRect(g, borderPen, 0.5f, 0.5f, cw-1.f, ch-1.f, (float)R);

        // Top highlight
        Pen hiPen(Color(40, 255,255,255), 1.f);
        g.DrawLine(&hiPen, (float)R, 1.f, cw-(float)R, 1.f);
    }

    // ── Fonts ──
    FontFamily ff(L"Segoe UI Variable Display");
    FontFamily ffFallback(L"Segoe UI");
    bool hasVar = (ff.GetLastStatus() == Ok);
    FontFamily& fam = hasVar ? ff : ffFallback;

    Font fntLabel (&fam, 8.5f,  FontStyleRegular, UnitPoint);
    Font fntTitle (&fam, 20.f,  FontStyleBold,    UnitPoint);
    Font fntDate  (&fam, 9.5f,  FontStyleRegular, UnitPoint);
    Font fntTab   (&fam, 9.f,   FontStyleRegular, UnitPoint);
    Font fntTask  (&fam, 11.f,  FontStyleRegular, UnitPoint);
    Font fntSmall (&fam, 8.5f,  FontStyleRegular, UnitPoint);
    Font fntInput (&fam, 11.f,  FontStyleRegular, UnitPoint);
    Font fntCheck (&fam, 9.f,   FontStyleBold,    UnitPoint);

    float cx = 20.f;
    float cy = 20.f;

    // ── Header ──
    {
        DrawText_(g, L"MY TASKS", fntLabel, cx, cy, 200, 16, C_ACCENT,
                  StringAlignmentNear, StringAlignmentNear);
        DrawText_(g, L"To-Do", fntTitle, cx, cy + 16, 220, 30, C_TEXT_PRI,
                  StringAlignmentNear, StringAlignmentNear);
        DrawText_(g, GetTodayStr().c_str(), fntDate, cx, cy + 46, 220, 18,
                  C_TEXT_MUT, StringAlignmentNear, StringAlignmentNear);

        // Progress ring (top-right)
        float rx = cw - 20.f - 50.f, ry = cy;
        float rw = 50.f, rh = 50.f;
        float cx2 = rx + rw/2, cy2 = ry + rh/2, rad = 20.f;

        int total = (int)g_state.todos.size();
        int done  = (int)std::count_if(g_state.todos.begin(), g_state.todos.end(),
                                       [](const TodoItem& t){ return t.done; });
        float pct = total > 0 ? (float)done / total : 0.f;

        // Ring bg
        Pen ringBg(Color(20, 255,255,255), 3.f);
        ringBg.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
        g.DrawEllipse(&ringBg, cx2-rad, cy2-rad, rad*2, rad*2);

        // Ring fill
        if (pct > 0.001f) {
            Pen ringFill(ArgbToColor(C_ACCENT), 3.f);
            ringFill.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
            GraphicsPath arc;
            arc.AddArc(cx2-rad, cy2-rad, rad*2, rad*2, -90.f, pct * 360.f);
            g.DrawPath(&ringFill, &arc);
        }

        // Ring label
        wchar_t numBuf[8];
        wsprintfW(numBuf, L"%d", done);
        DrawText_(g, numBuf,  fntCheck, rx, ry,     rw, rh/2+8, C_TEXT_PRI,
                  StringAlignmentCenter, StringAlignmentFar);
        DrawText_(g, L"done", fntSmall, rx, ry+rh/2-2, rw, rh/2, C_TEXT_MUT,
                  StringAlignmentCenter, StringAlignmentNear);
    }

    cy += 74.f;

    // ── Filter Tabs ──
    {
        const wchar_t* labels[] = { L"All", L"Active", L"Done" };
        float tw = (W - 40.f - 8.f) / 3.f;
        for (int i = 0; i < 3; i++) {
            float tx = cx + i * (tw + 4.f);
            bool active = (int)g_state.filter == i;
            // Store layout
            g_state.tabRects[i] = { (int)tx, (int)cy, (int)(tx+tw), (int)(cy+26) };

            if (active) {
                SolidBrush ab(ArgbToColor(C_ACCENT_DIM));
                DrawRoundRect(g, ab, tx, cy, tw, 26.f, 7.f);
                Pen ap(Color(50, 79, 195, 247), 1.f);
                StrokeRoundRect(g, ap, tx+0.5f, cy+0.5f, tw-1.f, 25.f, 7.f);
                DrawText_(g, labels[i], fntTab, tx, cy, tw, 26.f, C_ACCENT,
                          StringAlignmentCenter);
            } else {
                DrawText_(g, labels[i], fntTab, tx, cy, tw, 26.f, C_TEXT_MUT,
                          StringAlignmentCenter);
            }
        }
        cy += 34.f;
    }

    // ── Add Input ──
    {
        float iw = W - 40.f - 44.f;
        float ih = 36.f;
        // Input box
        SolidBrush ib(ArgbToColor(g_state.inputFocus ? C_SURF_HOV : C_SURFACE));
        DrawRoundRect(g, ib, cx, cy, iw, ih, 9.f);
        if (g_state.inputFocus) {
            Pen focusPen(Color(80, 79, 195, 247), 1.f);
            StrokeRoundRect(g, focusPen, cx+0.5f, cy+0.5f, iw-1.f, ih-1.f, 9.f);
        } else {
            Pen borderPen(ArgbToColor(C_BORDER), 1.f);
            StrokeRoundRect(g, borderPen, cx+0.5f, cy+0.5f, iw-1.f, ih-1.f, 9.f);
        }

        // Text or placeholder
        bool showCaret = g_state.inputFocus && g_state.caretVisible;
        std::wstring display = g_state.inputText;
        if (display.empty() && !g_state.inputFocus)
            DrawText_(g, L"Add a new task…", fntInput, cx+12, cy, iw-16, ih,
                      C_TEXT_MUT);
        else {
            DrawText_(g, display, fntInput, cx+12, cy, iw-24, ih, C_TEXT_PRI);
            // Caret
            if (showCaret) {
                RectF bounds(0,0,0,0);
                StringFormat sf; sf.SetAlignment(StringAlignmentNear);
                g.MeasureString(display.substr(0, g_state.caretPos).c_str(), -1,
                                &fntInput, PointF(cx+12, cy), &sf, &bounds);
                float caretX = cx + 12.f + bounds.Width;
                SolidBrush caretBr(ArgbToColor(C_ACCENT));
                g.FillRectangle(&caretBr, caretX, cy+8.f, 1.5f, ih-16.f);
            }
        }

        // Store input rect
        g_state.addInputRect = { (int)cx, (int)cy, (int)(cx+iw), (int)(cy+ih) };

        // Add button
        float bx = cx + iw + 8.f;
        SolidBrush addBr(ArgbToColor(C_ACCENT));
        DrawRoundRect(g, addBr, bx, cy, 36.f, ih, 9.f);
        DrawText_(g, L"+", fntTitle, bx, cy-2.f, 36.f, ih, 0xFF0A1628,
                  StringAlignmentCenter);

        cy += ih + 10.f;
    }

    // ── Priority Selector ──
    {
        DrawText_(g, L"PRIORITY", fntSmall, cx, cy+2, 80, 16, C_TEXT_MUT,
                  StringAlignmentNear, StringAlignmentNear);
        Priority prios[] = { Priority::Low, Priority::Mid, Priority::High };
        DWORD    pcols[] = { C_GREEN, C_YELLOW, C_RED };
        for (int i = 0; i < 3; i++) {
            float px = cx + 70.f + i * 22.f;
            float py = cy + 2.f;
            bool sel = g_state.newPrio == prios[i];
            g_state.prioRects[i] = { (int)px, (int)py, (int)(px+16), (int)(py+16) };

            Color pc = ArgbToColor(pcols[i]);
            if (sel) {
                SolidBrush sb(pc);
                g.FillEllipse(&sb, px, py, 16.f, 16.f);
                // glow
                SolidBrush glow(Color(40, pc.GetR(), pc.GetG(), pc.GetB()));
                g.FillEllipse(&glow, px-3.f, py-3.f, 22.f, 22.f);
            } else {
                SolidBrush sb(Color(40, pc.GetR(), pc.GetG(), pc.GetB()));
                g.FillEllipse(&sb, px, py, 16.f, 16.f);
                Pen pp(Color(80, pc.GetR(), pc.GetG(), pc.GetB()), 1.5f);
                g.DrawEllipse(&pp, px, py, 16.f, 16.f);
            }
        }
        cy += 28.f;
    }

    // ── Divider ──
    {
        Pen div(Color(18, 255,255,255), 1.f);
        g.DrawLine(&div, cx, cy, (float)(W-20), cy);
        cy += 8.f;
    }

    // ── Todo List ──
    {
        // Compute visible items
        auto& todos = g_state.todos;
        std::vector<TodoItem*> visible;
        for (auto& t : todos) {
            if (g_state.filter == Filter::Active && t.done)  continue;
            if (g_state.filter == Filter::Done   && !t.done) continue;
            visible.push_back(&t);
        }

        float listTop = cy;
        float listH   = H - cy - 46.f;  // leave footer space
        float iy      = listTop - g_state.scrollY;

        // Clip
        g.SetClip(RectF(0, listTop, (float)W, listH));

        g_state.itemRects.clear();

        for (auto* t : visible) {
            float ih = 42.f;
            float ix = cx;
            float iw = W - 40.f;

            // Check visibility
            if (iy + ih < listTop) { iy += ih + 4.f; continue; }
            if (iy > listTop + listH) break;

            // Delete animation
            float da = g_state.deleteAnim[t->id % 1024];
            float alpha = 1.f - da;
            if (alpha < 0.01f) { iy += ih + 4.f; continue; }

            // Row background
            bool hov = (g_state.hoverItem == t->id);
            if (hov) {
                SolidBrush hb(Color((BYTE)(30*alpha), 255,255,255));
                DrawRoundRect(g, hb, ix-8.f, iy, iw+16.f, ih, 9.f);
            }

            // Checkbox
            float cbx = ix, cby = iy + (ih-18.f)/2.f;
            float canim = g_state.checkAnim[t->id % 1024];
            // Target: done→1, not done→0
            float target = t->done ? 1.f : 0.f;
            canim = Lerp(canim, target, 0.18f);
            g_state.checkAnim[t->id % 1024] = canim;

            // Checkbox bg
            Color cbFill(
                (BYTE)((1.f-canim)*20 + canim*79),
                (BYTE)((1.f-canim)*255 + canim*195),
                (BYTE)((1.f-canim)*255 + canim*247));
            // checkbox outline
            if (canim < 0.99f) {
                Pen cbp(ArgbToColor(C_BORDER_S), 1.5f);
                StrokeRoundRect(g, cbp, cbx, cby, 18.f, 18.f, 5.f);
            }
            if (canim > 0.01f) {
                SolidBrush cbfb(Color((BYTE)(255*canim), 79, 195, 247));
                DrawRoundRect(g, cbfb, cbx, cby, 18.f, 18.f, 5.f);
                // Checkmark
                if (canim > 0.5f) {
                    float cm = (canim - 0.5f) * 2.f;
                    Pen ckp(Color((BYTE)(255*cm), 10,20,40), 2.f);
                    ckp.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
                    g.DrawLine(&ckp, cbx+4, cby+10, cbx+8,  cby+14);
                    g.DrawLine(&ckp, cbx+8, cby+14, cbx+14, cby+5);
                }
            }

            // Text
            DWORD tc = t->done ? C_TEXT_DONE : C_TEXT_PRI;
            float tx2 = cbx + 26.f, tw = iw - 26.f - 26.f;
            DrawText_(g, t->text, fntTask, tx2, iy, tw, ih, tc);
            if (t->done) {
                // Strikethrough
                RectF bounds;
                StringFormat sf; sf.SetAlignment(StringAlignmentNear);
                g.MeasureString(t->text.c_str(), -1, &fntTask, PointF(tx2, iy+13.f), &sf, &bounds);
                float sw = min(bounds.Width, tw);
                Pen sp(Color(50, 255,255,255), 1.f);
                g.DrawLine(&sp, tx2, iy+ih/2.f, tx2+sw, iy+ih/2.f);
            }

            // Priority dot
            DWORD pc = PrioColor(t->priority);
            Color pcc = ArgbToColor(pc);
            SolidBrush pb(Color((BYTE)(180*alpha), pcc.GetR(), pcc.GetG(), pcc.GetB()));
            g.FillEllipse(&pb, ix+iw-14.f, iy+(ih-7.f)/2.f, 7.f, 7.f);

            // Delete button (×) shown on hover
            float dbx = ix + iw - 26.f, dby = iy + (ih - 22.f)/2.f;
            AppState::ItemRect ir;
            ir.id     = t->id;
            ir.r      = { (int)ix, (int)iy, (int)(ix+iw), (int)(iy+ih) };
            ir.delBtn = { (int)dbx, (int)dby, (int)(dbx+22), (int)(dby+22) };
            g_state.itemRects.push_back(ir);

            if (hov) {
                bool hovDel = (g_state.hoverDeleteId == t->id);
                SolidBrush delbg(Color(hovDel ? 50 : 20, 255, 80, 80));
                DrawRoundRect(g, delbg, dbx, dby, 22.f, 22.f, 5.f);
                DrawText_(g, L"×", fntTask, dbx, dby, 22.f, 22.f,
                          hovDel ? C_RED : 0x60FF5555, StringAlignmentCenter);
            }

            iy += ih + 4.f;
        }

        g.ResetClip();

        // Empty state
        if (visible.empty()) {
            const wchar_t* msgs[] = { L"Nothing here yet!", L"All done! 🎉", L"Nothing completed yet." };
            DrawText_(g, msgs[(int)g_state.filter],
                      fntTask, 0, listTop, W, listH, C_TEXT_MUT,
                      StringAlignmentCenter);
        }

        cy = (float)(H - 44);
    }

    // ── Footer ──
    {
        Pen fdiv(Color(18,255,255,255), 1.f);
        g.DrawLine(&fdiv, cx, cy, (float)(W-20), cy);
        cy += 8.f;

        int active = (int)std::count_if(g_state.todos.begin(), g_state.todos.end(),
                                        [](const TodoItem& t){ return !t.done; });
        wchar_t statBuf[32];
        wsprintfW(statBuf, L"%d remaining", active);
        DrawText_(g, statBuf, fntSmall, cx, cy, 140, 24, C_TEXT_MUT);

        // Clear done btn
        float crx = W - 20.f - 80.f;
        g_state.clearRect = { (int)crx, (int)cy, (int)(crx+80), (int)(cy+24) };
        DrawText_(g, L"Clear done", fntSmall, crx, cy, 80, 24, C_TEXT_MUT,
                  StringAlignmentFar);
    }

    // ── Blit to window via UpdateLayeredWindow ──
    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP hbmp;
    {
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth       = cw;
        bmi.bmiHeader.biHeight      = -ch;
        bmi.bmiHeader.biPlanes      = 1;
        bmi.bmiHeader.biBitCount    = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        hbmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        SelectObject(memDC, hbmp);
        // Copy GDI+ bmp → hbmp
        Graphics memG(memDC);
        memG.DrawImage(&bmp, 0, 0, cw, ch);
    }

    POINT ptSrc  = {0, 0};
    SIZE  szWnd  = {cw, ch};
    POINT ptDst  = {};
    GetWindowRect(g_hwnd, (RECT*)&ptDst);
    ptDst.x = 0; ptDst.y = 0; // relative to screen
    RECT wr; GetWindowRect(g_hwnd, &wr);
    ptDst = {wr.left, wr.top};

    BLENDFUNCTION bf = {};
    bf.BlendOp             = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat         = AC_SRC_ALPHA;

    UpdateLayeredWindow(g_hwnd, hdc, &ptDst, &szWnd, memDC, &ptSrc, 0, &bf, ULW_ALPHA);

    DeleteObject(hbmp);
    DeleteDC(memDC);
}

static void Redraw() {
    HDC hdc = GetDC(nullptr);
    Render(hdc);
    ReleaseDC(nullptr, hdc);
}

// ─── Input Handling ───────────────────────────────────────────────────────────

static void AddCurrentTask() {
    if (g_state.inputText.empty()) return;
    TodoItem t;
    t.id       = g_state.nextId++;
    t.text     = g_state.inputText;
    t.done     = false;
    t.priority = g_state.newPrio;
    g_state.todos.insert(g_state.todos.begin(), t);
    g_state.inputText.clear();
    g_state.caretPos = 0;
    SaveTodos();
    Redraw();
}

static POINT ClientPoint(HWND hwnd, LPARAM lp) {
    POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    return p;
}

static bool PtInRect_(RECT r, POINT p) {
    return p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom;
}

// ─── Window Procedure ─────────────────────────────────────────────────────────

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {

    case WM_CREATE:
        SetTimer(hwnd, TIMER_ANIM,  1000/ANIM_FPS, nullptr);
        SetTimer(hwnd, TIMER_CLOCK, 60000, nullptr);
        return 0;

    case WM_TIMER:
        if (wp == TIMER_ANIM) {
            // Toggle caret
            static int caretTick = 0;
            if (++caretTick >= ANIM_FPS/2) { caretTick=0; g_state.caretVisible = !g_state.caretVisible; }

            // Advance delete anims
            bool changed = false;
            for (auto it = g_state.todos.begin(); it != g_state.todos.end(); ) {
                float& da = g_state.deleteAnim[it->id % 1024];
                if (da > 0.01f) {
                    da = Lerp(da, 1.f, 0.15f);
                    if (da > 0.97f) {
                        it = g_state.todos.erase(it);
                        SaveTodos();
                        changed = true;
                        continue;
                    }
                    changed = true;
                }
                ++it;
            }
            // Anim check states
            for (auto& t : g_state.todos) {
                float& ca = g_state.checkAnim[t.id % 1024];
                float target = t.done ? 1.f : 0.f;
                if (fabsf(ca - target) > 0.01f) { ca = Lerp(ca, target, 0.18f); changed = true; }
            }
            if (changed || g_state.inputFocus) Redraw();
        } else if (wp == TIMER_CLOCK) {
            Redraw();
        }
        return 0;

    case WM_LBUTTONDOWN: {
        POINT p = ClientPoint(hwnd, lp);
        SetCapture(hwnd);

        // Check filter tabs
        for (int i = 0; i < 3; i++) {
            if (PtInRect_(g_state.tabRects[i], p)) {
                g_state.filter = (Filter)i;
                g_state.scrollY = 0;
                Redraw(); return 0;
            }
        }

        // Add input
        if (PtInRect_(g_state.addInputRect, p)) {
            g_state.inputFocus = true;
            SetFocus(hwnd);
            Redraw(); return 0;
        } else {
            g_state.inputFocus = false;
        }

        // Add button (small zone to right of input)
        RECT addBtn = { g_state.addInputRect.right + 8, g_state.addInputRect.top,
                        g_state.addInputRect.right + 8 + 36, g_state.addInputRect.bottom };
        if (PtInRect_(addBtn, p)) { AddCurrentTask(); return 0; }

        // Priority dots
        for (int i = 0; i < 3; i++) {
            if (PtInRect_(g_state.prioRects[i], p)) {
                g_state.newPrio = (Priority)i;
                Redraw(); return 0;
            }
        }

        // Delete buttons
        for (auto& ir : g_state.itemRects) {
            if (PtInRect_(ir.delBtn, p) && g_state.hoverItem == ir.id) {
                g_state.deleteAnim[ir.id % 1024] = 0.01f;
                Redraw(); return 0;
            }
        }

        // Checkboxes / todo items
        for (auto& ir : g_state.itemRects) {
            if (PtInRect_(ir.r, p) && !PtInRect_(ir.delBtn, p)) {
                for (auto& t : g_state.todos) {
                    if (t.id == ir.id) { t.done = !t.done; SaveTodos(); Redraw(); return 0; }
                }
            }
        }

        // Clear done
        if (PtInRect_(g_state.clearRect, p)) {
            for (auto& t : g_state.todos) {
                if (t.done) g_state.deleteAnim[t.id % 1024] = 0.01f;
            }
            Redraw(); return 0;
        }

        // Drag to move window
        g_state.dragging = true;
        g_state.dragOffset = p;
        return 0;
    }

    case WM_LBUTTONUP:
        ReleaseCapture();
        g_state.dragging = false;
        return 0;

    case WM_MOUSEMOVE: {
        POINT p = ClientPoint(hwnd, lp);

        if (g_state.dragging) {
            RECT wr; GetWindowRect(hwnd, &wr);
            SetWindowPos(hwnd, nullptr,
                wr.left + p.x - g_state.dragOffset.x,
                wr.top  + p.y - g_state.dragOffset.y,
                0, 0, SWP_NOSIZE | SWP_NOZORDER);
            return 0;
        }

        int prevHov = g_state.hoverItem;
        int prevHovDel = g_state.hoverDeleteId;
        g_state.hoverItem = -1;
        g_state.hoverDeleteId = -1;

        for (auto& ir : g_state.itemRects) {
            if (PtInRect_(ir.r, p)) {
                g_state.hoverItem = ir.id;
                if (PtInRect_(ir.delBtn, p)) g_state.hoverDeleteId = ir.id;
                break;
            }
        }
        if (prevHov != g_state.hoverItem || prevHovDel != g_state.hoverDeleteId)
            Redraw();
        return 0;
    }

    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        g_state.scrollY -= delta / 3;
        if (g_state.scrollY < 0) g_state.scrollY = 0;
        Redraw();
        return 0;
    }

    case WM_CHAR: {
        if (!g_state.inputFocus) return 0;
        wchar_t ch = (wchar_t)wp;
        if (ch == L'\r' || ch == L'\n') {
            AddCurrentTask();
        } else if (ch == L'\b') {
            if (g_state.caretPos > 0) {
                g_state.inputText.erase(g_state.caretPos-1, 1);
                g_state.caretPos--;
            }
        } else if (ch >= 32) {
            if (g_state.inputText.size() < 80) {
                g_state.inputText.insert(g_state.caretPos, 1, ch);
                g_state.caretPos++;
            }
        }
        Redraw();
        return 0;
    }

    case WM_KEYDOWN: {
        if (!g_state.inputFocus) return 0;
        switch (wp) {
            case VK_LEFT:  if (g_state.caretPos > 0) g_state.caretPos--; break;
            case VK_RIGHT: if (g_state.caretPos < (int)g_state.inputText.size()) g_state.caretPos++; break;
            case VK_HOME:  g_state.caretPos = 0; break;
            case VK_END:   g_state.caretPos = (int)g_state.inputText.size(); break;
            case VK_DELETE:
                if (g_state.caretPos < (int)g_state.inputText.size())
                    g_state.inputText.erase(g_state.caretPos, 1);
                break;
            case VK_ESCAPE: g_state.inputFocus = false; break;
        }
        Redraw();
        return 0;
    }

    case WM_RBUTTONUP: {
        // Context menu
        POINT pt; GetCursorPos(&pt);
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, 1, L"Always on Top ✓");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 2, L"Exit");
        int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                 pt.x, pt.y, 0, hwnd, nullptr);
        DestroyMenu(menu);
        if (cmd == 2) PostQuitMessage(0);
        if (cmd == 1) {
            BOOL top = (GetWindowLong(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
            SetWindowPos(hwnd, top ? HWND_NOTOPMOST : HWND_TOPMOST,
                         0,0,0,0, SWP_NOMOVE|SWP_NOSIZE);
        }
        return 0;
    }

    case WM_TRAYICON:
        if (LOWORD(lp) == WM_LBUTTONDBLCLK) {
            ShowWindow(hwnd, IsWindowVisible(hwnd) ? SW_HIDE : SW_SHOW);
            SetForegroundWindow(hwnd);
        }
        return 0;

    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        KillTimer(hwnd, TIMER_ANIM);
        KillTimer(hwnd, TIMER_CLOCK);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ─── Entry Point ─────────────────────────────────────────────────────────────

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int) {
    // Single instance
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"TodoWidgetMutex_v1");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr, L"TodoWidget is already running.", APP_TITLE, MB_ICONINFORMATION);
        return 0;
    }

    // Init GDI+
    GdiplusStartupInput gsi;
    GdiplusStartup(&g_gdiToken, &gsi, nullptr);

    // Init Common Controls
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_WIN95_CLASSES };
    InitCommonControlsEx(&icc);

    // Load todos
    LoadTodos();

    // Register window class
    WNDCLASSEXW wc = {};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = WND_CLASS_NAME;
    wc.hIcon         = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);

    // Get screen size, place widget bottom-right
    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int wx = sw - W - 24;
    int wy = sh - H - 60;

    g_hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        WND_CLASS_NAME, APP_TITLE,
        WS_POPUP,
        wx, wy, W, H,
        nullptr, nullptr, hInst, nullptr);

    if (!g_hwnd) return 1;

    // Tray icon
    g_nid.cbSize           = sizeof(g_nid);
    g_nid.hWnd             = g_hwnd;
    g_nid.uID              = TRAY_ICON_ID;
    g_nid.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon            = LoadIcon(nullptr, IDI_APPLICATION);
    wcscpy_s(g_nid.szTip, L"TodoWidget");
    Shell_NotifyIconW(NIM_ADD, &g_nid);

    // Initial paint
    ShowWindow(g_hwnd, SW_SHOW);
    Redraw();

    // Message loop
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    GdiplusShutdown(g_gdiToken);
    ReleaseMutex(mutex);
    return (int)msg.wParam;
}
