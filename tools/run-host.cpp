// SPDX-License-Identifier: GPL-3.0-only
//
// Run card test program: runs RunCardRuntime.dll and RunCard.dll in this process instead of explorer, playing the
// add-on host as PillTaskbar's tools/runtime-harness.cpp does (the config mapping, the events, a WH_GETMESSAGE hook
// on this thread), with the cards on the monitor above the main one (else another, else the main one). It also
// stands in for Bloom on a pipe of its own (RUN_CARD_PIPE), printing what the cards send and sending requests.
//
//   run-host.exe <runtime dll> <mod dll> <data folder> [--root <projects>] [--values <json>] [--t3 <n>]
//                [--bloom <settings.json>] [step ...]
//   --bloom <file>: the cards read that file as Bloom's settings.json (its accent and glass) instead of
//   Bloom's own; the `bloom` step writes it
//   --t3 <n>: the stand-in Bloom answers as for T3 sessions: every session takes words and a stop (`can`), and the
//   question a session waits on comes with its choices (`question`: two questions, the first with long notes) once
//   it has been asked for <n> times with none
// steps:
//   wait <ms>            pump messages for a while
//   visible <session> <phase> <pid> <since-ms> <0|1>   expect a fresh visibility receipt
//   show <0|1>           hide or show this test process's card window
//   values <json>        write values.json (as Bloom does); "$log": true and the monitor are added. A theme of
//                        Bloom's: '"pill.uiStyle": "dew"' (glass; else "default")
//   bloom <json>         write the --bloom file (a whole settings.json, as {"accent":"rose"})
//   under <0|1>          the window with the cards' shadows and glass must be there, below theirs and owning it (1), or
//                        not (0)
//   point <i>            a pointer over the i-th card's header (posted mouse messages; the real pointer stays)
//   away                 the pointer leaves the cards
//   click <i> <dx> <dy>  a click on the i-th card, dx/dy DIPs from its top left (a negative dy: from its bottom)
//   move <i> <dx> <dy>   the pointer over that place of the i-th card (posted), as click places it
//   hoverat <i> <dx> <dy> the real cursor there (put back when the steps end)
//   ask <session>        Bloom passes on a permission request for that session (a Bash command)
//   askq <session>       Bloom passes on a question for that session
//   askqs <session>      Bloom passes on three questions for that session (shown one at a time)
//   shot <png>           the cards' area from the screen (DWM's picture) over a grey backdrop
//   shotc <png>          the same over coloured bands (the glass's blur shows)
//   shotw <png>          the same over white (shotk: over black), the brightest and darkest windows behind the glass
//   island <w> <h>       a stand-in for PillTaskbar's island (its window class) at the monitor's top centre, in pixels
//   reisland <gap> <hid> the island's window destroyed and built anew as PillTaskbar does on a setting change: none
//                        for <gap> ms, then made hidden, shown <hid> ms later
//   noisland             the island gone
//   clear <ms> <tol>     for <ms> ms, the cards must not overlap the island (shown) for more than <tol> ms in all

#include <windows.h>
#include <wincodec.h>

#include <stdio.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "addon_protocol.h"
#include "../mod/rc_records.h"
#include <winioctl.h>

namespace {

int g_failures;
std::wstring g_data;
HOOKPROC g_proc;
HANDLE g_loaded, g_unload, g_unloaded;
HMONITOR g_monitor;
int g_display = 0;
int g_size = 100;  // card.size, as the values say (the cards' DIPs are this much larger)

void Check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    fflush(stdout);
    g_failures += !ok;
}

std::wstring Named(PCWSTR format) {
    wchar_t name[96];
    swprintf(name, 96, format, GetCurrentProcessId());
    return name;
}

bool WriteText(const std::wstring& path, const std::string& text) {
    std::wstring temp = path + L".tmp";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written;
    WriteFile(file, text.data(), (DWORD)text.size(), &written, nullptr);
    CloseHandle(file);
    return MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

std::string ReadText(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    std::string text;
    char buffer[4096];
    DWORD read = 0;
    while (ReadFile(file, buffer, sizeof(buffer), &read, nullptr) && read) text.append(buffer, read);
    CloseHandle(file);
    return text;
}

template <typename Done>
bool WaitFor(Done done, DWORD timeoutMs) {
    ULONGLONG end = GetTickCount64() + timeoutMs;
    while (!done()) {
        if (GetTickCount64() > end) return false;
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 15, QS_ALLINPUT);
    }
    return true;
}

void Pump(DWORD ms) {
    WaitFor([] { return false; }, ms);
}

bool IsSet(HANDLE event) {
    return WaitForSingleObject(event, 0) == WAIT_OBJECT_0;
}

bool StateIs(const char* state) {
    std::string json = ReadText(g_data + L"\\" + addon::kRuntimeStateFile);
    return json.find(std::string("\"state\":\"") + state + "\"") != std::string::npos;
}

bool Inject() {
    ResetEvent(g_unload);
    ResetEvent(g_unloaded);
    HHOOK hook = SetWindowsHookExW(WH_GETMESSAGE, g_proc, nullptr, GetCurrentThreadId());
    ULONGLONG nudged = 0;
    bool ok = WaitFor(
        [&] {
            if (GetTickCount64() - nudged >= 200) {
                PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
                nudged = GetTickCount64();
            }
            return IsSet(g_loaded);
        },
        8000);
    UnhookWindowsHookEx(hook);
    return ok;
}

bool Unload(DWORD timeoutMs) {
    SetEvent(g_unload);
    return WaitFor([] { return IsSet(g_unloaded); }, timeoutMs);
}

// This process's own window of a class (on the mod's own thread: found by its class): an installed copy of the add-on
// has windows of the same classes in explorer.
HWND OwnWindow(PCWSTR name) {
    struct Find {
        DWORD pid;
        PCWSTR name;
        HWND found;
    } f{GetCurrentProcessId(), name, nullptr};
    EnumWindows(
        [](HWND h, LPARAM p) -> BOOL {
            auto* f = reinterpret_cast<Find*>(p);
            DWORD pid = 0;
            wchar_t cls[64];
            GetWindowThreadProcessId(h, &pid);
            if (pid != f->pid || !GetClassNameW(h, cls, ARRAYSIZE(cls)) || wcscmp(cls, f->name) != 0) return TRUE;
            f->found = h;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&f));
    return f.found;
}

// The cards' window, and the one under it that holds their shadows and their glass.
HWND Cards() { return OwnWindow(L"RunCardWindow_run-card"); }
HWND Under() { return OwnWindow(L"RunCardUnder_run-card"); }

// Pixels per card DIP: the monitor's scale and card.size.
float Scale() {
    UINT dpi = GetDpiForWindow(Cards());
    return (dpi ? dpi / 96.0f : 1.0f) * float(g_size) / 100.0f;
}

