// Win32 front end: window, input, fixed 60 Hz loop, software blit (GDI StretchDIBits).
// NOTE: written without access to a Windows toolchain - compile and report errors.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include "vampphysics/play/play.h"
#include <algorithm>
#include <memory>

using namespace vampphysics::play;

static Input g_in;
static int g_wheel = 0;
static int g_cw = VIEW_W * 3, g_ch = VIEW_H * 3;
static bool g_focus = true;

static void set_key(WPARAM vk, bool down) {
    switch (vk) {
        case 'A': case VK_LEFT:  g_in.held[K_LEFT] = down; break;
        case 'D': case VK_RIGHT: g_in.held[K_RIGHT] = down; break;
        case 'W': case VK_UP: case VK_SPACE: g_in.held[K_UP] = down; break;
        case 'S': case VK_DOWN:  g_in.held[K_DOWN] = down; break;
        case '1': g_in.held[K_1] = down; break;  case '2': g_in.held[K_2] = down; break;
        case '3': g_in.held[K_3] = down; break;  case '4': g_in.held[K_4] = down; break;
        case VK_TAB: g_in.held[K_CUSTOM] = down; break;
        case 'B': g_in.held[K_BUILD] = down; break;
        case 'R': g_in.held[K_RESPAWN] = down; break;
        case 'G': g_in.held[K_RANDOM] = down; break;
        case VK_F5: g_in.held[K_SAVE] = down; break;
        case VK_F9: g_in.held[K_LOAD] = down; break;
        case VK_F3: g_in.held[K_DEBUG] = down; break;
        case VK_RETURN: g_in.held[K_ENTER] = down; break;
        case VK_ESCAPE: g_in.held[K_ESC] = down; break;
    }
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_KEYDOWN: case WM_SYSKEYDOWN: set_key(w, true); return 0;
        case WM_KEYUP: case WM_SYSKEYUP: set_key(w, false); return 0;
        case WM_LBUTTONDOWN: g_in.held[K_FIRE] = true; SetCapture(h); return 0;
        case WM_LBUTTONUP: g_in.held[K_FIRE] = false; ReleaseCapture(); return 0;
        case WM_RBUTTONDOWN: g_in.held[K_ALT] = true; return 0;
        case WM_RBUTTONUP: g_in.held[K_ALT] = false; return 0;
        case WM_MOUSEWHEEL: g_wheel += GET_WHEEL_DELTA_WPARAM(w) > 0 ? -1 : 1; return 0;
        case WM_SIZE: g_cw = LOWORD(l); g_ch = HIWORD(l); return 0;
        case WM_SETFOCUS: g_focus = true; return 0;
        case WM_KILLFOCUS: g_focus = false; for (auto& k : g_in.held) k = false; return 0;
        case WM_SETCURSOR: if (LOWORD(l) == HTCLIENT) { SetCursor(NULL); return TRUE; } break;
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    timeBeginPeriod(1);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = inst; wc.lpszClassName = L"NotiaWnd"; wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassW(&wc);
    RECT r{0, 0, VIEW_W * 3, VIEW_H * 3}; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowW(L"NotiaWnd", L"Notia", WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    if (!hwnd) return 1;
    ShowWindow(hwnd, show);

    auto game = std::make_unique<Game>(GameConfig{});
    Canvas cv; BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = VIEW_W; bi.bmiHeader.biHeight = -VIEW_H;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    std::vector<unsigned> bgra((size_t)VIEW_W * VIEW_H);
    LARGE_INTEGER freq, last; QueryPerformanceFrequency(&freq); QueryPerformanceCounter(&last);
    double acc = 0; const double dt = 1.0 / 60.0;

    for (bool running = true; running;) {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) { if (msg.message == WM_QUIT) running = false; TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (!running || game->quit) break;
        LARGE_INTEGER now; QueryPerformanceCounter(&now);
        acc += std::min(0.1, (double)(now.QuadPart - last.QuadPart) / (double)freq.QuadPart); last = now;

        // letterboxed integer scale
        int scale = std::max(1, std::min(g_cw / VIEW_W, g_ch / VIEW_H));
        int dw = VIEW_W * scale, dh = VIEW_H * scale, dx = (g_cw - dw) / 2, dy = (g_ch - dh) / 2;
        POINT p; GetCursorPos(&p); ScreenToClient(hwnd, &p);
        g_in.mx = std::clamp((p.x - dx) / scale, 0, VIEW_W - 1); g_in.my = std::clamp((p.y - dy) / scale, 0, VIEW_H - 1);

        int ticks = 0;
        while (acc >= dt && ticks < 4) { g_in.wheel = g_wheel; g_wheel = 0; game->update(g_in); acc -= dt; ++ticks; }
        if (ticks == 0) { Sleep(1); continue; }
        game->render(cv);
        for (size_t i = 0; i < bgra.size(); ++i) { const u8* s = &cv.px[i * 4]; bgra[i] = (unsigned)s[2] | ((unsigned)s[1] << 8) | ((unsigned)s[0] << 16); }
        HDC dc = GetDC(hwnd);
        if (dx > 0 || dy > 0) { RECT full{0, 0, g_cw, g_ch}; FillRect(dc, &full, (HBRUSH)GetStockObject(BLACK_BRUSH)); }
        StretchDIBits(dc, dx, dy, dw, dh, 0, 0, VIEW_W, VIEW_H, bgra.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
        ReleaseDC(hwnd, dc);
    }
    timeEndPeriod(1);
    return 0;
}
#endif
