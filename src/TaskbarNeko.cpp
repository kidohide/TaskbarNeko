#include <chrono>
#include <random>
#include <string>
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include "FrameCache.h"
#include "ResourceIds.h"
#include "Settings.h"
#include "Startup.h"
#include "Taskbar.h"

// SysLink requires the version 6 common controls.
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {
using namespace cat;
using Clock = std::chrono::steady_clock;

constexpr unsigned versionMajor = 1;
constexpr unsigned versionMinor = 0;
constexpr wchar_t githubUrl[] = L"https://github.com/kidohide/TaskbarNeko";
constexpr wchar_t copyrightText[] = L"Copyright (c) 2026 Hideyuki KIDO";

HWND aboutDialog = nullptr;

std::wstring versionText(LANGID language) {
    const auto label = PRIMARYLANGID(language) == LANG_JAPANESE
        ? L"TaskbarNeko  バージョン " : L"TaskbarNeko  Version ";
    return label + std::to_wstring(versionMajor) + L"." + std::to_wstring(versionMinor);
}

INT_PTR CALLBACK aboutProcedure(HWND dialog, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_INITDIALOG: {
        const LANGID language = GetUserDefaultUILanguage();
        SetWindowTextW(dialog, aboutTitle(language));
        SetDlgItemTextW(dialog, IDC_VERSION, versionText(language).c_str());
        SetDlgItemTextW(dialog, IDC_COPYRIGHT, copyrightText);
        const auto link = std::wstring(L"<a href=\"") + githubUrl + L"\">" + githubUrl + L"</a>";
        SetDlgItemTextW(dialog, IDC_GITHUB, link.c_str());
        SetFocus(GetDlgItem(dialog, IDOK));
        return FALSE;
    }
    case WM_NOTIFY: {
        if (wp != IDC_GITHUB || !lp) break;
        const auto* header = reinterpret_cast<const NMHDR*>(lp);
        if (header->hwndFrom == GetDlgItem(dialog, IDC_GITHUB) && header->idFrom == IDC_GITHUB &&
            (header->code == NM_CLICK || header->code == NM_RETURN)) {
            const auto result = ShellExecuteW(dialog, L"open", githubUrl, nullptr, nullptr, SW_SHOWNORMAL);
            if (reinterpret_cast<INT_PTR>(result) <= 32) {
                const bool japanese = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE;
                MessageBoxW(dialog, japanese ? L"ブラウザーを開けませんでした。" : L"Could not open the browser.",
                            L"TaskbarNeko", MB_ICONWARNING);
            }
            return TRUE;
        }
        break;
    }
    case WM_COMMAND:
        if (LOWORD(wp) != IDOK && LOWORD(wp) != IDCANCEL) break;
        [[fallthrough]];
    case WM_CLOSE:
        DestroyWindow(dialog);
        return TRUE;
    case WM_NCDESTROY:
        aboutDialog = nullptr;
        break;
    }
    return FALSE;
}

void showAbout(HWND owner) {
    // Keep the animation timer running in the widget's normal message loop.
    if (!aboutDialog) {
        const INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LINK_CLASS};
        if (InitCommonControlsEx(&controls))
            aboutDialog = CreateDialogW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_ABOUT),
                                        owner, aboutProcedure);
        if (!aboutDialog) {
            const LANGID language = GetUserDefaultUILanguage();
            const auto info = versionText(language) + L"\n" + copyrightText + L"\n\n" + githubUrl;
            MessageBoxW(owner, info.c_str(), aboutTitle(language), MB_OK);
            return;
        }
    }
    ShowWindow(aboutDialog, SW_SHOWNORMAL);
    SetForegroundWindow(aboutDialog);
}

class CpuMeter {
    ULONGLONG previousIdle = 0, previousTotal = 0;
    double usage = 0;