// The i-th card's box in the window, from the window's region (the cards' shapes, top to bottom).
bool CardBox(int i, RECT& out) {
    HWND w = Cards();
    HRGN rgn = CreateRectRgn(0, 0, 0, 0);
    if (!w || GetWindowRgn(w, rgn) == ERROR) {
        DeleteObject(rgn);
        return false;
    }
    DWORD size = GetRegionData(rgn, 0, nullptr);
    std::vector<BYTE> data(size);
    auto* rd = reinterpret_cast<RGNDATA*>(data.data());
    GetRegionData(rgn, size, rd);
    DeleteObject(rgn);
    // Rows of rectangles: join those that touch into cards.
    std::vector<RECT> cards;
    auto* rs = reinterpret_cast<RECT*>(rd->Buffer);
    for (DWORD k = 0; k < rd->rdh.nCount; k++) {
        RECT r = rs[k];
        bool joined = false;
        for (RECT& c : cards)
            if (r.top <= c.bottom + 1 && r.bottom >= c.top - 1 && r.left < c.right && r.right > c.left) {
                UnionRect(&c, &c, &r);
                joined = true;
                break;
            }
        if (!joined) cards.push_back(r);
    }
    std::sort(cards.begin(), cards.end(), [](const RECT& a, const RECT& b) { return a.top < b.top; });
    if (i < 0 || i >= int(cards.size())) return false;
    out = cards[i];
    return true;
}

void PostMouse(UINT msg, WPARAM keys, POINT client) {
    PostMessageW(Cards(), msg, keys, MAKELPARAM(client.x, client.y));
}

// ---- the stand-in Bloom -----------------------------------------------------------------------------------

std::wstring g_pipeName;
std::atomic<HANDLE> g_pipe{nullptr};
std::mutex g_write;
std::vector<std::string> g_heard;
std::mutex g_heardLock;
int g_t3 = -1;  // --t3: the `question` answers still to come without choices (-1: no T3 answers)

void ToCards(const std::string& line);

// What Bloom answers a card's line about a T3 session (--t3): `can`, and `question` with a long question's choices.
void AnswerAsT3(const std::string& line) {
    const std::string key = "\"session\":\"";
    size_t at = line.find(key);
    if (g_t3 < 0 || at == std::string::npos) return;
    at += key.size();
    std::string session = line.substr(at, line.find('"', at) - at);
    if (line.find("\"t\":\"can\"") != std::string::npos) {
        ToCards("{\"t\":\"can\",\"session\":\"" + session + "\",\"say\":true,\"stop\":true}");
    } else if (line.find("\"t\":\"question\"") != std::string::npos) {
        if (g_t3 > 0) {
            g_t3--;
            ToCards("{\"t\":\"question\",\"session\":\"" + session + "\",\"questions\":[]}");
            return;
        }
        ToCards("{\"t\":\"question\",\"session\":\"" + session +
                "\",\"requestId\":\"req-1\",\"questions\":["
                "{\"header\":\"환불\",\"text\":\"이미 나간 청구서의 차액은 어떻게 돌려줄까요? 지난달 청구서 가운데 "
                "반올림이 "
                "달라지는 것이 40건쯤 있고, 금액은 건마다 1센트입니다.\",\"multi\":false,\"choices\":["
                "{\"label\":\"다음 청구서에서 빼기 (추천)\",\"description\":\"다음 달 청구서에 차액만큼 빼는 줄을 한 "
                "줄 넣습니다. "
                "고객이 따로 할 일이 없고, 회계 쪽에서는 월말 대사에 그 줄이 그대로 보입니다. 해지한 고객에게는 다음 "
                "청구서가 "
                "없어서 따로 환불해야 합니다.\"},"
                "{\"label\":\"바로 환불하기\",\"description\":\"결제 수단으로 차액을 바로 돌려보냅니다. 1센트짜리 "
                "환불이 40건쯤 "
                "나가고, 건마다 결제 대행사의 환불 기록과 고객에게 가는 알림 메일이 하나씩 생깁니다. 카드사에 따라 "
                "명세서에 "
                "찍히기까지 며칠이 걸리고, 그동안 문의가 올 수 있습니다. 환불 수수료는 없지만 대행사 화면에서 건별로 "
                "확인해야 "
                "하며, 실패한 환불은 다음 날 다시 시도하고, 세 번 실패하면 담당자에게 알림이 갑니다.\"}]},"
                "{\"header\":\"통화\",\"text\":\"어느 통화부터 적용할까요?\",\"multi\":false,\"choices\":["
                "{\"label\":\"원화\",\"description\":\"\"},{\"label\":\"달러\",\"description\":\"\"}]}]}");
    }
}

// Overlapped: the reading thread and ToCards use the one handle at once.
bool Wait(HANDLE pipe, OVERLAPPED& ov, BOOL started, DWORD& got) {
    if (!started && GetLastError() != ERROR_IO_PENDING) return false;
    return GetOverlappedResult(pipe, &ov, &got, TRUE);
}

DWORD WINAPI Bloom(void*) {
    for (;;) {
        HANDLE p = CreateNamedPipeW(g_pipeName.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE | PIPE_WAIT,
                                    1, 65536, 65536, 0, nullptr);
        if (p == INVALID_HANDLE_VALUE) return 1;
        OVERLAPPED ov{};
        ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        DWORD got = 0;
        BOOL c = ConnectNamedPipe(p, &ov);
        if (!c && GetLastError() != ERROR_PIPE_CONNECTED && !Wait(p, ov, c, got)) {
            CloseHandle(ov.hEvent);
            CloseHandle(p);
            continue;
        }
        g_pipe = p;
        std::string pending;
        char buffer[4096];
        for (;;) {
            ResetEvent(ov.hEvent);
            BOOL r = ReadFile(p, buffer, sizeof(buffer), nullptr, &ov);
            if (!Wait(p, ov, r, got) || !got) break;
            pending.append(buffer, got);
            for (size_t nl; (nl = pending.find('\n')) != std::string::npos;) {
                std::string line = pending.substr(0, nl);
                pending.erase(0, nl + 1);
                printf("card> %s\n", line.c_str());
                fflush(stdout);
                {
                    std::lock_guard<std::mutex> hold(g_heardLock);
                    g_heard.push_back(line);
                }
                AnswerAsT3(line);
            }
        }
        {
            std::lock_guard<std::mutex> hold(g_write);
            g_pipe = nullptr;
        }
        CloseHandle(ov.hEvent);
        CloseHandle(p);
    }
}

