#include "TaskbarState.h"
#include <Windows.h>
#include <shellapi.h>

namespace Nashella::platform {
std::optional<bool> taskbarAutoHide() {
    if (!FindWindowW(L"Shell_TrayWnd", nullptr)) return std::nullopt;
    APPBARDATA data{};
    data.cbSize = sizeof(data);
    return (SHAppBarMessage(ABM_GETSTATE, &data) & ABS_AUTOHIDE) != 0;
}
bool requestTaskbarAutoHide(bool enabled) {
    APPBARDATA data{};
    data.cbSize = sizeof(data);
    data.hWnd = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!data.hWnd) return false;
    const auto current = SHAppBarMessage(ABM_GETSTATE, &data);
    data.lParam = static_cast<LPARAM>(enabled ? current | ABS_AUTOHIDE : current & ~ULONG_PTR(ABS_AUTOHIDE));
    if (SHAppBarMessage(ABM_SETSTATE, &data)) return true;
    // A few builds acknowledge ABM_SETSTATE with zero; the state itself is the
    // authoritative result and callers verify it again on a short timer.
    APPBARDATA check{};
    check.cbSize = sizeof(check);
    return ((SHAppBarMessage(ABM_GETSTATE, &check) & ABS_AUTOHIDE) != 0) == enabled;
}
}

