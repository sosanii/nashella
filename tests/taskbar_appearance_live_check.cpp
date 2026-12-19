// Desktop-only live check (never part of unattended CTest).
// Exercises the real Windows appearance transaction on builds where
// ABM_GETTASKBARPOS is unavailable. It applies the standard bottom panel with
// transparency, relocates to the top, rejects a vertical edge without touching
// Windows, then restores the original shape.
#include "platform/windows/TaskbarAppearance.h"
#include "platform/windows/TaskbarState.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QString>
#include <QThread>
#include <Windows.h>
#include <cstdio>
#include <cstring>

namespace {
void require(bool value, const char* message) {
    if (!value) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
void requireError(bool value, const char* prefix, const QString& error) {
    if (value) return;
    const auto text = QString::fromUtf8(prefix) + error;
    std::fprintf(stderr, "%s\n", text.toUtf8().constData());
    std::exit(1);
}
HWND panel() { return FindWindowW(L"Shell_TrayWnd", nullptr); }
bool layeredAlpha(BYTE expected) {
    const auto hwnd = panel();
    if (!hwnd || !(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED)) return false;
    BYTE alpha{}; COLORREF key{}; DWORD flags{};
    return GetLayeredWindowAttributes(hwnd, &key, &alpha, &flags) && (flags & LWA_ALPHA) && alpha == expected;
}
}
int main(int argc, char** argv) {
    if (argc == 5 && !std::strcmp(argv[1], "--taskbar-watch")) {
        QCoreApplication app(argc, argv);
        bool ok = false;
        const auto parent = QString::fromLatin1(argv[2]).toULong(&ok);
        return ok && parent ? Nashella::platform::watchTaskbarAppearance(
            parent, QString::fromLocal8Bit(argv[3]), QString::fromLocal8Bit(argv[4])) : 2;
    }
    QGuiApplication app(argc, argv);
    require(panel() != nullptr, "No Windows taskbar available");

    const auto autoHide = Nashella::platform::taskbarAutoHide();
    require(autoHide.has_value(), "Cannot read the auto-hide state");
    require(Nashella::platform::requestTaskbarAutoHide(!*autoHide), "Auto-hide toggle was refused");
    QThread::msleep(400);
    require(Nashella::platform::taskbarAutoHide() == !*autoHide, "Auto-hide toggle was not applied");
    require(Nashella::platform::requestTaskbarAutoHide(*autoHide), "Auto-hide restore was refused");
    QThread::msleep(400);
    require(Nashella::platform::taskbarAutoHide() == *autoHide, "Auto-hide state was not restored");

    RECT before{};
    require(GetWindowRect(panel(), &before) != 0, "Cannot read the original taskbar bounds");

    Nashella::platform::TaskbarAppearance appearance;
    QString error;
    requireError(appearance.prepare(error), "Prepare failed: ", error);

    requireError(appearance.apply(QStringLiteral("bottom"), false, 30, 100, 48, false, error),
        "Standard bottom apply failed: ", error);
    require(layeredAlpha(179), "Transparency was not applied to the taskbar");
    QThread::msleep(300);
    RECT now{};
    require(GetWindowRect(panel(), &now) != 0 && now.bottom == before.bottom && now.top == before.top,
        "Standard bottom apply changed the panel bounds");

    requireError(appearance.apply(QStringLiteral("bottom"), true, 30, 80, 48, false, error),
        "Detached panel apply failed: ", error);
    QThread::msleep(500);
    require(GetWindowRect(panel(), &now) != 0, "Cannot read the detached taskbar bounds");
    require(now.right - now.left < (before.right - before.left) * 9 / 10,
        "Detached panel did not narrow the taskbar");
    require(now.bottom == before.bottom && now.top == before.top,
        "Detached panel changed the taskbar edge");

    requireError(appearance.apply(QStringLiteral("top"), false, 30, 100, 48, false, error),
        "Top apply failed: ", error);
    QThread::msleep(500);
    MONITORINFO monitor{sizeof(monitor)};
    require(GetMonitorInfoW(MonitorFromWindow(panel(), MONITOR_DEFAULTTONEAREST), &monitor),
        "Cannot read the taskbar monitor");
    require(GetWindowRect(panel(), &now) != 0 && now.top == monitor.rcMonitor.top,
        "Top apply did not move the taskbar to the monitor top");
    require(now.bottom - now.top == 48, "Top apply changed the standard thickness");

    RECT topBounds = now;
    error.clear();
    require(!appearance.apply(QStringLiteral("left"), false, 30, 100, 48, false, error),
        "Vertical placement unexpectedly succeeded on an unsupported build");
    require(!error.isEmpty(), "Vertical refusal has no explanation");
    GetWindowRect(panel(), &now);
    require(EqualRect(&now, &topBounds), "Vertical refusal changed the taskbar");

    requireError(appearance.apply(QStringLiteral("bottom"), false, 0, 100, 48, false, error),
        "Bottom restore apply failed: ", error);
    require(layeredAlpha(255), "Transparency was not restored");
    QThread::msleep(300);

    requireError(appearance.restore(error), "Restore failed: ", error);
    QThread::msleep(500);
    GetWindowRect(panel(), &now);
    require(EqualRect(&now, &before), "Restore did not return the original taskbar bounds");
    std::puts("Passed: bottom transparency, detached width, top relocation, vertical refusal and restore on this Windows build.");
    return 0;
}