void ToCards(const std::string& line) {
    std::lock_guard<std::mutex> hold(g_write);
    HANDLE p = g_pipe;
    if (!p) {
        printf("bloom: no card connected\n");
        return;
    }
    std::string out = line + "\n";
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD wrote = 0;
    BOOL w = WriteFile(p, out.data(), DWORD(out.size()), nullptr, &ov);
    Wait(p, ov, w, wrote);
    CloseHandle(ov.hEvent);
    printf("bloom> %s\n", line.c_str());
    fflush(stdout);
}

bool Heard(const std::string& part) {
    std::lock_guard<std::mutex> hold(g_heardLock);
    for (auto& l : g_heard)
        if (l.find(part) != std::string::npos) return true;
    return false;
}

// ---- pictures ---------------------------------------------------------------------------------------------

bool SavePng(const std::wstring& path, HBITMAP bmp, int w, int h) {
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return false;
    IWICBitmap* bitmap = nullptr;
    bool ok = SUCCEEDED(wic->CreateBitmapFromHBITMAP(bmp, nullptr, WICBitmapIgnoreAlpha, &bitmap));
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    ok = ok && SUCCEEDED(wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
         SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
         SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) &&
         SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(w, h)) && SUCCEEDED(frame->WriteSource(bitmap, nullptr)) &&
         SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
    for (IUnknown* u : {(IUnknown*)frame, (IUnknown*)enc, (IUnknown*)stream, (IUnknown*)bitmap, (IUnknown*)wic})
        if (u) u->Release();
    return ok;
}

// Coloured bands with white and black between, for the glass: what is behind a card shows through it blurred.
LRESULT CALLBACK BandsProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg != WM_PAINT) return DefWindowProcW(h, msg, wp, lp);
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT r;
    GetClientRect(h, &r);
    const COLORREF bands[] = {RGB(30, 79, 140), RGB(244, 241, 234), RGB(224, 122, 58), RGB(20, 22, 27), RGB(90, 170, 110)};
    int bw = 70;
    for (int x = 0, k = 0; x < r.right; x += bw, k++) {
        HBRUSH b = CreateSolidBrush(bands[k % 5]);
        RECT band{x, 0, x + bw, r.bottom};
        FillRect(dc, &band, b);
        DeleteObject(b);
    }
    EndPaint(h, &ps);
    return 0;
}

// What a shot puts behind the cards.
enum class Behind { Grey, Bands, White, Black };

void Redraw();  // (below, with the settings)

// A plain window right under the cards while they are captured, so nothing behind them gets into the picture: grey,
// white or black, or the coloured bands.
HWND Backdrop(const RECT& box, Behind behind = Behind::Grey) {
    auto plain = [](PCWSTR name, COLORREF fill) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hbrBackground = CreateSolidBrush(fill);
        wc.lpszClassName = name;
        return RegisterClassW(&wc);
    };
    static ATOM cls = plain(L"RunCardShotBackdrop", RGB(128, 128, 128));
    static ATOM white = plain(L"RunCardShotWhite", RGB(255, 255, 255));
    static ATOM black = plain(L"RunCardShotBlack", RGB(0, 0, 0));
    static ATOM banded = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = BandsProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"RunCardShotBands";
        return RegisterClassW(&wc);
    }();
    if (!cls || !banded || !white || !black) return nullptr;
    PCWSTR name = behind == Behind::Bands   ? L"RunCardShotBands"
                  : behind == Behind::White ? L"RunCardShotWhite"
                  : behind == Behind::Black ? L"RunCardShotBlack"
                                            : L"RunCardShotBackdrop";
    HWND w = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, name, nullptr, WS_POPUP,
                             box.left, box.top, box.right - box.left, box.bottom - box.top, nullptr, nullptr,
                             GetModuleHandleW(nullptr), nullptr);
    if (!w) return nullptr;
    HWND lowest = Under() ? Under() : Cards();
    SetWindowPos(w, lowest, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    // DWM takes the glass's backdrop anew only when the cards' window shows a new frame: the cards are drawn again
    // (a card at rest shows no frame by itself; a working one's clock gives one a second), then a wait for it.
    Redraw();
    Pump(1200);
    return w;
}

// The region's box with a margin, from the screen as DWM composed it.
bool Shot(const std::wstring& path, Behind behind = Behind::Grey) {
    HWND p = Cards();
    RECT box{}, w{};
    GetWindowRect(p, &w);
    if (GetWindowRgnBox(p, &box) == ERROR || IsRectEmpty(&box)) box = {0, 0, 400, 300};
    // The picture reaches as far as the cards' shadows do (the window under them is cut to that).
    RECT shade{};
    if (Under() && GetWindowRgnBox(Under(), &shade) != ERROR && !IsRectEmpty(&shade)) UnionRect(&box, &box, &shade);
    OffsetRect(&box, w.left, w.top);
    InflateRect(&box, 24, 24);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(g_monitor, &mi);
    IntersectRect(&box, &box, &mi.rcMonitor);
    // The backdrop reaches well past the picture: the glass blurs what is around the card too.
    RECT under = box;
    InflateRect(&under, 96, 96);
    IntersectRect(&under, &under, &mi.rcMonitor);
    HWND backdrop = Backdrop(under, behind);
    int cw = box.right - box.left, ch = box.bottom - box.top;
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, cw, ch);
    HGDIOBJ old = SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, cw, ch, screen, box.left, box.top, SRCCOPY);
    if (backdrop) DestroyWindow(backdrop);
    SelectObject(mem, old);
    bool ok = SavePng(path, bmp, cw, ch);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    printf("shot %dx%d %s\n", cw, ch, ok ? "ok" : "failed");
    fflush(stdout);
    return ok;
}

// ---- the stand-in island: a window of PillTaskbar's island class in this process (the cards look for it here) ----

HWND g_island;
int g_islandW = 0, g_islandH = 0;

void IslandGone() {
    if (g_island) DestroyWindow(g_island);
    g_island = nullptr;
}

// Made as PillTaskbar builds it: hidden, 1x1 at the monitor's top left; then placed, shaped and shown (IslandShow).
void IslandMake() {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        wc.lpszClassName = L"PillTaskbarIsland_test";
        registered = RegisterClassExW(&wc) != 0;
    }
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(g_monitor, &mi);
    g_island = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"PillTaskbarIsland_test", L"", WS_POPUP,
                               mi.rcMonitor.left, mi.rcMonitor.top, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
}

void IslandShow() {
    if (!g_island) return;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(g_monitor, &mi);
    int x = (mi.rcMonitor.left + mi.rcMonitor.right - g_islandW) / 2;
    SetWindowPos(g_island, HWND_TOPMOST, x, mi.rcMonitor.top, g_islandW, g_islandH, SWP_NOACTIVATE);
    SetWindowRgn(g_island, CreateRoundRectRgn(0, 0, g_islandW + 1, g_islandH + 1, g_islandH, g_islandH), FALSE);
    ShowWindow(g_island, SW_SHOWNOACTIVATE);
}

