// SPDX-License-Identifier: GPL-3.0-only
//
// Run card: PillTaskbar's taskbar as a program of its own (PillBar.exe), which draws nothing in explorer. It has one
// pill a monitor and up to three islands along the same edge, each a window; an auto-hiding pill slides past the edge
// and is hidden there while the islands show. Only windows of that program run from Bloom's add-on folder count: a
// window class is a name anyone may use. Everything here is read without a message to a window, so a program that
// hangs never holds the cards' thread.

#pragma once

#include <windows.h>
#include <shellscalingapi.h>

#include <algorithm>
#include <cwchar>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rc_place.h"

namespace rc::own {

inline constexpr wchar_t kPillClass[] = L"PillTaskbar.Own.Pill";
inline constexpr wchar_t kIslandClass[] = L"PillTaskbar.Own.Island";
// On a pill: its monitor. A pill sliding away lies over the monitor past its edge, if there is one.
inline constexpr wchar_t kMonitorProp[] = L"TaskbarMonitor";
// On its never shown window of Windows' taskbar class, which only passes messages on.
inline constexpr wchar_t kForwarderProp[] = L"PillTaskbar.Own";

// Whether `path` is <folder>\<version>\PillBar.exe; `folder` is the add-on's own, where Bloom keeps the copies it runs.
inline bool IsProgram(std::wstring_view path, std::wstring_view folder) {
    constexpr std::wstring_view kProgram = L"\\PillBar.exe";
    auto same = [](std::wstring_view a, std::wstring_view b) {
        return CompareStringOrdinal(a.data(), int(a.size()), b.data(), int(b.size()), TRUE) == CSTR_EQUAL;
    };
    if (folder.empty() || path.size() <= folder.size() + 1 + kProgram.size()) return false;
    if (!same(path.substr(0, folder.size()), folder) || path[folder.size()] != L'\\') return false;
    if (!same(path.substr(path.size() - kProgram.size()), kProgram)) return false;
    std::wstring_view version = path.substr(folder.size() + 1, path.size() - folder.size() - 1 - kProgram.size());
    return version.find_first_of(L"\\/") == version.npos;
}

inline const std::wstring& Folder() {
    static const std::wstring folder = [] {
        wchar_t local[MAX_PATH];
        DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, ARRAYSIZE(local));
        return n && n < ARRAYSIZE(local) ? std::wstring(local, n) + L"\\Bloom\\addons\\pill-taskbar" : std::wstring();
    }();
    return folder;
}

// Whose windows count, asked once a process: one of these lives for a single look through the windows, as a process
// number may be another program's later.
class Trust {
public:
    bool Of(HWND window) {
        DWORD pid = 0;
        if (!GetWindowThreadProcessId(window, &pid) || !pid) return false;
        for (const auto& [known, ok] : seen_)
            if (known == pid) return ok;
        bool ok = false;
        if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            wchar_t path[1024];
            DWORD n = ARRAYSIZE(path);
            ok = QueryFullProcessImageNameW(process, 0, path, &n) && IsProgram({path, n}, Folder());
            CloseHandle(process);
        }
        seen_.push_back({pid, ok});
        return ok;
    }

private:
    std::vector<std::pair<DWORD, bool>> seen_;
};

inline HWND PillOn(HMONITOR monitor, Trust& trust) {
    for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, kPillClass, nullptr));)
        if (GetPropW(w, kMonitorProp) == HANDLE(monitor) && trust.Of(w)) return w;
    return nullptr;
}

// The pills of `monitor` and every island, shown or not. An island always lies on its own monitor, so its place tells
// whose it is.
inline std::vector<HWND> Find(HMONITOR monitor) {
    std::vector<HWND> found;
    Trust trust;
    for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, kPillClass, nullptr));)
        if (GetPropW(w, kMonitorProp) == HANDLE(monitor) && trust.Of(w)) found.push_back(w);
    for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, kIslandClass, nullptr));)
        if (trust.Of(w)) found.push_back(w);
    std::sort(found.begin(), found.end());  // not in the order they lie over each other, which changes
    return found;
}

// The edge of the monitor a pill or an island is on, also while it is past it (px; `reach`: how far off the edge it may
// float). A long pill comes as near to the edges at its ends as to its own, so its shape goes first.
inline Edge EdgeAt(RECT r, RECT mon, int reach) {
    const LONG left = r.left - mon.left, right = mon.right - r.right, top = r.top - mon.top,
               bottom = mon.bottom - r.bottom;
    const Edge across = std::min(left, right) > reach ? Edge::None : left <= right ? Edge::Left : Edge::Right;
    const Edge along = std::min(top, bottom) > reach ? Edge::None : top < bottom ? Edge::Top : Edge::Bottom;
    const bool tall = r.bottom - r.top > r.right - r.left;
    return tall ? (across != Edge::None ? across : along) : (along != Edge::None ? along : across);
}

// The box carried a pixel past the edge it is on: rc::EdgeOf, which takes the nearest edge, names that one.
inline RECT ToEdge(RECT r, RECT mon, Edge edge) {
    switch (edge) {
        case Edge::Left:
            r.left = mon.left - 1;
            break;
        case Edge::Right:
            r.right = mon.right + 1;
            break;
        case Edge::Top:
            r.top = mon.top - 1;
            break;
        case Edge::Bottom:
            r.bottom = mon.bottom + 1;
            break;
        case Edge::None:
            break;
    }
    return r;
}

inline int Reach(HMONITOR monitor) {
    UINT x = 96, y = 96;
    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &x, &y);
    return MulDiv(int(kAlongEdge), int(x), 96);
}

// Whether the taskbar in use on `monitor` lies along its top: the pill where this program has one there, else Windows'.
inline bool TaskbarAtTop(HMONITOR monitor) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    Trust trust;
    RECT r{};
    HWND pill = PillOn(monitor, trust);
    // Just made, it is a pixel wide and not placed yet.
    if (pill && GetMonitorInfoW(monitor, &mi) && GetWindowRect(pill, &r) && r.right - r.left > 1)
        return EdgeAt(r, mi.rcMonitor, Reach(monitor)) == Edge::Top;
    return rc::TaskbarAtTop(monitor);
}

}  // namespace rc::own