    static ULONGLONG ticks(FILETIME t) {
        return (ULONGLONG(t.dwHighDateTime) << 32) | t.dwLowDateTime;
    }
public:
    double sample() {
        FILETIME idleTime, kernelTime, userTime;
        if (GetSystemTimes(&idleTime, &kernelTime, &userTime)) {
            // System kernel time includes idle time.
            const auto idle = ticks(idleTime);
            const auto total = ticks(kernelTime) + ticks(userTime);
            if (previousTotal && total > previousTotal && idle >= previousIdle) {
                const auto elapsed = total - previousTotal;
                const auto busy = elapsed - std::min(elapsed, idle - previousIdle);
                usage = 100.0 * double(busy) / double(elapsed);
            }
            previousTotal = total;
            previousIdle = idle;
        }
        return usage;
    }
};

class Widget {
    HWND window = nullptr;
    HWINEVENTHOOK foregroundHook = nullptr;
    static inline HWND eventTarget = nullptr;
    static constexpr UINT refreshTaskbar = WM_APP + 1;
    HANDLE timer = nullptr;
    LONG periodMs = 0;
    CpuMeter meter;
    double usage = 0;
    std::mt19937 random{std::random_device{}()};
    Library clips;
    FrameCache cache;
    Playback player{};
    TaskbarLayout bar;
    POINT position{};
    SettingsFile settingsFile;
    Settings settings;
    bool moved = false;
    LONG grabOffset = 0;
    bool visible = false;
    bool refresh = true;
    bool redraw = false;
    bool placementPending = false;
    Clock::time_point deadline{};
    Clock::time_point nextSample{};

    Word pickRelax(Word current) {
        const Word count = Word(clips.size()) - firstRelax;
        const bool exclude = current >= firstRelax && count > 1;
        std::uniform_int_distribution<Word> pick(firstRelax, Word(clips.size()) - 1 - exclude);
        const auto id = pick(random);
        return exclude && id >= current ? id + 1 : id;
    }

    void draw() {
        if (!cache.draw(window, clips, player, placementPending ? &position : nullptr))
            throw std::runtime_error("Failed to display the layered window.");
        placementPending = false;
        redraw = false;
    }