// Whether a card overlaps the island now: the cards' region (their shapes; their paths while they glide) on the screen.
bool CardsOverIsland() {
    HWND w = Cards();
    RECT island{}, win{};
    if (!w || !g_island || !IsWindowVisible(g_island) || !GetWindowRect(g_island, &island) || !GetWindowRect(w, &win))
        return false;
    HRGN rgn = CreateRectRgn(0, 0, 0, 0);
    bool over = false;
    if (GetWindowRgn(w, rgn) != ERROR) {
        OffsetRgn(rgn, win.left, win.top);
        over = RectInRegion(rgn, &island) != FALSE;
    }
    DeleteObject(rgn);
    return over;
}

// For `ms`, how long the cards overlap the island; at most `tolMs` passes.
void Clear(int ms, int tolMs) {
    ULONGLONG t0 = GetTickCount64(), last = t0;
    int overMs = 0;
    long long first = -1, end = -1;
    while (GetTickCount64() - t0 < ULONGLONG(ms)) {
        Pump(20);
        ULONGLONG now = GetTickCount64();
        if (CardsOverIsland()) {
            overMs += int(now - last);
            if (first < 0) first = (long long)(last - t0);
            end = (long long)(now - t0);
        }
        last = now;
    }
    printf("clear: over the island %d ms (first %lld, last %lld)\n", overMs, first, end);
    char what[96];
    snprintf(what, sizeof(what), "the cards keep clear of the island (over it %d ms, at most %d)", overMs, tolMs);
    Check(overMs <= tolMs, what);
}

std::string g_values;
std::wstring g_bloom;  // --bloom: the file the cards read as Bloom's settings.json

std::string g_more;  // what the last `values` step added
int g_redraws = 0;   // a value of no meaning that Redraw changes, so the file differs and the cards read it

void Values(const std::string& more) {
    g_more = more;
    std::string v = "\"$log\": true, \"card.monitor\": \"" + (g_display ? "display" + std::to_string(g_display) : std::string("primary")) +
                    "\", \"$redraw\": " + std::to_string(g_redraws);
    if (!g_values.empty()) v += ", " + g_values;
    if (!more.empty()) v += ", " + more;
    size_t at = v.find("\"card.size\"");
    if (at != std::string::npos) {
        size_t digit = v.find_first_of("0123456789", at);
        g_size = digit == std::string::npos ? 100 : std::clamp(atoi(v.c_str() + digit), 80, 150);
    }
    WriteText(g_data + L"\\" + addon::kValuesFile, "{" + v + "}");
}

// The settings written again, the same but for a counter: the cards read them and draw every card anew.
void Redraw() {
    g_redraws++;
    Values(g_more);
}

std::string Narrow(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string out(n ? n - 1 : 0, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out.data(), n, nullptr, nullptr);
    return out;
}

