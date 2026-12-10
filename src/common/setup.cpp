// The first start's window, before the boot: the experimental features on or off (the EXPERIMENTAL menu, for those
// who want the game as it was), and their files all at once (DLSS, DLSS 5, FSR), downloaded with a bar when picked.
// It runs before the renderer is made, so what it downloads runs that same start: no restart, and no download later
// when a menu row is picked for the first time. With the experimental features off nothing is downloaded.
//
// Drawn like the soundtracks' window (soundtracks.cpp) and the one that prepares the game code: dark, a heading, a
// line, a bar. Asked at each start until "Don't ask me again" is ticked (settings.toml: experimental_asked); the
// downloads are not offered again once they finished or that was ticked (downloads_offered). The quick menu turns
// the experimental features on or off later.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "app/app.h"
#include "common/upscaler.h"
#include "core/log.h"

#pragma comment(lib, "dxgi.lib")

namespace links {
bool g_downloads_offered = false;  // settings.toml: downloads_offered, the first start's downloads were answered
bool g_experimental = true;        // settings.toml: experimental_features
bool g_experimental_asked = false;  // settings.toml: experimental_asked, "Don't ask me again" was ticked

void SetExperimental(bool on) {
    g_experimental = on;
    if (on) return;
    g_upscaler = 0;
    g_neural = 0;
    g_ambient_occlusion = 0;
    g_rt_occlusion = 0;
    g_rt_shadows = 0;
    g_reflections = 0;
    g_frame_generation = 0;
}
}

namespace {

using Microsoft::WRL::ComPtr;

constexpr COLORREF kBackground = RGB(10, 11, 10);
constexpr COLORREF kText = RGB(227, 232, 219);
constexpr COLORREF kDim = RGB(145, 153, 138);
constexpr COLORREF kBarEmpty = RGB(28, 33, 26);
constexpr COLORREF kBarFull = RGB(145, 158, 130);
constexpr COLORREF kHover = RGB(44, 51, 41);

struct Row {
    links::Pack pack;
    const wchar_t* name;
    const wchar_t* about;
    bool needed = false;  // some of its files are not there
    bool picked = false;
};

enum class Phase { kAsk, kDownloading, kDone };
enum Button : int { kNone = -1, kDownload, kStart, kButtons };
// the two boxes ticked with a click, after the buttons and the rows in HitTest's numbers
constexpr int kExperimentalBox = 1000, kNeverBox = 1001;

struct Setup {
    std::vector<Row> rows;
    Phase phase = Phase::kAsk;
    int hover = kNone;          // a button (Button) or a row (kButtons + row)
    RECT buttons[kButtons] = {};
    std::vector<RECT> boxes;    // each row's line, clicked to pick it
    RECT experimental_box = {};  // the experimental features' line
    RECT never_box = {};         // "Don't ask me again"
    bool experimental = true;   // the experimental features ticked
    bool offer = false;         // the downloads are offered (some are missing and they were not answered)
    bool answered = false;      // the main button, not the window closed
    bool finished = false;      // the window is done: boot follows
    bool never = false;         // "Don't ask me again"
    bool stopped = false;       // closed while downloading: the rest finish in the background
    int64_t started_ms = 0;
};
Setup* g_setup = nullptr;

int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// the GPU the renderer will pick (high performance first, as CreateDevice does) is NVIDIA's
bool NvidiaGpu() {
    ComPtr<IDXGIFactory6> f;
    ComPtr<IDXGIAdapter1> a;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&f))) ||
        FAILED(f->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&a))))
        return false;
    DXGI_ADAPTER_DESC1 d{};
    return SUCCEEDED(a->GetDesc1(&d)) && d.VendorId == 0x10DE;
}