    void schedule() {
        const auto duration = std::chrono::round<Clock::duration>(player.frameDuration(clips, usage));
        const auto now = Clock::now();
        const auto drift = now - deadline;
        deadline += duration;
        if (deadline <= now) deadline = now + duration;

        // Windows timer periods are integral milliseconds. Reuse a running
        // period only while it matches exactly and stays on the GIF timeline.
        using namespace std::chrono;
        if (periodMs && duration == milliseconds(periodMs) &&
            drift > -milliseconds(1) && drift < milliseconds(1)) return;
        const auto interval = duration_cast<milliseconds>(duration);
        periodMs = interval == duration ? LONG(interval.count()) : 0;
        LARGE_INTEGER due{};
        due.QuadPart = -std::max<LONGLONG>(1,
            std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - now).count() / 100);
        if (!SetWaitableTimer(timer, &due, periodMs, nullptr, nullptr, FALSE))
            throw std::runtime_error("Cannot start frame timer.");
    }

    LONG mouseAxis(LPARAM point) const {
        return bar.vertical() ? GET_Y_LPARAM(point) : GET_X_LPARAM(point);
    }

    static void CALLBACK foregroundChanged(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
        // Out-of-context callbacks run on the installing thread. Defer all
        // visibility changes to the message loop, including during a popup.
        if (eventTarget) PostMessageW(eventTarget, refreshTaskbar, 0, 0);
    }

    void syncTaskbar() {
        refresh = false;
        const HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
        RECT bounds{};
        if (!taskbarAvailable(tray, window, bounds)) {
            if (visible) {
                CancelWaitableTimer(timer);
                periodMs = 0;
                if (GetCapture() == window) ReleaseCapture();
                ShowWindow(window, SW_HIDE);
                visible = false;
            }
            return;
        }
        if (!visible || !EqualRect(&bar.bounds, &bounds)) {
            if (GetCapture() == window) ReleaseCapture();
            bar.bounds = bounds;
            const bool first = !cache.dimensions().cy;
            cache.prepare(clips, bar.imageExtent(), bar.vertical());
            if (first) {
                usage = meter.sample();
                player.clip = activity(usage);
                if (player.clip == firstRelax) player.clip = pickRelax(0);
            }
            const SIZE size = cache.dimensions();
            position = bar.place(size, MulDiv(settings.position, bar.travel(size), Settings::range));
            placementPending = true;
            draw();
            if (!visible) {
                ShowWindow(window, SW_SHOWNOACTIVATE);
                visible = true;
                deadline = Clock::now();
                schedule();
            }
        }
        // Explorer can raise the taskbar on activation or restart.
        for (HWND above = GetWindow(window, GW_HWNDPREV); above;
             above = GetWindow(above, GW_HWNDPREV)) {
            if (above == tray) {
                SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
                break;
            }
        }
    }

    void saveSettings() {
        if (!settingsFile.save(settings))
            MessageBoxW(window, L"設定.ini に設定を保存できませんでした。", L"TaskbarNeko", MB_ICONWARNING);
    }

    void drag(LPARAM point) {
        if (GetCapture() != window) return;
        const SIZE size = cache.dimensions();
        const LONG travel = bar.travel(size);
        if (!travel) return;
        const LONG distance = bar.offset(position) + mouseAxis(point) - grabOffset;
        const POINT next = bar.place(size, distance);
        if (next.x == position.x && next.y == position.y) return;
        position = next;
        settings.position = MulDiv(bar.offset(position), Settings::range, travel);
        moved = true;
        if (!SetWindowPos(window, nullptr, position.x, position.y, 0, 0,
                          SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOZORDER))
            placementPending = true;
    }

    static LRESULT CALLBACK procedure(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            if (!lp) return FALSE;
            const auto* creation = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, LONG_PTR(creation->lpCreateParams));
        }
        auto* self = reinterpret_cast<Widget*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        switch (msg) {
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, self->bar.vertical() ? IDC_SIZENS : IDC_SIZEWE));
                return TRUE;
            }
            break;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_LBUTTONDOWN:
            self->grabOffset = self->mouseAxis(lp);
            // Full capture keeps the drag alive over transparent pixels and
            // outside the taskbar, even if the next frame moves the silhouette.
            SetForegroundWindow(hwnd);
            SetCapture(hwnd);
            return 0;
        case WM_MOUSEMOVE:
            if (wp & MK_LBUTTON) self->drag(lp);
            return 0;
        case WM_LBUTTONUP:
            self->drag(lp);
            if (GetCapture() == hwnd) ReleaseCapture();
            return 0;
        case WM_CAPTURECHANGED:
            // Commit once on release or interrupted capture, never per mouse move.
            if (self->moved) {
                self->moved = false;
                self->saveSettings();
            }
            return 0;
        case WM_RBUTTONUP: {
            POINT cursor{};
            GetCursorPos(&cursor);
            const LANGID language = GetUserDefaultUILanguage();
            const ShellApartment shell;
            const bool startup = shell.ready() &&
                StartupLink::currentUser(false).state() == StartupLink::State::on;
            HMENU menu = createCatMenu(self->cache.currentColor(), language, startup);
            if (menu) {
                SetForegroundWindow(hwnd);
                const int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                                    cursor.x, cursor.y, 0, hwnd, nullptr);
                DestroyMenu(menu);
                if (command == toggleStartup &&
                    (!shell.ready() || !StartupLink::currentUser(!startup).setEnabled(!startup))) {
                    MessageBoxW(hwnd, PRIMARYLANGID(language) == LANG_JAPANESE
                        ? L"自動起動の設定を変更できませんでした。スタートアップフォルダー内の TaskbarNeko.lnk とアクセス権を確認してください。"
                        : L"Could not change the startup setting. Check TaskbarNeko.lnk and permissions in your Startup folder.",
                        L"TaskbarNeko", MB_ICONWARNING);
                }
                if (command == aboutWidget) showAbout(hwnd);
                if (command == quitWidget) PostMessageW(hwnd, WM_CLOSE, 0, 0);
                if (command == chooseBlack || command == chooseWhite) {
                    self->settings.color = command == chooseWhite ? CatColor::white : CatColor::black;
                    self->cache.setColor(self->settings.color);
                    self->redraw = true;
                    self->saveSettings();
                }
            }
            return 0;
        }
        case WM_WINDOWPOSCHANGED: {
            if (!lp) return 0;
            const auto& pos = *reinterpret_cast<const WINDOWPOS*>(lp);
            const auto size = self->cache.dimensions();
            if ((!(pos.flags & SWP_NOMOVE) &&
                 (pos.x != self->position.x || pos.y != self->position.y)) ||
                (!(pos.flags & SWP_NOSIZE) && (pos.cx != size.cx || pos.cy != size.cy)))
                self->placementPending = true;
            break;
        }
        case refreshTaskbar:
        case WM_DISPLAYCHANGE:
        case WM_SETTINGCHANGE:
        case WM_DPICHANGED:
            self->refresh = true;
            return 0;
        case WM_DESTROY:
            self->window = nullptr;
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

