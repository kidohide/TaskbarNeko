#pragma once

#include <windows.h>
#include <dwmapi.h>
#include <algorithm>

namespace cat {
inline bool coversMonitor(const RECT& frame, const RECT& screen) {
    return frame.left <= screen.left && frame.top <= screen.top &&
           frame.right >= screen.right && frame.bottom >= screen.bottom;
}

inline bool onScreenTaskbar(const RECT& bounds, const RECT& screen) {
    const LONG width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
    // Auto-hide can leave a thin strip visible, even on a vertically stacked desktop.
    return width > 0 && height > 0 &&
           PtInRect(&screen, {bounds.left + width / 2, bounds.top + height / 2});
}

struct TaskbarLayout {
    RECT bounds{};

    LONG width() const { return bounds.right - bounds.left; }
    LONG height() const { return bounds.bottom - bounds.top; }
    bool vertical() const { return height() > width(); }

    // The short axis fixes the image width on a side bar, height otherwise.
    int imageExtent() const {
        return std::max(1, vertical() ? MulDiv(width(), 9, 10) : MulDiv(height(), 4, 5));
    }

    LONG travel(SIZE size) const {
        return std::max(0L, vertical() ? height() - size.cy : width() - size.cx);
    }

    LONG offset(POINT position) const {
        return vertical() ? position.y - bounds.top : position.x - bounds.left;
    }

    POINT place(SIZE size, LONG distance) const {
        distance = std::clamp(distance, 0L, travel(size));
        if (vertical()) return {bounds.left + (width() - size.cx) / 2, bounds.top + distance};
        return {bounds.left + distance, bounds.top + (height() - size.cy) / 2};
    }
};

inline bool cloaked(HWND window) {
    DWORD flags = 0;
    return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &flags, sizeof flags)) && flags;
}

inline bool fullscreenAboveTaskbar(HWND tray, HWND widget, const RECT& screen) {
    // A fullscreen window can remain open behind the raised taskbar, or on
    // another monitor when focus changes. Only windows above this tray count.
    for (HWND w = GetWindow(tray, GW_HWNDPREV); w; w = GetWindow(w, GW_HWNDPREV)) {
        if (w == widget || !IsWindowVisible(w) || IsIconic(w)) continue;
        RECT bounds{};
        if (!GetWindowRect(w, &bounds) || !coversMonitor(bounds, screen)) continue;
        if (w == GetShellWindow() || cloaked(w)) continue;
        wchar_t name[64]{};
        GetClassNameW(w, name, 64);
        if (CompareStringOrdinal(name, -1, L"WorkerW", -1, TRUE) == CSTR_EQUAL ||
            CompareStringOrdinal(name, -1, L"Progman", -1, TRUE) == CSTR_EQUAL) continue;
        const auto style = GetWindowLongPtrW(w, GWL_EXSTYLE);
        if ((style & WS_EX_LAYERED) && (style & WS_EX_TRANSPARENT)) continue;

        // GetWindowRect may include invisible resize borders.
        RECT frame{};
        if (SUCCEEDED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof frame))
            && !coversMonitor(frame, screen)) continue;
        return true;
    }
    return false;
}

inline bool taskbarAvailable(HWND tray, HWND widget, RECT& bounds) {
    if (!tray || !IsWindowVisible(tray) || !GetWindowRect(tray, &bounds)) return false;
    MONITORINFO monitor{sizeof monitor};
    const HMONITOR primary = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    return GetMonitorInfoW(primary, &monitor) && onScreenTaskbar(bounds, monitor.rcMonitor) &&
           !cloaked(tray) && !fullscreenAboveTaskbar(tray, widget, monitor.rcMonitor);
}
} // namespace cat