// The records modes return before COM, a DLL, a window or an input hook. The survey reports totals only.
double CpuMs() {
    FILETIME start{}, exit{}, kernel{}, user{};
    GetThreadTimes(GetCurrentThread(), &start, &exit, &kernel, &user);
    auto units = [](FILETIME f) { return (uint64_t(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
    return double(units(kernel) + units(user)) / 10000;
}

int Survey() {
    LARGE_INTEGER hz{}, begin{}, end{};
    QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&begin);
    rc::records::Store store;
    auto roots = rc::records::Homes();
    store.Discover(roots, true);
    store.Poll(si::store::WallMs(), false);
    QueryPerformanceCounter(&end);
    printf("First look: %.2f ms, %zu roots, %llu bytes\n",
           1000.0 * double(end.QuadPart - begin.QuadPart) / double(hz.QuadPart), roots.size(), store.bytes);
    return 0;
}

int Records(const std::wstring& root) {
    using namespace rc::records;
    if (!CreateDirectoryW(root.c_str(), nullptr)) return 2;
    auto codex = root + L"\\rollouts", omp = root + L"\\messages";
    CreateDirectoryW(codex.c_str(), nullptr);
    CreateDirectoryW(omp.c_str(), nullptr);
    auto first = codex + L"\\rollout-test.jsonl", second = omp + L"\\project.jsonl";
    auto append = [](const std::wstring& path, const std::string& data) {
        std::unique_ptr<void, decltype(&CloseHandle)> file(
            CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr),
            CloseHandle);
        DWORD n = 0;
        return file.get() != INVALID_HANDLE_VALUE &&
               WriteFile(file.get(), data.data(), DWORD(data.size()), &n, nullptr) && n == data.size();
    };
    const Ms now = *si::board::ParseTime("2025-10-11T10:00:12Z");
    auto line = [](std::string body) { return "{\"timestamp\":\"2025-10-11T10:00:02Z\"," + body + "}\n"; };
    auto meta = line(R"("type":"session_meta","payload":{"id":"alpha","cwd":"C:/paper"})");
    auto start = line(R"("type":"event_msg","payload":{"type":"task_started"})");
    auto done = line(R"("type":"event_msg","payload":{"type":"task_complete"})");
    auto head = line(R"("type":"session","id":"beta","version":3,"cwd":"C:/paper")");
    auto user = line(R"("type":"message","message":{"role":"user","content":"Private draft words"})");
    auto stop = line(R"("type":"message","message":{"role":"assistant","stopReason":"aborted"})");
    auto same = [](const si::Snapshot& snap, size_t n, bool finished) {
        return snap.sessions.size() == n && std::all_of(snap.sessions.begin(), snap.sessions.end(), [&](auto& v) {
                   return v.map.turnEndedAt.has_value() == finished;
               });
    };
    {
        const auto piHome = root + L"\\.pi\\agent\\sessions", main = root + L"\\.omp\\agent\\sessions";
        const auto profile = root + L"\\.omp\\profiles\\test\\agent\\sessions";
        const auto alternate = root + L"\\alt\\profiles\\second\\agent\\sessions";
        const auto custom = root + L"\\custom\\sessions", direct = root + L"\\direct";
        for (auto& dir : {piHome + L"\\--project--", main, profile, alternate, custom, direct})
            std::filesystem::create_directories(dir);
        std::map<std::wstring, std::wstring> env{{L"USERPROFILE", root},
                                                 {L"PI_CONFIG_DIR", L"alt"},
                                                 {L"PI_CODING_AGENT_DIR", L"~/custom"},
                                                 {L"PI_CODING_AGENT_SESSION_DIR", direct}};
        auto homes = Homes([&](const wchar_t* key) { return env[key]; });
        Check(homes.size() == 6 && homes.at(PathKey(main)) == &kMessages && homes.at(PathKey(profile)) == &kMessages &&
                  homes.at(PathKey(alternate)) == &kMessages && homes.at(PathKey(piHome)) == &kPi &&
                  homes.at(PathKey(custom)) == &kPi && homes.at(PathKey(direct)) == &kPi,
              "pi default and overrides, omp default and both profile trees");
        env[L"PI_CODING_AGENT_SESSION_DIR"] = alternate;
        auto overlap = Homes([&](const wchar_t* key) { return env[key]; });
        Check(overlap.size() == 5 && overlap.at(PathKey(alternate)) == &kMessages,
              "a shared override does not relabel an omp profile");
        auto kept = root + L"\\kept", other = root + L"\\alt\\flat";
        std::filesystem::create_directories(kept);
        std::filesystem::create_directories(other);
        auto settings = root + L"\\.pi\\agent\\settings.json";
        auto customSettings = root + L"\\custom\\settings.json";
        Check(append(settings, R"({"sessionDir":"~/kept","other":{"sessionDir":"~/wrong"}})") &&
                  append(customSettings, R"({"sessionDir":" ~/alt/flat/ "})"),
              "independent settings in the standard and custom pi agent folders");
        auto configured = Homes([&](const wchar_t* key) { return env[key]; });
        Check(configured.size() == overlap.size() + 2 && configured.at(PathKey(kept)) == &kPi &&
                  configured.at(PathKey(other)) == &kMessages && configured.at(PathKey(custom)) == &kPi,
              "settings add a local root without masking the defaults or the omp tree");
        Check(append(settings, "{") && append(customSettings, std::string(si::store::kSettingsMax, ' ')) &&
                  Homes([&](const wchar_t* key) { return env[key]; }) == overlap,
              "malformed or oversized settings do not add a root");
        Check(LocalPath(L"\\\\server\\share\\sessions", root).empty() && LocalPath(L"relative", root).empty() &&
                  LocalPath(L"C:\\", root).empty() && LocalPath(L"~/../elsewhere", root).empty() &&
                  LocalPath(std::wstring(L"~/kept\0hidden", 13), root).empty(),
              "nonlocal, relative, root and ambiguous paths are not followed");
        auto path = piHome + L"\\--project--\\different-name.jsonl";
        auto newer = line(R"("type":"title","source":"user","title":"latest")");
        Check(append(path, head + user) && append(main + L"\\main.jsonl", head + user) &&
                  append(profile + L"\\copy.jsonl", newer + head + user),
              "two providers and a resumed copy in an omp profile");
        std::filesystem::last_write_time(main + L"\\main.jsonl",
                                         std::filesystem::file_time_type::clock::now() - std::chrono::minutes(1));
        Store messages;
        messages.Discover(homes, true);
        auto both = messages.Poll(now, false);
        Check(same(both, 2, false) && both.sessions[0].id == "beta" && both.sessions[1].id == "beta" &&
                  both.sessions[0].company == "omp" && both.sessions[0].title == L"latest" &&
                  both.sessions[1].company == "pi",
              "a raw id can belong to both providers; one newest copy per provider");
        auto slot = newer;
        slot.replace(slot.find("latest"), 6, "second");
        {
            std::unique_ptr<void, decltype(&CloseHandle)> file(
                CreateFileW((profile + L"\\copy.jsonl").c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                            0, nullptr),
                CloseHandle);
            DWORD n = 0;
            if (file.get() == INVALID_HANDLE_VALUE ||
                !WriteFile(file.get(), slot.data(), DWORD(slot.size()), &n, nullptr) || n != slot.size())
                return 2;
        }
        Check(append(profile + L"\\copy.jsonl", user) && messages.Poll(now, false).sessions.at(0).title == L"second",
              "omp's title slot can change while the file grows");
        Roots piOnly{{PathKey(piHome), &kPi}};
        messages.Discover(piOnly, true);
        auto live = messages.Poll(now, false);
        auto prior = messages.bytes;
        Check(same(live, 1, false) && same(messages.Poll(now + 240000, false), 1, false) && messages.bytes == prior,
              "a long pi tool stays live without rereading the transcript");
        auto quit =
            std::unique_ptr<void, decltype(&CloseHandle)>(CreateEventW(nullptr, TRUE, FALSE, nullptr), CloseHandle);
        auto changed = [&] {
            if (!messages.Wait(quit.get(), GetTickCount64() + 1500, false)) return si::Snapshot{};
            if (messages.Changes()) messages.Discover(piOnly, true);
            return messages.Poll(now, false);
        };
        Check(append(path, stop.substr(0, stop.size() - 1)) && same(changed(), 1, false) && append(path, "\n") &&
                  same(changed(), 1, true) && messages.bytes == prior + stop.size(),
              "pi watcher commits a split ending exactly once");
        auto replacement = head + user + stop;
        replacement.replace(replacement.find("beta"), 4, "next");
        {
            std::unique_ptr<void, decltype(&CloseHandle)> f(
                CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr),
                CloseHandle);
            DWORD n = 0;
            FILETIME changedAt{};
            GetSystemTimeAsFileTime(&changedAt);
            changedAt.dwLowDateTime ^= 0x100000;
            if (f.get() == INVALID_HANDLE_VALUE ||
                !WriteFile(f.get(), replacement.data(), DWORD(replacement.size()), &n, nullptr) ||
                !SetFileTime(f.get(), nullptr, nullptr, &changedAt))
                return 2;
        }
        auto replaced = changed();
        Check(same(replaced, 1, true) && replaced.sessions.front().id == "next",
              "a same-size rewrite does not keep the old pi id");
        // On a bounded first read the old turn ended in the head and the newer user message is in the gap.
        auto middle = std::string(96 * 1024, ' ') + "\n" + user + std::string(400 * 1024, ' ') + "\n";
        auto call = line(
            R"("type":"message","message":{"role":"assistant","stopReason":"toolUse","content":[{"type":"toolCall","id":"n","name":"read"}]})");
        Store resumed;
        Check(append(path, middle + call), "a pi turn resumed past the first-read limit");
        resumed.Discover(piOnly, false);
        auto tail = resumed.Poll(now, false);
        Check(same(tail, 1, false) && tail.sessions.front().map.entries.size() == 1 && resumed.bytes <= 448 * 1024,
              "a finished header turn cannot hide a new tool in a large pi file");
        auto large = user;
        large.replace(large.find("Private draft words"), 19, std::string(70000, 'x'));
        auto named = line(R"("type":"session_info","name":"Payment page")");
        auto late = root + L"\\late";
        std::filesystem::create_directories(late);
        if (!append(late + L"\\late.JSONL", head + named + large + user)) return 2;
        Store longOpening;
        longOpening.Discover({{late, &kPi}}, false);
        auto hidden = longOpening.Poll(now, false);
        Check(same(hidden, 1, false) && hidden.sessions.front().title.empty(),
              "a later user message cannot stand in for an oversized opening");
        auto previous = kept + L"\\old.jsonl", last = kept + L"\\new.jsonl";
        auto later = user;
        later.replace(later.find("10:00:02"), 8, "10:00:06");
        Check(append(previous, head + later) && append(last, head + user + stop), "a newer copy closed the turn");
        std::filesystem::last_write_time(previous,
                                         std::filesystem::file_time_type::clock::now() - std::chrono::minutes(1));
        Store copies;
        copies.Discover({{kept, &kPi}}, false);
        Check(same(copies.Poll(now, false), 1, true) && copies.Poll(now + kKeepDone, false).sessions.empty() &&
                  copies.Poll(now + kKeepDone + 1000, false).sessions.empty(),
              "a copy with a later event but an older write cannot undo or outlive a stop");

        auto original = other + L"\\original.jsonl", moved = other + L"\\moved.jsonl";
        std::string continuation =
            R"({"timestamp":"2025-10-11T10:00:04Z","type":"session","id":"next","parentSession":"beta","continuationOf":"beta"})";
        Check(append(original, head + user) && append(moved, continuation + "\n" + user + call),
              "omp copied a running turn to a new session");
        Store transfer;
        transfer.Discover({{other, &kMessages}}, false);
        auto only = transfer.Poll(now, false);
        Check(same(only, 1, false) && only.sessions.front().id == "next",
              "the continued turn owns one card under the new id");
        auto reminder = line(R"("type":"message","message":{"role":"user","synthetic":true})");
        reminder.replace(reminder.find("10:00:02"), 8, "10:00:05");
        Check(append(original, reminder) && same(transfer.Poll(now, false), 1, false),
              "an internal reminder cannot reclaim the transferred turn");
        auto end = line(R"("type":"message","message":{"role":"assistant","stopReason":"stop"})");
        end.replace(end.find("10:00:02"), 8, "10:00:08");
        Check(append(moved, end) && same(transfer.Poll(now, false), 1, true) && append(original, later) &&
                  transfer.Poll(now, false).sessions.size() == 2,
              "the old id can start a different turn but not repeat the completion");
    }
    Check(append(first, meta + start) && append(second, head + user), "invented records");
    Store reader;
    Roots roots{{codex, &kRollout}, {omp, &kMessages}};
    reader.Discover(roots, false);
    auto poll = [&] { return reader.Poll(now, false); };
    Check(same(poll(), 2, false), "both running");
    uint64_t cold = reader.bytes;
    poll();
    Check(reader.bytes == cold, "unchanged records cost no read");
    append(first, done.substr(0, done.size() - 1));
    append(second, stop.substr(0, stop.size() - 1));
    Check(same(poll(), 2, false), "a complete object without a newline still waits");
    append(first, "\n");
    append(second, "\n");
    auto ended = poll();
    Check(same(ended, 2, true) && !ended.sessions[0].map.turnAborted && ended.sessions[1].map.turnAborted,
          "only the completed turn is done");
    Check(reader.bytes == cold + done.size() + stop.size(), "partial bytes consumed once");
    auto huge = std::string(9 * 1024 * 1024, 'q');
    append(first, "bad json\n{\"padding\":\"" + huge + "\"," + start.substr(1));
    append(second, "{\"padding\":\"" + huge + "\"," + user.substr(1));
    // Resuming a recently finished log does not require a directory or last-write notification.
    for (int i = 0; i < 4; i++) Check(same(poll(), 2, true), "still in long strings");
    Check(same(poll(), 2, false), "both long lines committed at their newlines after broken input");
    auto giant = codex + L"\\rollout-large.jsonl";
    {
        HANDLE file = CreateFileW(giant.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return 2;
        DWORD n = 0;
        DeviceIoControl(file, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &n, nullptr);
        auto header = line(R"("type":"session_meta","payload":{"id":"big"})");
        WriteFile(file, header.data(), DWORD(header.size()), &n, nullptr);
        LARGE_INTEGER where{};
        where.QuadPart = 256 * 1024 * 1024;
        SetFilePointerEx(file, where, nullptr, FILE_BEGIN);
        std::string tail = "\n" + start;
        WriteFile(file, tail.data(), DWORD(tail.size()), &n, nullptr);
        CloseHandle(file);
    }
    uint64_t prior = reader.bytes;
    reader.Discover(roots, false);
    Check(same(poll(), 3, false) && reader.bytes - prior <= 448 * 1024, "256 MiB record has a bounded first read");
    prior = reader.bytes;
    auto step =
        line(R"("type":"response_item","payload":{"type":"function_call","name":"exec_command","call_id":"c"})") +
        line(R"("type":"response_item","payload":{"type":"function_call_output","call_id":"c"})");
    constexpr int rounds = 2000;
    double cpu = 0;
    for (int i = 0; i < rounds; i++) {
        if (!append(giant, step)) return 2;
        double t = CpuMs();
        poll();
        cpu += CpuMs() - t;
    }
    printf("Reader CPU %.2f ms for %d append/poll cycles, %llu bytes\n", cpu, rounds, reader.bytes - prior);
    Check(reader.bytes - prior == step.size() * rounds, "only the appended bytes");
    reader.Discover({}, false);
    Check(poll().sessions.empty(), "vanished folders forgotten");
    return g_failures ? 1 : 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc == 2 && std::wstring_view(argv[1]) == L"--survey") return Survey();
    if (argc == 3 && std::wstring_view(argv[1]) == L"--records") return Records(argv[2]);
    if (argc < 4) {
        fwprintf(stderr, L"usage: run-host <runtime dll> <mod dll> <data folder> [options] [steps]\n");
        return 2;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g_data = argv[3];
    CreateDirectoryW(g_data.c_str(), nullptr);
    DeleteFileW((g_data + L"\\" + addon::kRuntimeStateFile).c_str());
    DeleteFileW((g_data + L"\\" + addon::kRuntimeLog).c_str());
    int i = 4;
    for (; i + 1 < argc && argv[i][0] == L'-'; i += 2) {
        std::wstring k = argv[i];
        if (k == L"--root") SetEnvironmentVariableW(L"RUN_CARD_ROOT", argv[i + 1]);
        else if (k == L"--values") g_values = Narrow(argv[i + 1]);
        else if (k == L"--t3") g_t3 = _wtoi(argv[i + 1]);
        else if (k == L"--bloom") {
            g_bloom = argv[i + 1];
            SetEnvironmentVariableW(L"RUN_CARD_BLOOM", g_bloom.c_str());
        }
    }
    SetEnvironmentVariableW(L"RUN_CARD_TEST", L"1");
    std::wstring pipe = L"RunCardTest." + std::to_wstring(GetCurrentProcessId());
    SetEnvironmentVariableW(L"RUN_CARD_PIPE", pipe.c_str());
    g_pipeName = L"\\\\.\\pipe\\" + pipe;
    CloseHandle(CreateThread(nullptr, 0, Bloom, nullptr, 0, nullptr));

    // The monitor above the main one (this PC's upper monitor), else another, else the main one; by its number.
    struct Pick {
        HMONITOR primary, best;
        LONG top;
    } pick{MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), nullptr, 0};
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR m, HDC, LPRECT r, LPARAM p) -> BOOL {
            auto* k = reinterpret_cast<Pick*>(p);
            if (m != k->primary && (!k->best || r->top < k->top)) {
                k->best = m;
                k->top = r->top;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&pick));
    g_monitor = pick.best ? pick.best : pick.primary;
    MONITORINFOEXW mx{};
    mx.cbSize = sizeof(mx);
    GetMonitorInfoW(g_monitor, &mx);
    const wchar_t* digits = mx.szDevice + wcslen(mx.szDevice);
    while (digits > mx.szDevice && digits[-1] >= L'0' && digits[-1] <= L'9') digits--;
    g_display = pick.best ? _wtoi(digits) : 0;
    printf("monitor %ls (display %d)\n", mx.szDevice, g_display);
    Values("");

    HANDLE configMap = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(addon::Config),
                                          Named(addon::kConfigMapping).c_str());
    auto* config = static_cast<addon::Config*>(MapViewOfFile(configMap, FILE_MAP_ALL_ACCESS, 0, 0, 0));
    *config = {};
    config->size = sizeof(addon::Config);
    config->protocol = addon::kProtocol;
    config->flags = addon::kConfigLog;
    config->hostPid = GetCurrentProcessId();
    lstrcpynW(config->version, addon::kVersion, 32);
    lstrcpynW(config->dataDir, g_data.c_str(), 1024);
    GetFullPathNameW(argv[2], 1024, config->modPath, nullptr);
    g_loaded = CreateEventW(nullptr, TRUE, FALSE, Named(addon::kLoadedEvent).c_str());
    g_unload = CreateEventW(nullptr, TRUE, FALSE, Named(addon::kUnloadEvent).c_str());
    g_unloaded = CreateEventW(nullptr, TRUE, FALSE, Named(addon::kUnloadedEvent).c_str());

    HMODULE runtime = LoadLibraryW(argv[1]);
    g_proc = reinterpret_cast<HOOKPROC>(runtime ? GetProcAddress(runtime, addon::kHookProcName) : nullptr);
    if (!g_proc) {
        printf("FAIL runtime exports the hook procedure\n");
        return 1;
    }
    std::wstring mod = config->modPath;
    Check(Inject(), "runtime loaded");
    Check(WaitFor([] { return StateIs("running"); }, 10000), "runtime-state running");
    Check(WaitFor([] { return Cards() != nullptr; }, 5000), "the cards' window is up");
    Check(WaitFor([] { return Heard("\"t\":\"hello\""); }, 6000), "the cards said hello to Bloom");
    Pump(600);

    POINT cursorWas{};
    bool cursorSaved = false;
    for (; i < argc; i++) {
        std::wstring s = argv[i];
        auto arg = [&](int k) { return i + k < argc ? std::wstring(argv[i + k]) : std::wstring(); };
        if (s == L"wait") Pump(_wtoi(arg(1).c_str())), i++;
        else if (s == L"values") Values(Narrow(arg(1))), i++, Pump(500);
        else if (s == L"under") {
            bool want = arg(1) == L"1";
            HWND under = Under();
            if (!want) {
                Check(!under && !GetWindow(Cards(), GW_OWNER), "no glass window; the cards' window is on its own");
            } else {
                bool below = false;
                for (HWND w = Cards(); w && !below; w = GetWindow(w, GW_HWNDNEXT)) below = w == under;
                RECT a{}, b{};
                GetWindowRect(Cards(), &a);
                GetWindowRect(under, &b);
                Check(under && below && GetWindow(Cards(), GW_OWNER) == under && EqualRect(&a, &b) && IsWindowVisible(under),
                      "the glass window is under the cards' window, as large, and owns it");
                Check((GetWindowLongPtrW(under, GWL_EXSTYLE) & (WS_EX_TRANSPARENT | WS_EX_LAYERED)) == (WS_EX_TRANSPARENT | WS_EX_LAYERED),
                      "the glass window lets clicks through");
            }
            i++;
        } else if (s == L"bloom") {
            // The cards look at the file's time at their tick (a second while there are cards).
            Check(!g_bloom.empty() && WriteText(g_bloom, Narrow(arg(1))), "Bloom's settings written");
            Pump(1600);
            i++;
        }
        else if (s == L"point") {
            RECT r;
            if (CardBox(_wtoi(arg(1).c_str()), r)) PostMouse(WM_MOUSEMOVE, 0, {r.left + 60, r.top + int(19 * Scale())});
            else printf("no card %ls\n", arg(1).c_str());
            Pump(400);
            i++;
        } else if (s == L"hover") {
            // The real cursor over card n's header (a posted move would be undone by the card's own check of the
            // cursor); put back when the steps end.
            RECT r;
            if (!cursorSaved) cursorSaved = GetCursorPos(&cursorWas);
            if (CardBox(_wtoi(arg(1).c_str()), r)) {
                POINT at{r.left + 60, r.top + int(19 * Scale())};
                ClientToScreen(Cards(), &at);
                SetCursorPos(at.x, at.y);
            } else {
                printf("no card %ls\n", arg(1).c_str());
            }
            Pump(500);
            i++;
        } else if (s == L"hoverat") {
            // The real cursor at dx/dy DIPs from card n's top left (put back when the steps end).
            RECT r;
            if (!cursorSaved) cursorSaved = GetCursorPos(&cursorWas);
            if (CardBox(_wtoi(arg(1).c_str()), r)) {
                POINT at{r.left + int(_wtoi(arg(2).c_str()) * Scale()), r.top + int(_wtoi(arg(3).c_str()) * Scale())};
                ClientToScreen(Cards(), &at);
                SetCursorPos(at.x, at.y);
            }
            Pump(500);
            i += 3;
        } else if (s == L"close-open") {
            // Right-click the first open card (a finished one closes by hand).
            RECT r;
            int k = 0;
            while (CardBox(k, r) && r.bottom - r.top < int(60 * Scale())) k++;
            if (CardBox(k, r)) {
                printf("right-click card %d\n", k);
                PostMouse(WM_MOUSEMOVE, 0, {r.left + 60, r.top + 19});
                PostMouse(WM_RBUTTONUP, 0, {r.left + 60, r.top + 19});
            } else {
                printf("no open card\n");
            }
            Pump(400);
        } else if (s == L"where") {
            // The cards' boxes in the work area (the window covers it), in pixels.
            RECT win{}, r;
            GetClientRect(Cards(), &win);
            printf("area %ldx%ld:", win.right, win.bottom);
            for (int k = 0; CardBox(k, r); k++) printf(" [%ld,%ld %ldx%ld]", r.left, r.top, r.right - r.left, r.bottom - r.top);
            printf("\n");
            fflush(stdout);
        } else if (s == L"visible" || s == L"question-visible") {
            std::string id = "visible-" + std::to_string(i);
            std::string request = s == L"question-visible" ? ",\"requestId\":\"" + Narrow(arg(6)) + "\"" : "";
            ToCards("{\"t\":\"visible\",\"id\":\"" + id + "\",\"session\":\"" + Narrow(arg(1)) + "\",\"phase\":\"" +
                    Narrow(arg(2)) + "\",\"pid\":" + Narrow(arg(3)) + ",\"since\":" + Narrow(arg(4)) + request + "}");
            std::string receipt = "\"id\":\"" + id + "\",\"visible\":" + (arg(5) == L"1" ? "true" : "false");
            Check(WaitFor([&] { return Heard(receipt); }, 700), ("card receipt " + receipt).c_str());
            i += s == L"question-visible" ? 6 : 5;
        } else if (s == L"show") {
            ShowWindow(Cards(), arg(1) == L"1" ? SW_SHOWNOACTIVATE : SW_HIDE);
            i++;
            Pump(100);
        } else if (s == L"heard") {
            Check(Heard(Narrow(arg(1))), ("Bloom heard " + Narrow(arg(1))).c_str());
            i++;
        } else if (s == L"away") {
            if (cursorSaved) SetCursorPos(cursorWas.x, cursorWas.y);
            else PostMessageW(Cards(), WM_MOUSELEAVE, 0, 0);
            Pump(700);
        } else if (s == L"click" || s == L"move") {
            RECT r;
            if (CardBox(_wtoi(arg(1).c_str()), r)) {
                float sc = Scale();
                int dy = _wtoi(arg(3).c_str());
                POINT at{r.left + int(_wtoi(arg(2).c_str()) * sc), dy < 0 ? r.bottom + int(dy * sc) : r.top + int(dy * sc)};
                PostMouse(WM_MOUSEMOVE, 0, at);
                if (s == L"click") {
                    PostMouse(WM_LBUTTONDOWN, MK_LBUTTON, at);
                    PostMouse(WM_LBUTTONUP, 0, at);
                }
            }
            Pump(400);
            i += 3;
        } else if (s == L"ask") {
            ToCards("{\"t\":\"ask\",\"id\":\"a1\",\"session\":\"" + Narrow(arg(1)) +
                    "\",\"pid\":0,\"tool\":\"Bash\",\"body\":\"command: git push origin fix/proration-rounding\\ndescription: "
                    "Push the fix\"}");
            Pump(500);
            Check(Heard("\"t\":\"shown\""), "the card showed the request");
            i++;
        } else if (s == L"askq") {
            ToCards("{\"t\":\"ask\",\"id\":\"q1\",\"session\":\"" + Narrow(arg(1)) +
                    "\",\"pid\":0,\"tool\":\"AskUserQuestion\",\"body\":\"\",\"questions\":[{\"header\":\"반올림\",\"text\":\"일할 "
                    "계산 금액은 어떻게 반올림할까요?\",\"multi\":false,\"choices\":[{\"label\":\"센트 단위 반올림 "
                    "(추천)\",\"description\":\"지금 청구서와 같습니다\"},{\"label\":\"내림\",\"description\":\"\"}]}]}");
            Pump(500);
            i++;
        } else if (s == L"askqs") {
            ToCards("{\"t\":\"ask\",\"id\":\"q3\",\"session\":\"" + Narrow(arg(1)) +
                    "\",\"pid\":0,\"tool\":\"AskUserQuestion\",\"body\":\"\",\"questions\":["
                    "{\"header\":\"반올림\",\"text\":\"일할 계산 금액은 어떻게 반올림할까요?\",\"multi\":false,\"choices\":["
                    "{\"label\":\"센트 단위 반올림 (추천)\",\"description\":\"지금 청구서와 같습니다\"},{\"label\":\"내림\","
                    "\"description\":\"\"}]},"
                    "{\"header\":\"통화\",\"text\":\"어느 통화부터 적용할까요?\",\"multi\":true,\"choices\":["
                    "{\"label\":\"원화\",\"description\":\"\"},{\"label\":\"달러\",\"description\":\"\"}]},"
                    "{\"header\":\"적용 시점\",\"text\":\"언제부터 바꿀까요?\",\"multi\":false,\"choices\":["
                    "{\"label\":\"다음 달부터\",\"description\":\"\"},{\"label\":\"바로\",\"description\":\"\"}]}]}");
            Pump(500);
            i++;
        } else if (s == L"shot" || s == L"shotc" || s == L"shotw" || s == L"shotk") {
            Shot(arg(1), s == L"shotc"   ? Behind::Bands
                         : s == L"shotw" ? Behind::White
                         : s == L"shotk" ? Behind::Black
                                         : Behind::Grey);
            i++;
        } else if (s == L"island") {
            IslandGone();
            g_islandW = _wtoi(arg(1).c_str());
            g_islandH = _wtoi(arg(2).c_str());
            IslandMake();
            IslandShow();
            i += 2;
        } else if (s == L"reisland") {
            IslandGone();
            Pump(_wtoi(arg(1).c_str()));
            IslandMake();
            Pump(_wtoi(arg(2).c_str()));
            IslandShow();
            i += 2;
        } else if (s == L"noisland") {
            IslandGone();
        } else if (s == L"clear") {
            Clear(_wtoi(arg(1).c_str()), _wtoi(arg(2).c_str()));
            i += 2;
        } else {
            fwprintf(stderr, L"unknown step %ls\n", s.c_str());
            break;
        }
    }

    if (cursorSaved) SetCursorPos(cursorWas.x, cursorWas.y);
    IslandGone();
    Check(Unload(10000), "unloaded");
    Check(Cards() == nullptr, "the cards' window is gone");
    Check(Under() == nullptr, "no glass window is left");
    Check(GetModuleHandleW(mod.c_str()) == nullptr, "mod DLL unmapped");
    Check(WaitFor([] { return StateIs("stopped"); }, 3000), "runtime-state stopped");
    printf("%d failure(s)\n", g_failures);
    if (g_failures) printf("---- runtime.log\n%s\n", ReadText(g_data + L"\\" + addon::kRuntimeLog).c_str());
    return g_failures;
}