public:
    ~Widget() {
        eventTarget = nullptr;
        if (foregroundHook) UnhookWinEvent(foregroundHook);
        if (window) DestroyWindow(window);
        if (timer) CloseHandle(timer);
    }

    int run(HINSTANCE instance) {
        if (!settingsFile.load(settings))
            MessageBoxW(nullptr, L"設定.ini を読み込むか作成できなかったため、初期設定で起動します。",
                        L"TaskbarNeko", MB_ICONWARNING);
        cache.setColor(settings.color);
        meter.sample();
        clips = embeddedClips(instance);
        timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                       TIMER_MODIFY_STATE | SYNCHRONIZE);
        if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        if (!timer) throw std::runtime_error("Cannot create frame timer.");

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.hInstance = instance;
        wc.lpszClassName = L"TaskbarNekoWidget";
        wc.lpfnWndProc = procedure;
        wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_TASKBARNEKO));
        wc.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_TASKBARNEKO),
            IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        wc.hCursor = LoadCursorW(nullptr, IDC_SIZEWE);
        if (!RegisterClassExW(&wc)) throw std::runtime_error("Cannot register window class.");
        window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            wc.lpszClassName, L"TaskbarNeko", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
        if (!window) throw std::runtime_error("Cannot initialize widget.");
        eventTarget = window;
        // The regular CPU sample also checks for same-window changes (F11),
        // taskbar auto-hide and Explorer restarts, even if hooking fails.
        foregroundHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
            nullptr, foregroundChanged, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        nextSample = Clock::now() + std::chrono::seconds(1);

        for (;;) {
            if (refresh) syncTaskbar();
            if (redraw && visible) draw();
            // Sample on the next frame wake instead of running a second timer.
            // Still poll for Explorer recovery or unusually long GIF delays.
            DWORD timeout = INFINITE;
            if (!visible || deadline > nextSample + std::chrono::milliseconds(110)) {
                const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(nextSample - Clock::now());
                timeout = remaining.count() > 0 ? DWORD(remaining.count()) : 0;
            }
            const DWORD wait = MsgWaitForMultipleObjectsEx(1, &timer, timeout, QS_ALLINPUT,
                                                            MWMO_INPUTAVAILABLE);
            if (wait == WAIT_FAILED) throw std::runtime_error("Frame timer wait failed.");
            if (wait == WAIT_TIMEOUT || timeout == 0 || (wait == WAIT_OBJECT_0 && deadline >= nextSample)) {
                usage = meter.sample();
                refresh = true;
                nextSample += std::chrono::seconds(1);
                const auto now = Clock::now();
                if (nextSample <= now) nextSample = now + std::chrono::seconds(1);
                if (wait == WAIT_TIMEOUT) continue;
            }
            if (wait == WAIT_OBJECT_0 && visible) {
                player.advance(clips, usage, [this](Word previous) { return pickRelax(previous); });
                draw();
                schedule();
                // MWMO_INPUTAVAILABLE wakes the next wait for queued messages.
                continue;
            }
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) return int(msg.wParam);
                if (aboutDialog && IsDialogMessageW(aboutDialog, &msg)) continue;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }
};
} // namespace

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int) {
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)) return 1;
    const SingleInstance instanceGuard;
    if (!instanceGuard.valid()) return 1;
    if (!instanceGuard.isFirst()) return 0;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try {
        Widget widget;
        return widget.run(instance);
    } catch (const std::exception& error) {
        MessageBoxA(nullptr, error.what(), "TaskbarNeko", MB_ICONERROR);
        return 1;
    }
}
