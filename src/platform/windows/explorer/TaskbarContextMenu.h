#pragma once
#include "NativeTaskbarLayout.h"
#include <unknwn.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Interop.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Nashella::explorer::context_menu {
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
inline void report(HWND owner, HRESULT status) {
    PostMessageW(owner, RegisterWindowMessageW(L"Nashella.Taskbar.MenuOpened.1"), 0, status);
}
inline bool readPointer(const void* address, void*& result) {
    SIZE_T read{};
    return ReadProcessMemory(GetCurrentProcess(), address, &result, sizeof(result), &read) && read == sizeof(result);
}
// The verified build exposes the taskbar XAML host at symbol-derived offsets.
// Every other build falls back to a bounded, read-only scan of the band host
// below, so visual work is not permanently tied to one Windows binary.
inline FrameworkElement exactTaskbarElement(HWND taskbar) {
    const auto module = GetModuleHandleW(L"Taskbar.dll");
    auto* base = reinterpret_cast<BYTE*>(module);
    wchar_t name[64]{};
    GetClassNameW(taskbar, name, 64);
    const bool secondary = !wcscmp(name, L"Shell_SecondaryTrayWnd");
    const HWND bandWindow = secondary ? FindWindowExW(taskbar, nullptr, L"WorkerW", nullptr)
                                     : reinterpret_cast<HWND>(GetPropW(taskbar, L"TaskbandHWND"));
    if (!bandWindow) return nullptr;
    const auto* band = reinterpret_cast<const BYTE*>(GetWindowLongPtrW(bandWindow, 0));
    if (!band) return nullptr;
    const void* wantedTable = base + (secondary ? 0x1c14c8 : 0x1cf0c8);
    const BYTE* site{};
    for (unsigned i = 0; i < 21; ++i) {
        void* table{};
        if (!readPointer(band + i * sizeof(void*), table)) return nullptr;
        if (table == wantedTable) { site = band + i * sizeof(void*); break; }
    }
    if (!site) return nullptr;
    // Exact-build PDB RVAs. Read the existing host; never patch code or layout data.
    using GetHost = void*(WINAPI*)(const void*, void**);
    using Decref = void(WINAPI*)(void*);
    const auto getHost = reinterpret_cast<GetHost>(base + (secondary ? 0x16be10 : 0x10b540));
    const auto decref = reinterpret_cast<Decref>(base + 0x27ba0);
    void* shared[2]{};
    getHost(site, shared);
    struct Release { void* pointer; Decref release; ~Release() { if (pointer) release(pointer); } } release{shared[1], decref};
    if (!shared[0] || !shared[1]) return nullptr;
    void* unknown{};
    if (!readPointer(static_cast<BYTE*>(shared[0]) + 0x10, unknown) || !unknown) return nullptr;
    FrameworkElement element{nullptr};
    winrt::check_hresult(static_cast<IUnknown*>(unknown)->QueryInterface(winrt::guid_of<FrameworkElement>(), winrt::put_abi(element)));
    return element;
}
namespace discovery {
// Opt-in trace. A marker file in %TEMP% works even though this module runs in
// Explorer with an environment captured long before any test process started.
inline bool tracing() {
    static const bool enabled = [] {
        wchar_t path[MAX_PATH]{};
        const DWORD count = GetTempPathW(MAX_PATH, path);
        if (!count || count >= MAX_PATH || wcscat_s(path, L"nashella_xaml_trace_on")) return false;
        const DWORD attributes = GetFileAttributesW(path);
        return attributes != INVALID_FILE_ATTRIBUTES;
    }();
    return enabled;
}inline void probe(const char* text) {
    if (!tracing()) return;
    wchar_t path[MAX_PATH]{};
    const DWORD count = GetTempPathW(MAX_PATH, path);
    if (!count || count >= MAX_PATH || wcscat_s(path, L"nashella_xaml_probe.txt")) return;
    HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written{};
    WriteFile(file, text, static_cast<DWORD>(strlen(text)), &written, nullptr);
    WriteFile(file, "\r\n", 2, &written, nullptr);
    CloseHandle(file);
}
struct ImageRange {
    const BYTE* begin{};
    const BYTE* end{};
    bool contains(uintptr_t value) const {
        return begin && value >= reinterpret_cast<uintptr_t>(begin) && value < reinterpret_cast<uintptr_t>(end);
    }
};
inline ImageRange rangeOf(HMODULE module) {
    if (!module) return {};
    const auto* bytes = reinterpret_cast<const BYTE*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(bytes);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return {};
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(bytes + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return {};
    return {bytes, bytes + nt->OptionalHeader.SizeOfImage};
}
inline bool readable(const void* address, size_t size) {
    if (!address) return false;
    MEMORY_BASIC_INFORMATION memory{};
    if (!VirtualQuery(address, &memory, sizeof(memory))) return false;
    if (memory.State != MEM_COMMIT || (memory.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    const auto* base = static_cast<const BYTE*>(memory.BaseAddress);
    return static_cast<const BYTE*>(address) + size <= base + memory.RegionSize;
}
// No C++ objects with destructors may live in a function that uses __try.
inline HRESULT queryElement(uintptr_t address, void** element) {
    if (!readable(reinterpret_cast<const void*>(address), sizeof(void*))) return E_FAIL;
    __try {
        return reinterpret_cast<IUnknown*>(address)->QueryInterface(winrt::guid_of<FrameworkElement>(), element);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return E_FAIL;
    }
}
inline bool pointerAt(uintptr_t address, uintptr_t& value) {
    if (!readable(reinterpret_cast<const void*>(address), sizeof(value))) return false;
    __try {
        value = *reinterpret_cast<const uintptr_t*>(address);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
inline bool hasTaskbarMarkers(const FrameworkElement& root) {
    std::vector<DependencyObject> stack{root};
    bool taskbarType = false, tray = false, background = false, repeater = false;
    unsigned visited = 0;
    while (!stack.empty() && visited++ < 768) {
        auto node = stack.back();
        stack.pop_back();
        if (auto element = node.try_as<FrameworkElement>()) {
            const auto type = winrt::get_class_name(node);
            const auto name = element.Name();
            const std::wstring_view typeView{type.c_str(), type.size()};
            const std::wstring_view nameView{name.c_str(), name.size()};
            if (typeView.find(L"Taskbar") != std::wstring_view::npos) taskbarType = true;
            if (typeView.find(L"SystemTray") != std::wstring_view::npos) tray = true;
            if (nameView == L"BackgroundControl" || nameView == L"BackgroundStroke") background = true;
            if (nameView == L"TaskbarFrameRepeater") repeater = true;
        }
        const int count = Media::VisualTreeHelper::GetChildrenCount(node);
        for (int i = 0; i < count && stack.size() < 1024; ++i) stack.push_back(Media::VisualTreeHelper::GetChild(node, i));
    }
    return taskbarType && (tray || background || repeater);
}
}
inline std::mutex& elementMutex() {
    static auto* value = new std::mutex();
    return *value;
}
inline std::unordered_map<HWND, FrameworkElement>& elementCache() {
    // Intentional process-lifetime allocation: the map holds COM references into
    // Explorer's XAML tree and must not run destructors while the module unloads.
    static auto* value = new std::unordered_map<HWND, FrameworkElement>();
    return *value;
}
inline bool usableElement(const FrameworkElement& element) noexcept {
    try {
        return element && element.XamlRoot() && element.XamlRoot().Content();
    } catch (...) {
        return false;
    }
}
inline void clearTaskbarElementCache() {
    const std::lock_guard lock(elementMutex());
    elementCache().clear();
}
inline FrameworkElement cachedTaskbarElement(HWND taskbar) {
    const std::lock_guard lock(elementMutex());
    const auto found = elementCache().find(taskbar);
    if (found == elementCache().end()) return nullptr;
    if (usableElement(found->second)) return found->second;
    elementCache().erase(found);
    return nullptr;
}
inline void rememberTaskbarElement(HWND taskbar, const FrameworkElement& element) {
    if (!element) return;
    const std::lock_guard lock(elementMutex());
    elementCache().insert_or_assign(taskbar, element);
}
inline FrameworkElement discoverTaskbarElement(HWND taskbar) {
    discovery::probe("scan start");
    wchar_t className[64]{};
    if (!GetClassNameW(taskbar, className, 64)) { discovery::probe("scan: no class"); return nullptr; }
    const bool secondary = !wcscmp(className, L"Shell_SecondaryTrayWnd");
    const HWND bandWindow = secondary ? FindWindowExW(taskbar, nullptr, L"WorkerW", nullptr)
                                     : reinterpret_cast<HWND>(GetPropW(taskbar, L"TaskbandHWND"));
    if (!bandWindow) { discovery::probe("scan: no band window"); return nullptr; }
    const auto band = static_cast<uintptr_t>(GetWindowLongPtrW(bandWindow, 0));
    if (!band) { discovery::probe("scan: no band data"); return nullptr; }
    const auto xaml = discovery::rangeOf(GetModuleHandleW(L"Windows.UI.Xaml.dll"));
    if (!xaml.begin) { discovery::probe("scan: no xaml module"); return nullptr; }
    const auto controls = discovery::rangeOf(GetModuleHandleW(L"Windows.UI.Xaml.Controls.dll"));
    // The taskbar XAML tree mixes UWP XAML and WinUI objects, so traversal must
    // pass through both heaps to reach the UWP root reliably.
    const discovery::ImageRange hosts[] = {
        discovery::rangeOf(GetModuleHandleW(L"Taskbar.dll")),
        discovery::rangeOf(GetModuleHandleW(L"Taskbar.View.dll")),
        discovery::rangeOf(GetModuleHandleW(L"SystemTray.dll")),
        discovery::rangeOf(GetModuleHandleW(L"Microsoft.UI.Xaml.dll")),
        controls};
    const auto uwp = [&](uintptr_t vtable) { return xaml.contains(vtable) || controls.contains(vtable); };
    const auto followable = [&](uintptr_t vtable) {
        if (uwp(vtable)) return true;
        return std::any_of(std::begin(hosts), std::end(hosts), [&](const auto& range) { return range.contains(vtable); });
    };
    // Secondary taskbars link their XAML host from a different child object than
    // the primary band. Seed the bounded walk from every object the taskbar
    // window owns instead of assuming one fixed parent chain.
    std::vector<uintptr_t> seeds{band};
    const auto addSeed = [&](HWND window) {
        if (!window) return;
        const auto data = static_cast<uintptr_t>(GetWindowLongPtrW(window, 0));
        if (data >= 0x10000 && std::find(seeds.begin(), seeds.end(), data) == seeds.end()) seeds.push_back(data);
    };
    addSeed(taskbar);
    addSeed(bandWindow);
    EnumChildWindows(taskbar, [](HWND child, LPARAM reference) -> BOOL {
        auto* list = reinterpret_cast<std::vector<uintptr_t>*>(reference);
        const auto data = static_cast<uintptr_t>(GetWindowLongPtrW(child, 0));
        if (data >= 0x10000 && std::find(list->begin(), list->end(), data) == list->end()) list->push_back(data);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&seeds));
    std::deque<std::pair<uintptr_t, unsigned>> queue;
    std::unordered_set<uintptr_t> visited;
    for (const auto seed : seeds) {
        uintptr_t vtable{};
        if (!discovery::pointerAt(seed, vtable) || !followable(vtable)) continue;
        if (visited.insert(seed).second) queue.emplace_back(seed, 0);
    }
    unsigned inspected = 0, queries = 0, rooted = 0, rejected = 0;
    while (!queue.empty() && inspected < 2048) {
        const auto [address, depth] = queue.front();
        queue.pop_front();
        uintptr_t vtable{};
        if (!discovery::pointerAt(address, vtable) || !followable(vtable)) continue;
        ++inspected;
        if (uwp(vtable) && queries < 256) {
            ++queries;
            void* raw{};
            if (SUCCEEDED(discovery::queryElement(address, &raw)) && raw) {
                try {
                    FrameworkElement element{raw, winrt::take_ownership_from_abi};
                    const auto root = element.XamlRoot();
                    if (root) {
                        ++rooted;
                        const auto content = root.Content().try_as<FrameworkElement>();
                        if (content && discovery::hasTaskbarMarkers(content)) {
                            discovery::probe("scan: found taskbar root");
                            return content;
                        }
                    }
                    ++rejected;
                } catch (...) { ++rejected; }
            }
        }
        if (depth >= 6) continue;
        for (unsigned offset = 0; offset < 0x180; offset += sizeof(uintptr_t)) {
            uintptr_t target{};
            if (!discovery::pointerAt(address + offset, target) || target < 0x10000 || visited.contains(target)) continue;
            uintptr_t targetVtable{};
            if (!discovery::pointerAt(target, targetVtable) || !followable(targetVtable)) continue;
            visited.insert(target);
            queue.emplace_back(target, depth + 1);
            if (queue.size() > 4096) break;
        }
    }
    char summary[160]{};
    std::snprintf(summary, sizeof(summary), "scan: inspected=%u queries=%u rooted=%u rejected=%u",
        inspected, queries, rooted, rejected);
    discovery::probe(summary);
    return nullptr;
}
inline FrameworkElement taskbarElement(HWND taskbar) {
    if (auto cached = cachedTaskbarElement(taskbar)) return cached;
    constexpr GUID identity{0xdab69a79,0xfee0,0x33f0,{0xd8,0x1e,0x02,0x3f,0xbf,0x17,0x2b,0x51}};
    if (native_layout::matches(GetModuleHandleW(L"Taskbar.dll"), identity)) {
        try {
            if (auto element = exactTaskbarElement(taskbar)) {
                rememberTaskbarElement(taskbar, element);
                return element;
            }
        } catch (...) {}
    }
    try {
        auto element = discoverTaskbarElement(taskbar);
        if (element) rememberTaskbarElement(taskbar, element);
        return element;
    } catch (...) {
        return nullptr;
    }
}
}
