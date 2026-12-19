#pragma once
#include <Windows.h>
namespace Nashella::explorer::menu_protocol {
inline constexpr ULONG_PTR version = 0x554d4e01;
inline constexpr wchar_t ownerClass[] = L"Nashella.TaskbarMenu.Owner.1";
inline constexpr wchar_t attach[] = L"Nashella.TaskbarMenu.Attach.1";
inline constexpr wchar_t detach[] = L"Nashella.TaskbarMenu.Detach.1";
inline constexpr wchar_t readyProperty[] = L"Nashella.TaskbarMenu.Ready.1";
inline constexpr UINT action = WM_APP + 61;
inline constexpr UINT status = WM_APP + 62;
inline constexpr UINT detached = WM_APP + 63;
inline constexpr UINT refresh = WM_APP + 64;
}

