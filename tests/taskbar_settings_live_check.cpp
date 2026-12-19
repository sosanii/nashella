// Desktop-only live check (never part of unattended CTest). Drives the same
// TaskbarSettings::apply() transaction the settings UI uses on this machine's
// actual Explorer taskbar, including the Run-key side effect.
#include "app/TaskbarSettings.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
void require(bool value, const char* message) {
    if (!value) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
struct RegionStats { int rectangles{}; long long area{}; bool present{}; };
// Island styling is a native region on builds without the private XAML root.
RegionStats regionStats() {
    RegionStats stats;
    const auto hwnd = FindWindowW(L"Shell_TrayWnd", nullptr);
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    if (!hwnd || !region) { if (region) DeleteObject(region); return stats; }
    const int type = GetWindowRgn(hwnd, region);
    if (type != ERROR && type != NULLREGION) {
        const DWORD bytes = GetRegionData(region, 0, nullptr);
        if (bytes > 0 && bytes <= 65536) {
            std::vector<BYTE> buffer(bytes);
            auto* data = reinterpret_cast<RGNDATA*>(buffer.data());
            if (GetRegionData(region, bytes, data) == bytes) {
                stats.present = true;
                stats.rectangles = static_cast<int>(data->rdh.nCount);
                const auto* rectangles = reinterpret_cast<const RECT*>(data->Buffer);
                for (DWORD i = 0; i < data->rdh.nCount; ++i)
                    stats.area += static_cast<long long>(rectangles[i].right - rectangles[i].left) *
                        (rectangles[i].bottom - rectangles[i].top);
            }
        }
    }
    DeleteObject(region);
    return stats;
}
void requireText(bool value, const char* prefix, const QString& text) {
    if (value) return;
    const auto line = QString::fromUtf8(prefix) + text;
    std::fprintf(stderr, "%s\n", line.toUtf8().constData());
    std::exit(1);
}
HWND panel() { return FindWindowW(L"Shell_TrayWnd", nullptr); }
RECT bounds() { RECT value{}; GetWindowRect(panel(), &value); return value; }
}
int main(int argc, char** argv) {
    if (argc == 5 && !std::strcmp(argv[1], "--taskbar-watch")) {
        QCoreApplication app(argc, argv);
        QCoreApplication::setOrganizationName("NashellaShell");
        QCoreApplication::setApplicationName("NashellaShell");
        bool ok = false;
        const auto parent = QString::fromLatin1(argv[2]).toULong(&ok);
        return ok && parent ? Nashella::platform::watchTaskbarAppearance(
            parent, QString::fromLocal8Bit(argv[3]), QString::fromLocal8Bit(argv[4])) : 2;
    }
    QGuiApplication app(argc, argv);
    app.setOrganizationName("NashellaShell");
    app.setApplicationName("NashellaShell");
    require(panel() != nullptr, "No Windows taskbar available");
    const RECT before = bounds();

    // Preserve any real autostart entry; apply()/reset() rewrite it.
    QSettings run(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
        QSettings::NativeFormat);
    const bool hadRun = run.contains("NashellaShell");
    const auto runValue = run.value("NashellaShell");

    QTemporaryDir sandbox;
    require(sandbox.isValid(), "Temporary settings unavailable");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, sandbox.path());

    QString primary;
    {
        TaskbarSettings model;
        for (const auto& entry : model.appearanceMonitors())
            if (entry.toMap()["primary"].toBool()) primary = entry.toMap()["id"].toString();
    }
    require(!primary.isEmpty(), "Primary monitor identity unavailable");

    {
        TaskbarSettings model;
        model.selectAppearanceMonitor(primary);
        model.apply(QStringLiteral("bottom"), false, 25, false, 100, 48, false);
        QThread::msleep(900);
        requireText(model.savedAppearanceRestored(), "Bottom apply: ", model.status());
        require(model.edge() == "bottom" && model.transparency() == 25 && !model.detached(),
            "Bottom apply did not persist the requested state");

        model.apply(QStringLiteral("top"), false, 25, false, 100, 48, false);
        QThread::msleep(900);
        requireText(model.savedAppearanceRestored(), "Top apply: ", model.status());
        requireText(model.edge() == "top", "Top apply did not persist the requested edge: ",
            model.status() + QStringLiteral(" (edge=") + model.edge() + QLatin1Char(')'));

        model.apply(QStringLiteral("left"), false, 25, false, 100, 48, false);
        QThread::msleep(300);
        require(model.status().contains(QStringLiteral("проверенной")),
            "Vertical apply did not report the supported-build limitation");
        require(model.edge() == "top", "Vertical refusal changed the active edge");

        model.apply(QStringLiteral("bottom"), true, 25, false, 80, 48, false);
        QThread::msleep(900);
        requireText(model.savedAppearanceRestored(), "Detached apply: ", model.status());
        require(model.edge() == "bottom" && model.detached() && model.widthPercent() == 80,
            "Detached apply did not persist the requested state");
        const RECT detached = bounds();
        require(detached.right - detached.left < (before.right - before.left) * 9 / 10,
            "Detached apply did not narrow the taskbar");

        model.apply(QStringLiteral("bottom"), false, 0, false, 100, 48, false);
        QThread::msleep(900);
        requireText(model.savedAppearanceRestored(), "Bottom restore: ", model.status());
        require(model.edge() == "bottom", "Bottom restore did not persist");

        // UIA-derived island masks and native regions must work on this build
        // even though the private XAML root is unavailable.
        model.apply(QStringLiteral("bottom"), false, 25, false, 60, 48, true);
        QThread::msleep(600);
        requireText(model.savedAppearanceRestored(), "Islands apply: ", model.status());
        require(model.edge() == "bottom" && model.islands() && model.detached() && model.widthPercent() == 60,
            "Islands apply did not persist the requested state");
        const RECT islandBounds = bounds();
        const auto region = regionStats();
        const long long full = static_cast<long long>(islandBounds.right - islandBounds.left) *
            (islandBounds.bottom - islandBounds.top);
        require(region.present && region.rectangles >= 1,
            "Islands did not install a native window region");
        require(region.area > 0 && region.area < full * 95 / 100,
            "Island region still covers the whole panel");
        require(islandBounds.right - islandBounds.left < (before.right - before.left) * 7 / 10,
            "Islands did not narrow the detached panel");

        // Non-standard thickness reflows Explorer's XAML frame through the
        // runtime-discovered root, also on builds without the verified PDB.
        model.apply(QStringLiteral("bottom"), true, 25, false, 80, 56, false);
        QThread::msleep(1200);
        requireText(model.savedAppearanceRestored(), "Thickness apply: ", model.status());
        require(model.edge() == "bottom" && model.detached() && model.thickness() == 56,
            "Thickness apply did not persist the requested state");
        const RECT thickBounds = bounds();
        const int expectedThickness = MulDiv(56, static_cast<int>(GetDpiForWindow(panel())), 96);
        require(thickBounds.bottom - thickBounds.top == expectedThickness,
            "Thickness apply did not resize the taskbar");

        model.resetAppearance();
        QThread::msleep(700);
        const RECT restoredBounds = bounds();
        const auto restoredRegion = regionStats();
        const long long restoredFull = static_cast<long long>(restoredBounds.right - restoredBounds.left) *
            (restoredBounds.bottom - restoredBounds.top);
        require(!restoredRegion.present || restoredRegion.area >= restoredFull * 99 / 100,
            "Reset left the island region applied");

        // Component discovery falls back to UIA on builds without the private
        // XAML adapter and must still catalogue the visible taskbar controls.
        const auto components = model.componentIds(primary);
        requireText(components.size() >= 8, "Component discovery found too few controls: ",
            QString::number(components.size()));
    }
    QThread::msleep(500);
    const RECT after = bounds();
    require(EqualRect(&before, &after), "Reset did not return the original taskbar bounds");

    if (hadRun) run.setValue("NashellaShell", runValue);
    else run.remove("NashellaShell");
    run.sync();
    std::puts("Passed: real TaskbarSettings bottom/top/vertical/detached/reset transaction on this Windows build.");
    return 0;
}
