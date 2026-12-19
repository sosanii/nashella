// Build-agnostic UIA role mapping used when the exact taskbar DLL build is
// unavailable. These class/name pairs were observed on a live Windows 11
// taskbar whose SystemTray exposes button types instead of XAML Stack objects.
#include "platform/windows/explorer/TaskbarUiaRole.h"
#include <cstdio>
#include <cstdlib>

using Nashella::taskbar::Component;
using Nashella::explorer::uia_snapshot::role;

void require(bool value, const char* message) {
    if (!value) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}

int main() {
    require(role(L"Taskbar.TaskListButtonAutomationPeer", L"File Explorer", L"Appid: Microsoft.Windows.Explorer") == Component::Applications,
        "task list button not recognized");
    require(role(L"ToggleButton", L"Start", L"StartButton") == Component::Start, "start not recognized");
    require(role(L"ToggleButton", L"Search", L"SearchButton") == Component::Search, "search not recognized");
    require(role(L"ToggleButton", L"Task View", L"TaskViewButton") == Component::TaskView, "task view not recognized");
    require(role(L"ToggleButton", L"Widgets weather", L"WidgetsButton") == Component::Widgets, "widgets not recognized");

    require(role(L"SystemTray.ShowDesktopButton", L"Show Desktop", L"SystemTrayIcon") == Component::Desktop,
        "show desktop not recognized");
    require(role(L"SystemTray.OmniButtonRight", L"Volume Speakers", L"SystemTrayIcon") == Component::QuickSettings,
        "volume/quicksettings not recognized");
    require(role(L"SystemTray.AccentButton", L"Network Internet access", L"SystemTrayIcon") == Component::QuickSettings,
        "network/quicksettings not recognized");
    require(role(L"SystemTray.OmniButton", L"Clock 6:05 AM", L"SystemTrayIcon") == Component::Clock,
        "clock not recognized");
    require(role(L"SystemTray.NormalButton", L"Show Hidden Icons", L"SystemTrayIcon") == Component::TrayOverflow,
        "overflow not recognized");
    require(role(L"SystemTray.NormalButton", L"Tray Input Indicator Russian", L"SystemTrayIcon") == Component::InputIndicators,
        "input indicator not recognized");
    require(role(L"SystemTray.Stack", L"NotifyIconStack", L"") == Component::TrayOverflow,
        "legacy notify stack not recognized");
    require(role(L"SystemTray.Stack", L"ShowDesktopStack", L"") == Component::Desktop,
        "legacy desktop stack not recognized");
    require(role(L"Unknown.Type", L"Something", L"Something") == Component::Unknown,
        "unknown element was misidentified");

    // Every mapped role must survive the protocol id round trip used by the host.
    for (unsigned i = 1; i <= static_cast<unsigned>(Component::SystemIndicators); ++i) {
        const auto value = static_cast<Component>(i);
        require(Nashella::taskbar::componentFromId(Nashella::taskbar::stableId(value)) == value,
            "stable id round trip failed");
    }
    std::puts("Passed: UIA names map to stable taskbar components on arbitrary builds.");
}