void FillBox(HDC dc, const RECT& r, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

void Frame(HDC dc, const RECT& r, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    FrameRect(dc, &r, b);
    DeleteObject(b);
}

void DrawLine(HDC dc, RECT r, const std::wstring& text, COLORREF c, UINT align) {
    SetTextColor(dc, c);
    DrawTextW(dc, text.c_str(), int(text.size()), &r, align | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
}

// a download row counts: offered, and the experimental features on
bool Wanted(const Setup& s, const Row& r) { return s.offer && s.experimental && r.picked; }

// the downloads picked, over all their bytes
float Share(const Setup& s) {
    double done = 0, total = 0;
    for (const Row& r : s.rows) {
        if (!Wanted(s, r)) continue;
        double mb = links::PackMegabytes(r.pack);
        done += links::PackProgress(r.pack).share * mb;
        total += mb;
    }
    return total > 0 ? float(done / total) : 1.0f;
}

bool AllFinished(const Setup& s) {
    for (const Row& r : s.rows) {
        if (!Wanted(s, r)) continue;
        links::PackStatus p = links::PackProgress(r.pack);
        if (!p.done && !p.failed) return false;
    }
    return true;
}

std::wstring TimeLeft(const Setup& s, float share) {
    if (share <= 0.02f || share >= 1.0f) return L"";
    int64_t spent = NowMs() - s.started_ms;
    int64_t left = int64_t(double(spent) * (1.0 - share) / share / 1000.0);
    if (left < 60) return L"about " + std::to_wstring(std::max<int64_t>(left, 1)) + L" s left";
    return L"about " + std::to_wstring((left + 30) / 60) + L" min left";
}

void DrawButton(HDC dc, const RECT& r, const wchar_t* text, bool main, bool hover) {
    FillBox(dc, r, main ? kBarFull : hover ? kHover : kBarEmpty);
    if (!main) Frame(dc, r, hover ? kText : kDim);
    DrawLine(dc, r, text, main ? kBackground : kText, DT_CENTER);
}

// laid out in units of 10 pixels at 96 DPI: a heading, a line, the rows (or the bar), the buttons along the bottom
void Paint(HDC dc, const RECT& client, int unit) {
    Setup& s = *g_setup;
    FillBox(dc, client, kBackground);
    SetBkMode(dc, TRANSPARENT);
    RECT heading{client.left + unit * 2, client.top + unit, client.right - unit * 2, client.top + unit * 3};
    RECT line = heading;
    OffsetRect(&line, 0, unit * 2);
    for (RECT& b : s.buttons) b = {};
    s.boxes.assign(s.rows.size(), RECT{});

    // the buttons, right to left from the bottom right corner
    int bw = unit * 13, bh = unit * 3, gap = unit;
    RECT slot{client.right - unit * 2 - bw, client.bottom - unit * 2 - bh, client.right - unit * 2,
              client.bottom - unit * 2};
    auto place = [&](Button b) {
        s.buttons[b] = slot;
        OffsetRect(&slot, -(bw + gap), 0);
    };

    // a box ticked or not on a line, its text after it; dim when it cannot be changed
    auto tick_line = [&](const RECT& row, bool ticked, bool live, bool hover, const std::wstring& text,
                         const std::wstring& right) {
        if (hover) FillBox(dc, row, kHover);
        int side = unit * 14 / 10;
        RECT box{row.left + unit / 2, row.top + (row.bottom - row.top - side) / 2, 0, 0};
        box.right = box.left + side;
        box.bottom = box.top + side;
        Frame(dc, box, live ? kText : kDim);
        if (ticked) {
            RECT in = box;
            InflateRect(&in, -side / 4, -side / 4);
            FillBox(dc, in, live ? kBarFull : kDim);
        }
        RECT t{box.right + unit, row.top, row.right - unit / 2, row.bottom};
        DrawLine(dc, t, text, live ? kText : kDim, DT_LEFT);
        if (!right.empty()) DrawLine(dc, t, right, kDim, DT_RIGHT);
    };

    if (s.phase == Phase::kAsk) {
        DrawLine(dc, heading, L"Turn on the experimental features?", kText, DT_LEFT);
        DrawLine(dc, line, L"This feature can be turned back on using the quick menu (F1).", kDim,
                 DT_LEFT);
        RECT row{line.left, line.bottom + unit, line.right, line.bottom + unit * 3};
        tick_line(row, s.experimental, true, s.hover == kExperimentalBox,
                  L"Experimental features  upscalers, DLSS 5, ray tracing, frame generation", L"");
        s.experimental_box = row;
        OffsetRect(&row, 0, unit * 2 + unit / 2);
        if (s.offer) {
            RECT note = row;
            DrawLine(dc, note, L"Their files, downloaded once and checked against the known ones:", kDim, DT_LEFT);
            OffsetRect(&row, 0, unit * 2);
            for (size_t i = 0; i < s.rows.size(); i++) {
                const Row& r = s.rows[i];
                bool live = r.needed && s.experimental;
                std::wstring size = r.needed ? L"about " + std::to_wstring(links::PackMegabytes(r.pack)) + L" MB"
                                             : std::wstring(L"already there");
                tick_line(row, r.picked || !r.needed, live, s.hover == int(kButtons + i) && live,
                          std::wstring(r.name) + L"  " + r.about, size);
                s.boxes[i] = row;
                OffsetRect(&row, 0, unit * 2 + unit / 2);
            }
        }
        // "Don't ask me again" at the bottom left, beside the button
        place(kDownload);
        RECT never{line.left, s.buttons[kDownload].top, s.buttons[kDownload].left - unit, s.buttons[kDownload].bottom};
        tick_line(never, s.never, true, s.hover == kNeverBox, L"Don't ask me again", L"");
        s.never_box = never;
        bool any = false;
        for (const Row& r : s.rows) any |= Wanted(s, r);
        DrawButton(dc, s.buttons[kDownload], any ? L"Download" : L"Continue", true, s.hover == kDownload);
        return;
    }

    float share = Share(s);
    RECT bar{line.left, line.bottom + unit, line.right, line.bottom + unit * 2};
    RECT bottom{bar.left, bar.bottom + unit / 2, bar.right, bar.bottom + unit / 2 + unit * 2};
    // each download's state, on the line under the heading
    std::wstring states, failed;
    for (const Row& r : s.rows) {
        if (!Wanted(s, r)) continue;
        links::PackStatus p = links::PackProgress(r.pack);
        std::wstring state = p.failed ? L"failed" : p.done ? L"ready" : std::to_wstring(int(p.share * 100)) + L"%";
        if (!states.empty()) states += L"     ";
        states += std::wstring(r.name) + L": " + state;
        if (p.failed) failed += (failed.empty() ? L"" : L", ") + std::wstring(r.name);
    }
    if (s.phase == Phase::kDownloading) {
        DrawLine(dc, heading, L"Downloading the upscalers and frame generation.", kText, DT_LEFT);
        DrawLine(dc, line, states, kDim, DT_LEFT);
        FillBox(dc, bar, kBarEmpty);
        RECT filled = bar;
        filled.right = bar.left + LONG(float(bar.right - bar.left) * share);
        FillBox(dc, filled, kBarFull);
        DrawLine(dc, bottom, std::to_wstring(int(share * 100.0f)) + L"%", kDim, DT_LEFT);
        DrawLine(dc, bottom, TimeLeft(s, share), kDim, DT_RIGHT);
        return;
    }
    // done
    DrawLine(dc, heading, failed.empty() ? L"Ready. The game starts with them: pick them in EXPERIMENTAL."
                                         : L"Some downloads failed: " + failed + L". The log says why.",
             kText, DT_LEFT);
    DrawLine(dc, line,
             failed.empty() ? states : L"Picking one in the menus tries again. The rest are ready: " + states, kDim,
             DT_LEFT);
    FillBox(dc, bar, kBarFull);
    place(kStart);
    DrawButton(dc, s.buttons[kStart], L"Start the game", true, s.hover == kStart);
}

int HitTest(POINT p) {
    Setup& s = *g_setup;
    for (int b = 0; b < kButtons; b++)
        if (s.buttons[b].right > s.buttons[b].left && PtInRect(&s.buttons[b], p)) return b;
    if (s.phase == Phase::kAsk) {
        if (PtInRect(&s.experimental_box, p)) return kExperimentalBox;
        if (PtInRect(&s.never_box, p)) return kNeverBox;
        for (size_t i = 0; i < s.boxes.size(); i++)
            if (PtInRect(&s.boxes[i], p)) return int(kButtons + i);
    }
    return kNone;
}

void StartDownloads(HWND hwnd) {
    Setup& s = *g_setup;
    s.answered = true;
    bool any = false;
    std::string names;
    for (const Row& r : s.rows) {
        if (!Wanted(s, r)) continue;
        any = true;
        links::PackStart(r.pack);
        if (!names.empty()) names += ", ";
        names += r.pack == links::Pack::kDlss ? "DLSS" : r.pack == links::Pack::kDlss5 ? "DLSS 5" : "FSR";
    }
    if (!any) {
        s.finished = true;
        return;
    }
    LOGR("setup: downloading %s", names.c_str());
    s.phase = Phase::kDownloading;
    s.started_ms = NowMs();
    InvalidateRect(hwnd, nullptr, FALSE);
}

void Click(HWND hwnd, int hit) {
    Setup& s = *g_setup;
    if (hit == kExperimentalBox || hit == kNeverBox) {
        bool& b = hit == kExperimentalBox ? s.experimental : s.never;
        b = !b;
        InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }
    if (hit >= kButtons) {
        Row& r = s.rows[size_t(hit - kButtons)];
        if (r.needed && s.experimental) r.picked = !r.picked;
        InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }
    switch (hit) {
        case kDownload: StartDownloads(hwnd); break;
        case kStart: s.finished = true; break;
        default: break;
    }
}

LRESULT CALLBACK SetupProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Setup& s = *g_setup;
    switch (msg) {
        case WM_PAINT: {  // painted off screen, then copied, so the bar does not flicker
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT client;
            GetClientRect(hwnd, &client);
            HDC memory = CreateCompatibleDC(dc);
            HBITMAP bitmap = CreateCompatibleBitmap(dc, client.right, client.bottom);
            HGDIOBJ old_bitmap = SelectObject(memory, bitmap);
            HGDIOBJ old_font = SelectObject(memory, reinterpret_cast<HFONT>(GetWindowLongPtrW(hwnd, GWLP_USERDATA)));
            Paint(memory, client, MulDiv(10, GetDpiForWindow(hwnd), 96));
            BitBlt(dc, 0, 0, client.right, client.bottom, memory, 0, 0, SRCCOPY);
            SelectObject(memory, old_font);
            SelectObject(memory, old_bitmap);
            DeleteObject(bitmap);
            DeleteDC(memory);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_TIMER:
            if (s.phase == Phase::kDownloading && AllFinished(s)) {
                s.phase = Phase::kDone;
                bool failed = false;
                for (const Row& r : s.rows) failed |= r.picked && links::PackProgress(r.pack).failed;
                LOGR("setup: the downloads finished%s", failed ? ", some failed" : "");
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_MOUSEMOVE: {
            POINT p{short(LOWORD(lp)), short(HIWORD(lp))};
            int hit = HitTest(p);
            if (hit != s.hover) {
                s.hover = hit;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&t);
            return 0;
        }
        case WM_MOUSELEAVE:
            s.hover = kNone;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && s.hover != kNone) {
                SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649)));  // IDC_HAND
                return TRUE;
            }
            break;
        case WM_LBUTTONUP: {
            POINT p{short(LOWORD(lp)), short(HIWORD(lp))};
            int hit = HitTest(p);
            if (hit != kNone) Click(hwnd, hit);
            return 0;
        }
        case WM_KEYDOWN:  // Enter the main button, Escape closes (asked again at the next start; once done, the start)
            if (wp == VK_RETURN) Click(hwnd, s.phase == Phase::kAsk ? kDownload : kStart);
            if (wp == VK_ESCAPE && s.phase == Phase::kAsk) s.finished = true;
            if (wp == VK_ESCAPE && s.phase == Phase::kDone) Click(hwnd, kStart);
            if (s.phase == Phase::kDownloading) break;
            return 0;
        case WM_CLOSE: {
            if (s.phase != Phase::kDownloading) {  // closed while asking: nothing changes, asked again next start
                if (s.phase == Phase::kAsk) s.finished = true;
                else Click(hwnd, kStart);
                return 0;
            }
            // the downloads run on threads of their own: they finish in the background and are there next start
            const wchar_t* question = L"Start the game now? The downloads finish in the background, and what is not "
                                      L"ready yet starts from the next start.";
            if (MessageBoxW(hwnd, question, app::kGame.title, MB_YESNO | MB_ICONQUESTION) == IDYES) {
                s.stopped = true;
                s.finished = true;
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// centred on the primary monitor, sized for its DPI, in the message font; returns when it is answered or done
void ShowSetup(Setup& setup) {
    g_setup = &setup;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = SetupProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
    std::wstring class_name = std::wstring(app::kGame.name) + L"Setup";
    wc.lpszClassName = class_name.c_str();
    RegisterClassExW(&wc);
    UINT dpi = GetDpiForSystem();
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    // the heading and line, the experimental features' line, the downloads' note and rows, the button
    int rows = setup.offer ? int(setup.rows.size()) : 0;
    RECT r{0, 0, MulDiv(640, dpi, 96), MulDiv(130 + 25 + (setup.offer ? 20 : 0) + rows * 25 + 30, dpi, 96)};
    AdjustWindowRectExForDpi(&r, style, FALSE, WS_EX_TOPMOST, dpi);
    int w = r.right - r.left, h = r.bottom - r.top;
    int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2, y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
    HWND hwnd = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, app::kGame.title, style, x, y, w, h, nullptr, nullptr,
                                inst, nullptr);
    if (!hwnd) {
        g_setup = nullptr;
        return;
    }
    NONCLIENTMETRICSW metrics{sizeof(metrics)};
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi);
    HFONT font = CreateFontIndirectW(&metrics.lfMessageFont);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, LONG_PTR(font));
    SetTimer(hwnd, 1, 100, nullptr);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);

    while (!setup.finished) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 50, QS_ALLINPUT);
    }
    DestroyWindow(hwnd);
    DeleteObject(font);
    UnregisterClassW(class_name.c_str(), inst);
    g_setup = nullptr;
}

}  // namespace

