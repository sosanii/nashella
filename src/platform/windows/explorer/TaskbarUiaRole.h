#pragma once
#include "core/taskbar/ComponentRegistry.h"
#include <string_view>
#include <cwchar>

namespace Nashella::explorer::uia_snapshot {
// UI Automation exposes short WinRT class names on some builds and full type
// names on others. This mapper keeps discovery independent of the exact
// Taskbar.dll build while still only naming components the app already knows.
inline bool equalFold(std::wstring_view a, std::wstring_view b) noexcept {
    return a.empty() ? b.empty() : a.size() == b.size() && _wcsnicmp(a.data(), b.data(), a.size()) == 0;
}
inline bool containsFold(std::wstring_view value, std::wstring_view needle) noexcept {
    if (needle.empty() || needle.size() > value.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= value.size(); ++i)
        if (_wcsnicmp(value.data() + i, needle.data(), needle.size()) == 0) return true;
    return false;
}
inline taskbar::Component role(std::wstring_view type, std::wstring_view name, std::wstring_view automation) noexcept {
    const auto direct = taskbar::identify(type, name, automation);
    if (direct != taskbar::Component::Unknown) return direct;

    // The private XAML Name is not always mirrored into UIA; AutomationId is.
    const auto identity = !automation.empty() ? automation : name;
    const auto matches = [&](std::wstring_view value) {
        return equalFold(identity, value) || equalFold(name, value);
    };
    if (containsFold(type, L"SearchButtonControl") || containsFold(type, L"SearchBoxButton") ||
        matches(L"SearchButton")) return taskbar::Component::Search;
    if (containsFold(type, L"AugmentedEntryPointButton") || matches(L"WidgetsButton")) return taskbar::Component::Widgets;
    if (containsFold(type, L"TaskListButton")) return taskbar::Component::Applications;
    if (containsFold(type, L"OmniButton")) {
        if (containsFold(identity, L"ControlCenter") || containsFold(name, L"ControlCenter")) return taskbar::Component::QuickSettings;
        if (containsFold(identity, L"NotificationCenter") || containsFold(name, L"NotificationCenter")) return taskbar::Component::Clock;
    }
    if (containsFold(type, L"Stack") || containsFold(type, L"Grid")) {
        if (containsFold(identity, L"ShowDesktop") || containsFold(name, L"ShowDesktop")) return taskbar::Component::Desktop;
        if (containsFold(identity, L"NotifyIcon") || containsFold(name, L"NotifyIcon")) return taskbar::Component::TrayOverflow;
        if (containsFold(identity, L"NonActivatable") || containsFold(name, L"NonActivatable")) return taskbar::Component::InputIndicators;
        if (containsFold(identity, L"MainStack") || containsFold(name, L"MainStack")) return taskbar::Component::SystemIndicators;
    }
    if (containsFold(type, L"NotificationAreaIcons")) return taskbar::Component::TrayIcons;
    // Newer Windows 11 builds expose the tray as SystemTray.*Button elements
    // directly under the taskbar frame instead of SystemTray.Stack objects.
    // Order matters: OmniButtonRight also contains the OmniButton prefix.
    if (containsFold(type, L"ShowDesktopButton")) return taskbar::Component::Desktop;
    if (containsFold(type, L"OmniButtonRight")) return taskbar::Component::QuickSettings;
    if (containsFold(type, L"AccentButton")) {
        if (containsFold(name, L"Network") || containsFold(name, L"Internet")) return taskbar::Component::QuickSettings;
    }
    if (containsFold(type, L"SystemTray.OmniButton")) {
        if (containsFold(name, L"Clock") || containsFold(name, L"Notification")) return taskbar::Component::Clock;
        if (containsFold(name, L"Volume") || containsFold(name, L"Control")) return taskbar::Component::QuickSettings;
    }
    if (containsFold(type, L"SystemTray.NormalButton")) {
        if (containsFold(name, L"Hidden") || containsFold(name, L"Overflow")) return taskbar::Component::TrayOverflow;
        if (containsFold(name, L"Input")) return taskbar::Component::InputIndicators;
    }
    // Short UIA class names for the original center buttons.
    if (equalFold(type, L"ToggleButton") || equalFold(type, L"Button")) {
        if (matches(L"StartButton")) return taskbar::Component::Start;
        if (matches(L"TaskViewButton")) return taskbar::Component::TaskView;
        if (matches(L"SearchButton")) return taskbar::Component::Search;
        if (matches(L"WidgetsButton")) return taskbar::Component::Widgets;
    }
    return taskbar::Component::Unknown;
}
}
