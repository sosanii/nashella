#pragma once
// Build-agnostic component discovery. UI Automation describes the live taskbar
// without touching private Taskbar.dll RVAs, so component lists keep working
// after a Windows update even when native relocation is unavailable.
#include "TaskbarUiaRole.h"
#include "../TaskbarWindows.h"
#include <objbase.h>
#include <oleauto.h>
#include <UIAutomation.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <vector>

namespace Nashella::explorer::uia_snapshot {
using Microsoft::WRL::ComPtr;

struct Bstr {
    BSTR value{};
    ~Bstr() { if (value) SysFreeString(value); }
    std::wstring_view view() const { return value ? std::wstring_view(value, SysStringLen(value)) : std::wstring_view{}; }
};

inline int componentRank(taskbar::Component value) noexcept {
    return static_cast<int>(value);
}

inline bool printPanel(IUIAutomation* automation, IUIAutomationTreeWalker* walker, HWND panel,
                       const std::wstring& device, unsigned& printed) noexcept {
    ComPtr<IUIAutomationElement> root;
    if (!automation || !walker || FAILED(automation->ElementFromHandle(panel, &root)) || !root) return false;
    std::printf("components-monitor %ls\n", device.c_str());
    std::vector<ComPtr<IUIAutomationElement>> pending{root};
    // Applications legitimately repeat; every other role is reported once.
    std::array<bool, 16> seen{};
    unsigned visited = 0;
    bool any = false;
    while (!pending.empty() && visited++ < 512 && printed < 48) {
        auto element = pending.back();
        pending.pop_back();
        if (!element) continue;
        Bstr type, name, automationId;
        element->get_CurrentClassName(&type.value);
        element->get_CurrentName(&name.value);
        element->get_CurrentAutomationId(&automationId.value);
        const auto value = role(type.view(), name.view(), automationId.view());
        if (value != taskbar::Component::Unknown) {
            const int rank = componentRank(value);
            BOOL offscreen = TRUE;
            RECT rect{};
            const bool usable = rank >= 0 && rank < static_cast<int>(seen.size()) &&
                SUCCEEDED(element->get_CurrentIsOffscreen(&offscreen)) && !offscreen &&
                SUCCEEDED(element->get_CurrentBoundingRectangle(&rect)) &&
                rect.right > rect.left && rect.bottom > rect.top;
            const bool repeat = rank >= 0 && rank < static_cast<int>(seen.size()) && seen[rank] &&
                value != taskbar::Component::Applications;
            if (usable && !repeat) {
                if (rank >= 0 && rank < static_cast<int>(seen.size())) seen[rank] = true;
                BOOL enabled = TRUE;
                element->get_CurrentIsEnabled(&enabled);
                std::printf("  %ls type=%ls bounds=(%.1f,%.1f,%.1f,%.1f) visible=1 hit=%u\n",
                    taskbar::stableId(value), type.view().empty() ? L"element" : type.view().data(),
                    static_cast<double>(rect.left), static_cast<double>(rect.top),
                    static_cast<double>(rect.right - rect.left), static_cast<double>(rect.bottom - rect.top),
                    enabled ? 1u : 0u);
                ++printed;
                any = true;
            }
        }
        ComPtr<IUIAutomationElement> child;
        if (SUCCEEDED(walker->GetFirstChildElement(element.Get(), &child))) {
            while (child && pending.size() < 512) {
                pending.push_back(child);
                ComPtr<IUIAutomationElement> next;
                if (FAILED(walker->GetNextSiblingElement(child.Get(), &next))) break;
                child = next;
            }
        }
    }
    std::printf("components status=%08lx count=%u visited=%u\n", 0ul, printed, visited);
    return any;
}

inline bool printAll() noexcept {
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool uninitialize = SUCCEEDED(initialized);
    ComPtr<IUIAutomation> automation;
    const bool created = SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&automation))) && automation;
    ComPtr<IUIAutomationTreeWalker> walker;
    if (created) automation->get_ControlViewWalker(&walker);
    bool any = false;
    unsigned monitorIndex = 0;
    if (created && walker) {
        for (const auto window : Nashella::platform::taskbarWindows()) {
            MONITORINFOEXW monitor{};
            monitor.cbSize = sizeof(monitor);
            std::wstring device;
            if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) device = monitor.szDevice;
            if (device.empty()) device = L"\\\\.\\DISPLAY" + std::to_wstring(++monitorIndex);
            unsigned printed = 0;
            any = printPanel(automation.Get(), walker.Get(), window, device, printed) || any;
        }
    }
    automation.Reset();
    walker.Reset();
    if (uninitialize) CoUninitialize();
    return any;
}
}