namespace links {

// GameInfo::window, before the renderer is made: the experimental features and their downloads, until "Don't ask me
// again" was ticked. Off (asked or kept from before), their settings are OFF.
void OfferDownloads() {
    if (app::Instance() > 1) return;
    Setup setup;
    bool nvidia = NvidiaGpu();
    if (nvidia) {
        setup.rows.push_back({Pack::kDlss, L"NVIDIA DLSS", L"upscaling and frame generation"});
        setup.rows.push_back({Pack::kDlss5, L"DLSS 5", L"neural rendering, experimental, from a community source"});
    }
    setup.rows.push_back({Pack::kFsr, L"AMD FSR", L"upscaling and frame generation"});
    bool missing = false;
    for (Row& r : setup.rows) {
        r.needed = PackNeeded(r.pack);
        // picked to start with: what is missing, but DLSS 5 (large, experimental, not NVIDIA's own release) only when
        // asked for
        r.picked = r.needed && r.pack != Pack::kDlss5;
        if (r.needed && r.pack != Pack::kDlss5) missing = true;
    }
    setup.offer = missing && !g_downloads_offered;
    setup.experimental = g_experimental;
    if (g_experimental_asked && (!setup.offer || !g_experimental)) {
        if (!g_experimental) SetExperimental(false);
        return;
    }
    LOGR("setup: asking about the experimental features%s (%s GPU)", setup.offer ? " and their downloads" : "",
         nvidia ? "an NVIDIA" : "a non-NVIDIA");
    ShowSetup(setup);
    if (!setup.answered) {
        LOGR("setup: closed, asked again at the next start");
        if (!g_experimental) SetExperimental(false);
        return;
    }
    SetExperimental(setup.experimental);
    LOGR("setup: the experimental features %s%s", setup.experimental ? "on" : "off",
         setup.never ? ", not asked again" : ", asked again at the next start");
    bool failed = false;
    for (const Row& r : setup.rows) failed |= Wanted(setup, r) && PackProgress(r.pack).failed;
    if (setup.never) g_experimental_asked = true;
    // the downloads not offered again once they ran without failing, or when not asked again
    bool downloaded = false;
    for (const Row& r : setup.rows) downloaded |= Wanted(setup, r);
    if (setup.never || (downloaded && !failed)) g_downloads_offered = true;
    app::Save();
}

}  // namespace links
