#include "TaskbarModuleProtocol.h"
#include "NativeTaskbarLayout.h"
#include "TaskbarContextMenu.h"
#include "TaskbarVisualLayout.h"
#include "TaskbarSmoothClip.h"
#include "TaskbarPopupPlacement.h"
#include "TaskbarButtonEdit.h"
#include "TaskbarComponentSnapshot.h"
#include "TaskbarTrayOrder.h"
#include "TaskbarComponentPlacement.h"
#include "TaskbarPlacementSurface.h"
#include <winrt/Windows.UI.ViewManagement.h>
#include <shellapi.h>
#include <CommCtrl.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <new>
#include <cstring>

namespace {
using namespace Nashella::explorer;
constexpr UINT_PTR subclassId = protocol;
// Explorer can invalidate its XAML root while the taskbar HWND is resized for a
// non-standard thickness. A single scan then observes detached elements
// (rooted=0) and used to abort the whole transaction, even though the next scan
// moments later succeeds. Retry the surface step on a timer so layout can settle.
constexpr UINT_PTR surfaceRetryTimer = 0x4E53;
// Geometry animation: interpolated HWND rect on a timer (ease-out cubic).
// 16 ms steps; per-frame work is SetWindowPos + clip recompute only -- no
// XAML rescan and no surface probe until the final frame.
constexpr UINT_PTR geometryAnimTimer = 0x4E54;
constexpr UINT geometryAnimMs = 240;
constexpr UINT geometryAnimStepMs = 16;
struct SurfaceSignal:std::enable_shared_from_this<SurfaceSignal> {
    HWND window{},owner{};
    Nashella::taskbar::SurfaceSpec spec;
    winrt::Windows::UI::Xaml::FrameworkElement root{nullptr};
    winrt::event_token resized{};
    bool subscribed=false,queued=false,finished=false;
    ULONGLONG started=0;HRESULT last=S_OK;unsigned generation=0;
    ~SurfaceSignal(){stop();}
    void stop() noexcept {
        finished=true;
        if(subscribed){try{root.SizeChanged(resized);}catch(...){}subscribed=false;}
    }
    void queue() noexcept {
        if(finished || queued)return;
        try {
            queued=true;
            root.Dispatcher().RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Low,[weak=weak_from_this()] {
                const auto current=weak.lock();if(!current || current->finished)return;
                current->queued=false;
                APPBARDATA bar{};bar.cbSize=sizeof(bar);
                const auto& policy=current->spec;
                const bool legacy=policy.edge==0 || policy.edge==2 || (policy.edge==3 && policy.widthPercent==100 && policy.thickness==48 &&
                    (SHAppBarMessage(ABM_GETSTATE,&bar)&ABS_AUTOHIDE));
                SurfaceGeometryReport geometry;
                const auto status=legacy?S_OK:component_layout::Session::surfaceStatus(current->window,policy,&geometry,current->root);
                geometry.status=status;
                if(SUCCEEDED(status) || GetTickCount64()-current->started>=2500) {
                    current->stop();PostMessageW(current->owner,surfaceReadyMessage,reinterpret_cast<WPARAM>(current->window),surfaceResult(current->generation,status));
                } else if(status!=current->last) {
                    current->last=status;PostMessageW(current->owner,surfaceDetailMessage,reinterpret_cast<WPARAM>(current->window),surfaceResult(current->generation,status));
                    COPYDATASTRUCT packet{surfaceGeometryProtocol,sizeof(geometry),&geometry};DWORD_PTR ignored{};
                    SendMessageTimeoutW(current->owner,WM_COPYDATA,reinterpret_cast<WPARAM>(current->window),reinterpret_cast<LPARAM>(&packet),
                        SMTO_ABORTIFHUNG,100,&ignored);
                }
            });
        }catch(...){stop();PostMessageW(owner,surfaceReadyMessage,reinterpret_cast<WPARAM>(window),surfaceResult(generation,E_ABORT));}
    }
    void begin() {
        started=GetTickCount64();
        resized=root.SizeChanged([weak=weak_from_this()](auto&&,auto&&){if(auto current=weak.lock())current->queue();});
        subscribed=true;queue();
    }
};
struct State {
    HWND window{};
    std::array<HWND, 16> popups{};
    visual_layout::Session visuals;
    smooth_clip::Session smooth;
    button_edit::Session buttonEdit;
    tray_order::Session trayOrder;
    bool detached = false;
    SIZE clipSize{};
    UINT clipDpi{};
    HWND owner{};
    HANDLE ownerProcess{};
    HANDLE stop{};
    HANDLE worker{};
    RECT original{};
    HMONITOR originalMonitor{};
    unsigned width = 100;
    unsigned thickness = 48;
    bool islands = false;
    bool regionSaved = false;
    HRGN originalRegion{};
    IslandMask lastMask{};
    bool maskApplied = false;
    std::shared_ptr<SurfaceSignal> surfaceSignal;
    unsigned surfaceGeneration=0;
    bool surfaceRetryPending=false;
    unsigned surfaceAttempt=0;
    struct GeometryAnimation {
        bool active = false;
        RECT start{}, target{}, last{};
        ULONGLONG startedAt = 0;
        UINT durationMs = geometryAnimMs;
    } geometryAnim;
    component_layout::Session placement; // Destroy before the mask state captured by its factory.
    bool enabled = false;
    bool restoring = false;
    bool nativeLayout = false;
    bool forceGeometry = false;
    unsigned edge = 3;
    unsigned originalEdge = 3;
};
struct RedrawGuard {
    HWND window{};
    explicit RedrawGuard(HWND hwnd) noexcept : window(hwnd) {
        if (window) SendMessageW(window, WM_SETREDRAW, FALSE, 0);
    }
    ~RedrawGuard() noexcept {
        if (window && IsWindow(window)) {
            SendMessageW(window, WM_SETREDRAW, TRUE, 0);
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
        }
    }
    RedrawGuard(const RedrawGuard&) = delete;
    RedrawGuard& operator=(const RedrawGuard&) = delete;
};
// Some Windows 11 builds refuse ABM_GETTASKBARPOS. Restore must still return a
// relocated taskbar to the edge the user actually had before our session.
unsigned edgeFromBounds(const RECT& rect, const MONITORINFO& monitor) noexcept {
    const auto gap = [](LONG a, LONG b) { return a < b ? b - a : a - b; };
    const auto& screen = monitor.rcMonitor;
    if (rect.right - rect.left >= rect.bottom - rect.top)
        return gap(rect.top, screen.top) < gap(screen.bottom, rect.bottom) ? 1u : 3u;
    return gap(rect.left, screen.left) < gap(screen.right, rect.right) ? 0u : 2u;
}
unsigned touchingEdgeFor(const RECT& rect, const MONITORINFO& monitor) noexcept {
    const auto& screen = monitor.rcMonitor;
    const bool horizontal = rect.right - rect.left >= rect.bottom - rect.top;
    if (horizontal && rect.left == screen.left && rect.right == screen.right &&
        rect.bottom - rect.top < screen.bottom - screen.top) {
        if (rect.top == screen.top) return 1u;
        if (rect.bottom == screen.bottom) return 3u;
    }
    if (!horizontal && rect.top == screen.top && rect.bottom == screen.bottom &&
        rect.right - rect.left < screen.right - screen.left) {
        if (rect.left == screen.left) return 0u;
        if (rect.right == screen.right) return 2u;
    }
    return 4u;
}
thread_local std::array<State*, 16> roots{};
bool deferSurface(HWND hwnd,State* state,winrt::Windows::UI::Xaml::FrameworkElement known=nullptr) noexcept {
    try {
        wchar_t name[64]{};
        if(GetClassNameW(hwnd,name,64) && !wcscmp(name,L"Nashella.Taskbar.ModuleFixture.1"))return true;
        // Reuse the root resolved for this transaction; a rescan after the
        // native resize is both slower and racy while Explorer lays out.
        const auto frame=known && known.XamlRoot()?known:context_menu::taskbarElement(hwnd);
        if(!frame || !frame.XamlRoot())return false;
        auto signal=std::make_shared<SurfaceSignal>();
        signal->window=hwnd;signal->owner=state->owner;signal->generation=state->surfaceGeneration;
        signal->spec={true,state->edge,state->width,state->thickness,state->detached || state->islands?16.:0.};
        signal->root=frame.XamlRoot().Content().try_as<winrt::Windows::UI::Xaml::FrameworkElement>();
        if(!signal->root)return false;
        state->surfaceSignal=signal;signal->begin();
        return true;
    }catch(...){return false;}
}
struct Watch {
    HWND target{};
    HANDLE owner{};
    HANDLE stop{};
    HMODULE module{};
};
bool saveRegion(State* state, HWND hwnd) {
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    if (!region) return false;
    if (GetWindowRgn(hwnd, region) == ERROR) { DeleteObject(region); region = nullptr; }
    state->originalRegion = region;
    state->regionSaved = true;
    return true;
}
bool taskbarWindow(HWND hwnd) {
    wchar_t name[64]{};
    return GetClassNameW(hwnd, name, 64) &&
        (!wcscmp(name, L"Shell_TrayWnd") || !wcscmp(name, L"Shell_SecondaryTrayWnd") ||
         !wcscmp(name, L"Nashella.Taskbar.ModuleFixture.1"));
}
bool trustedOwner(HWND owner, HANDLE& process) {
    wchar_t name[64]{};
    if (!GetClassNameW(owner, name, 64) || wcscmp(name, ownerClass)) return false;
    DWORD pid{};
    GetWindowThreadProcessId(owner, &pid);
    process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    std::array<wchar_t, 32768> ownerPath{}, dllPath{};
    DWORD count = static_cast<DWORD>(ownerPath.size());
    HMODULE module{};
    bool ok = QueryFullProcessImageNameW(process, 0, ownerPath.data(), &count) &&
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&trustedOwner), &module) &&
        GetModuleFileNameW(module, dllPath.data(), static_cast<DWORD>(dllPath.size()));
    if (ok) {
        auto* end = wcsrchr(dllPath.data(), L'\\');
        if (!end) ok = false;
        else {
            *(end + 1) = 0;
            ok = wcscat_s(dllPath.data(), dllPath.size(), L"NashellaTaskbarHost.exe") == 0 &&
                _wcsicmp(ownerPath.data(), dllPath.data()) == 0;
        }
    }
    if (!ok) { CloseHandle(process); process = nullptr; }
    return ok;
}
DWORD WINAPI watchOwner(void* parameter) {
    const auto value = *static_cast<Watch*>(parameter);
    delete static_cast<Watch*>(parameter);
    const HANDLE waits[]{value.stop, value.owner};
    const DWORD reason = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
    DWORD_PTR result{};
    // A synchronous round trip waits until the UI callback has returned before unloading.
    const UINT message = reason == WAIT_OBJECT_0 + 1 ? RegisterWindowMessageW(restoreMessage) : WM_NULL;
    const bool returned = reason != WAIT_FAILED && SendMessageTimeoutW(value.target, message, 0, 0,
        SMTO_ABORTIFHUNG | SMTO_BLOCK, 3000, &result);
    CloseHandle(value.owner);
    CloseHandle(value.stop);
    if (returned || !IsWindow(value.target)) FreeLibraryAndExitThread(value.module, 0);
    // A hung callback may still execute this DLL. Keep this one reference until process exit.
    return 1;
}
void positionPopup(HWND hwnd, State* state, WINDOWPOS* value) {
    if (!state || !state->enabled || state->restoring) return;
    RECT popup{}, panel{}; MONITORINFO monitor{sizeof(monitor)};
    if (!GetWindowRect(hwnd, &popup) || !GetWindowRect(state->window, &panel) || !GetMonitorInfoW(state->originalMonitor, &monitor)) return;
    if (!(value->flags & SWP_NOMOVE)) { const LONG w = popup.right - popup.left, h = popup.bottom - popup.top; popup = {value->x, value->y, value->x + w, value->y + h}; }
    if (!(value->flags & SWP_NOSIZE)) { popup.right = popup.left + value->cx; popup.bottom = popup.top + value->cy; }
    if (popup.right <= popup.left || popup.bottom <= popup.top) return;
    const auto point = popup_placement::position(panel, popup, monitor.rcMonitor, state->edge,
        MulDiv(8, static_cast<int>(GetDpiForWindow(state->window)), 96));
    value->x = point.x; value->y = point.y; value->flags &= ~SWP_NOMOVE;
}
LRESULT CALLBACK popupSubclass(HWND hwnd, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR reference) {
    auto* state = reinterpret_cast<State*>(reference);
    if (message == WM_NCDESTROY) {
        for (auto& window : state->popups) if (window == hwnd) window = nullptr;
        RemovePropW(hwnd, popup_placement::ownerProperty);
        RemoveWindowSubclass(hwnd, popupSubclass, subclassId + 1);
        return DefSubclassProc(hwnd, message, wp, lp);
    }
    if (message == WM_WINDOWPOSCHANGING && state->enabled && !state->restoring) {
        const auto result = DefSubclassProc(hwnd, message, wp, lp);
        positionPopup(hwnd, state, reinterpret_cast<WINDOWPOS*>(lp));
        return result;
    }
    return DefSubclassProc(hwnd, message, wp, lp);
}
void attachPopup(HWND window) {
    if (!popup_placement::overflow(window)) return;
    DWORD_PTR installed{};
    if (GetWindowSubclass(window, popupSubclass, subclassId + 1, &installed)) return;
    RECT rectangle{}; if (!GetWindowRect(window, &rectangle)) return;
    const auto monitor = MonitorFromRect(&rectangle, MONITOR_DEFAULTTONEAREST);
    State* target{};
    for (auto* state : roots) if (state && state->enabled && !state->restoring && state->originalMonitor == monitor) { target = state; break; }
    if (!target) return;
    for (auto& popup : target->popups) if (!popup) {
        if (SetWindowSubclass(window, popupSubclass, subclassId + 1, reinterpret_cast<DWORD_PTR>(target))) {
            popup = window;
            SetPropW(window, popup_placement::ownerProperty, target->owner);
        }
        break;
    }
}
void detachPopups(State* state) {
    for (auto& window : state->popups) if (window) {
        RemovePropW(window, popup_placement::ownerProperty);
        RemoveWindowSubclass(window, popupSubclass, subclassId + 1);
        if (IsWindowVisible(window)) {
            RECT rectangle{}; MONITORINFO monitor{sizeof(monitor)};
            if (GetWindowRect(window, &rectangle) && GetMonitorInfoW(state->originalMonitor, &monitor)) {
                const auto point = popup_placement::position(state->original, rectangle, monitor.rcMonitor, state->originalEdge,
                    MulDiv(8, static_cast<int>(GetDpiForWindow(state->window)), 96));
                SetWindowPos(window, nullptr, point.x, point.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
            }
        }
        window = nullptr;
    }
}
void dispose(State* state) {
    detachPopups(state);
    for (auto& root : roots) if (root == state) root = nullptr;
    if (state->stop) SetEvent(state->stop);
    if (state->worker) CloseHandle(state->worker);
    if (state->stop) CloseHandle(state->stop);
    if (state->ownerProcess) CloseHandle(state->ownerProcess);
    if (state->nativeLayout) native_layout::release();
    if (state->originalRegion) DeleteObject(state->originalRegion);
    delete state;
}
bool updateDetachedClip(HWND hwnd, State* state) {
    if (state->islands || state->restoring) return true;
    RECT window{};
    if (!GetWindowRect(hwnd, &window)) return false;
    MONITORINFO monitor{sizeof(monitor)};
    const bool visible = GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor) &&
        window.left >= monitor.rcMonitor.left && window.top >= monitor.rcMonitor.top &&
        window.right <= monitor.rcMonitor.right && window.bottom <= monitor.rcMonitor.bottom;
    if (!state->detached || !visible) { state->smooth.reset(); state->clipSize = {}; return true; }
    const LONG width = window.right - window.left, height = window.bottom - window.top;
    const UINT dpi = GetDpiForWindow(hwnd);
    if (state->clipSize.cx == width && state->clipSize.cy == height && state->clipDpi == dpi) return true;
    const int gap = MulDiv(6, static_cast<int>(dpi), 96);
    const RECT rectangle{gap, gap, width - gap, height - gap};
    // Unknown Windows 11 builds do not expose the XAML visual. The owner
    // process still shapes the floating panel with a native window region, so
    // a missing composition clip must not reject the detached geometry.
    if (!state->smooth.apply(hwnd, &rectangle, 1, 9.0f)) { state->clipSize = {}; return true; }
    state->clipSize = {width, height}; state->clipDpi = dpi;
    return true;
}
// Applies the XAML reflow/clip/surface stage of a configuration. Uses the
// generation already stored on the state so a later retry still matches the
// value returned to the owner. E_PENDING means the XAML root is not ready yet
// (or the surface reflow failed) and the caller should retry shortly.
HRESULT applyConfigSurface(HWND hwnd, State* state) noexcept {
    wchar_t name[64]{};
    const bool fixture = GetClassNameW(hwnd, name, 64) && !wcscmp(name, L"Nashella.Taskbar.ModuleFixture.1");
    const bool needsSurface = state->thickness != 48;
    const bool needsRoot = needsSurface || state->islands || state->detached;
    auto frame = needsRoot ? context_menu::taskbarElement(hwnd)
                           : winrt::Windows::UI::Xaml::FrameworkElement{nullptr};
    context_menu::discovery::probe(frame ? "config: root ok" : "config: no root");
    if (needsSurface && !fixture && (!frame || !frame.XamlRoot())) return E_PENDING;
    if (frame && frame.XamlRoot()) {
        try { state->smooth.bind(frame.XamlRoot().Content()); } catch (...) {}
    }
    if (!state->visuals.apply(hwnd, state->edge, state->thickness, frame)) {
        context_menu::discovery::probe("config: visuals failed");
        return needsSurface ? E_PENDING : E_FAIL;
    }
    // Resizing Shell_TrayWnd does not resize the window region Explorer keeps
    // for the previous thickness, which hides the added rows of a thicker bar.
    // Islands install their own region on every mask; a detached panel is inset
    // by the standard gap, so compare against that instead of the raw window.
    bool staleRegion = false;
    if (state->thickness != 48 && !state->islands) {
        RECT now{};
        HRGN current = CreateRectRgn(0, 0, 0, 0);
        if (current && GetWindowRect(hwnd, &now) && GetWindowRgn(hwnd, current) != ERROR) {
            const int gap = state->detached ? MulDiv(6, static_cast<int>(GetDpiForWindow(hwnd)), 96) : 0;
            RECT box{};
            const int needWidth = now.right - now.left - 2 * gap;
            const int needHeight = now.bottom - now.top - 2 * gap;
            staleRegion = GetRgnBox(current, &box) == SIMPLEREGION &&
                (box.right - box.left < needWidth || box.bottom - box.top < needHeight);
        }
        if (current) DeleteObject(current);
    }
    if (!state->islands && !updateDetachedClip(hwnd, state)) return E_FAIL;
    if (!state->islands && (staleRegion || state->maskApplied)) {
        if (staleRegion) context_menu::discovery::probe("config: region stale, cleared");
        SetWindowRgn(hwnd, nullptr, TRUE);
        state->maskApplied = false;
    }
    if (needsSurface)
        return deferSurface(hwnd, state, frame) ? S_OK : E_PENDING;
    // Standard attached geometry, the detached floating panel and thickness-48
    // islands are applied/verified through native window geometry and regions
    // (island masks come from the owner via UIA), so they must not depend on the
    // private surface probe.
    const bool nativeOnly = fixture || state->detached || state->islands || state->width == 100;
    if (nativeOnly) {
        PostMessageW(state->owner, surfaceReadyMessage, reinterpret_cast<WPARAM>(hwnd),
            surfaceResult(state->surfaceGeneration, S_OK));
        return S_OK;
    }
    return E_FAIL;
}
bool isModuleFixture(HWND hwnd) noexcept {
    wchar_t name[64]{};
    return GetClassNameW(hwnd, name, 64) && !wcscmp(name, L"Nashella.Taskbar.ModuleFixture.1");
}
bool animationsEnabled() noexcept {
    try {
        const winrt::Windows::UI::ViewManagement::UISettings settings;
        return settings.AnimationsEnabled();
    } catch (...) { return false; }
}
// Target rect with exactly the math the WM_WINDOWPOSCHANGING subclass enforces
// (TaskbarModule.cpp subclass handler), computed from the already-updated state.
bool computeGeometryTarget(HWND hwnd, State* state, RECT& target) noexcept {
    MONITORINFO monitor{sizeof(monitor)};
    HMONITOR targetMonitor = state->originalMonitor;
    if (!GetMonitorInfoW(targetMonitor, &monitor)) {
        targetMonitor = MonitorFromRect(&state->original, MONITOR_DEFAULTTONEAREST);
        if (!GetMonitorInfoW(targetMonitor, &monitor)) return false;
    }
    RECT current{};
    if (!GetWindowRect(hwnd, &current)) return false;
    const bool vertical = state->edge == 0 || state->edge == 2;
    const int full = vertical ? monitor.rcMonitor.bottom - monitor.rcMonitor.top
                              : monitor.rcMonitor.right - monitor.rcMonitor.left;
    const int extent = MulDiv(full, static_cast<int>(state->width), 100);
    const int thickness = MulDiv(static_cast<int>(state->thickness), static_cast<int>(GetDpiForWindow(hwnd)), 96);
    APPBARDATA appbar{}; appbar.cbSize = sizeof(appbar);
    const bool autoHide = (SHAppBarMessage(ABM_GETSTATE, &appbar) & ABS_AUTOHIDE) != 0;
    if (vertical) {
        target.left = autoHide ? current.left
                               : (state->edge == 0 ? monitor.rcMonitor.left : monitor.rcMonitor.right - thickness);
        target.top = monitor.rcMonitor.top + (full - extent) / 2;
        target.right = target.left + thickness;
        target.bottom = target.top + extent;
    } else {
        target.left = monitor.rcMonitor.left + (full - extent) / 2;
        target.top = autoHide ? current.top
                              : (state->edge == 1 ? monitor.rcMonitor.top : monitor.rcMonitor.bottom - thickness);
        target.right = target.left + extent;
        target.bottom = target.top + thickness;
    }
    return target.right > target.left && target.bottom > target.top;
}
void cancelGeometryAnim(HWND hwnd, State* state) noexcept {
    if (state) state->geometryAnim.active = false;
    if (hwnd) KillTimer(hwnd, geometryAnimTimer);
}
// Islands: the canonical mask (state->lastMask) describes the pre-animation
// rect. Scaling its window-relative rects proportionally to the current rect
// keeps the native region/composition clip tracking the window mid-flight; the
// owner's exact UIA mask replaces it after the final frame. Scaling always
// starts from lastMask, never from the previous scaled frame.
bool applyScaledIslandMask(HWND hwnd, State* state, const RECT& current) noexcept {
    if (!state->islands || !state->maskApplied || !state->lastMask.count || state->placement.ownsClip()) return true;
    const LONG oldW = state->lastMask.bounds.right - state->lastMask.bounds.left;
    const LONG oldH = state->lastMask.bounds.bottom - state->lastMask.bounds.top;
    const LONG newW = current.right - current.left, newH = current.bottom - current.top;
    if (oldW <= 0 || oldH <= 0 || newW <= 0 || newH <= 0) return true;
    IslandMask scaled{};
    scaled.bounds = current;
    scaled.count = state->lastMask.count;
    for (unsigned i = 0; i < scaled.count; ++i) {
        const RECT& r = state->lastMask.rectangles[i];
        RECT s{static_cast<LONG>(MulDiv(static_cast<int>(r.left), static_cast<int>(newW), static_cast<int>(oldW))),
               static_cast<LONG>(MulDiv(static_cast<int>(r.top), static_cast<int>(newH), static_cast<int>(oldH))),
               static_cast<LONG>(MulDiv(static_cast<int>(r.right), static_cast<int>(newW), static_cast<int>(oldW))),
               static_cast<LONG>(MulDiv(static_cast<int>(r.bottom), static_cast<int>(newH), static_cast<int>(oldH)))};
        s.left = (std::max)(0L, (std::min)(s.left, newW));
        s.top = (std::max)(0L, (std::min)(s.top, newH));
        s.right = (std::max)(s.left, (std::min)(s.right, newW));
        s.bottom = (std::max)(s.top, (std::min)(s.bottom, newH));
        if (s.right <= s.left || s.bottom <= s.top) return true;
        scaled.rectangles[i] = s;
    }
    placement_surface::apply(hwnd, state->smooth, scaled);
    return true;
}
void advanceGeometryAnim(HWND hwnd, State* state) noexcept {
    auto& anim = state->geometryAnim;
    if (!anim.active) return;
    if (!IsWindow(hwnd)) { anim.active = false; return; }
    const ULONGLONG now = GetTickCount64();
    const ULONGLONG elapsed = now >= anim.startedAt ? now - anim.startedAt : 0;
    const bool done = anim.durationMs == 0 || elapsed >= anim.durationMs;
    RECT next = anim.target;
    if (!done) {
        const double t = static_cast<double>(elapsed) / static_cast<double>(anim.durationMs);
        const double u = 1.0 - t;
        const double eased = 1.0 - u * u * u; // ease-out cubic
        const auto mix = [&](LONG from, LONG to) {
            return static_cast<LONG>(std::llround(static_cast<double>(from) +
                                                   (static_cast<double>(to) - static_cast<double>(from)) * eased));
        };
        next = {mix(anim.start.left, anim.target.left), mix(anim.start.top, anim.target.top),
                mix(anim.start.right, anim.target.right), mix(anim.start.bottom, anim.target.bottom)};
    }
    if (!EqualRect(&next, &anim.last)) {
        anim.last = next;
        SetWindowPos(hwnd, nullptr, next.left, next.top, next.right - next.left, next.bottom - next.top,
                     SWP_NOACTIVATE | SWP_NOZORDER);
        // WM_WINDOWPOSCHANGED already refreshes the detached clip; islands
        // need the scaled mask here (their clip is not size-driven).
        if (state->islands) applyScaledIslandMask(hwnd, state, next);
        else if (state->detached) updateDetachedClip(hwnd, state);
    }
    if (!done) return;
    anim.active = false;
    KillTimer(hwnd, geometryAnimTimer);
    context_menu::discovery::probe("config: geometry anim done");
    {
        // Final frame only: the surface stage runs exactly as the synchronous
        // path ran it, under the same redraw guard as before.
        const RedrawGuard redrawGuard(hwnd);
        const HRESULT surface = applyConfigSurface(hwnd, state);
        if (SUCCEEDED(surface)) return;
        if (surface == E_PENDING && state->thickness != 48) {
            context_menu::discovery::probe("config: surface retry scheduled");
            state->surfaceRetryPending = true;
            state->surfaceAttempt = 0;
            SetTimer(hwnd, surfaceRetryTimer, 100, nullptr);
            return;
        }
        context_menu::discovery::probe("config: geometry anim surface failed");
        PostMessageW(state->owner, surfaceReadyMessage, reinterpret_cast<WPARAM>(hwnd),
            surfaceResult(state->surfaceGeneration, E_FAIL));
    }
}
void suspendAllVisuals(HWND owner) {
    for (const auto* name : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) {
        HWND window{};
        for (unsigned count = 0; count < 16 && (window = FindWindowExW(nullptr, window, name, nullptr)); ++count) {
            DWORD_PTR ignored{};
            SendMessageTimeoutW(window, RegisterWindowMessageW(suspendVisualsMessage), protocol,
                reinterpret_cast<LPARAM>(owner), SMTO_ABORTIFHUNG | SMTO_BLOCK, 1000, &ignored);
        }
    }
}
LRESULT CALLBACK subclass(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
                          UINT_PTR, DWORD_PTR reference) {
    auto* state = reinterpret_cast<State*>(reference);
    if (message == RegisterWindowMessageW(suspendVisualsMessage) && wparam == protocol &&
        reinterpret_cast<HWND>(lparam) == state->owner) {
        state->visuals.suspend(); return TRUE;
    }
    if (message == RegisterWindowMessageW(restoreMessage) || message == WM_NCDESTROY) {
        cancelGeometryAnim(hwnd, state);
        state->surfaceSignal.reset();
        const bool placementRestored=state->placement.reset();
        const bool trayRestored=state->trayOrder.reset();
        const bool buttonRestored=state->buttonEdit.reset(); // Includes owner-death recovery before DLL teardown.
        state->restoring = true;
        detachPopups(state);
        suspendAllVisuals(state->owner);
        state->visuals.reset();
        state->smooth.reset();
        if ((state->nativeLayout || (state->enabled && state->edge != state->originalEdge)) &&
            message != WM_NCDESTROY) {
            if (state->nativeLayout) native_layout::setEdge(state->originalEdge);
            DWORD_PTR changed{};
            SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"TraySettings"),
                                SMTO_ABORTIFHUNG, 100, &changed);
            DWORD_PTR edgeResult{};
            RECT current{};
            MONITORINFO currentInfo{sizeof(currentInfo)};
            const bool alreadyOriginal = GetWindowRect(hwnd, &current) &&
                GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &currentInfo) &&
                touchingEdgeFor(current, currentInfo) == state->originalEdge;
            if (!alreadyOriginal)
                SendMessageTimeoutW(hwnd, 0x5ca, 6, state->originalEdge, SMTO_ABORTIFHUNG, 1000, &edgeResult);
            context_menu::discovery::probe("restore: edge notify");
        }
        if (state->regionSaved && message != WM_NCDESTROY) {
            HRGN copy = nullptr;
            if (state->originalRegion) {
                copy = CreateRectRgn(0, 0, 0, 0);
                if (copy) CombineRgn(copy, state->originalRegion, nullptr, RGN_COPY);
            }
            if (!SetWindowRgn(hwnd, copy, TRUE) && copy) DeleteObject(copy);
        }
        RemoveWindowSubclass(hwnd, subclass, subclassId);
        if (message != WM_NCDESTROY && state->enabled)
            SetWindowPos(hwnd, nullptr, state->original.left, state->original.top,
                         state->original.right - state->original.left,
                         state->original.bottom - state->original.top,
                         SWP_NOACTIVATE | SWP_NOZORDER);
        KillTimer(hwnd, surfaceRetryTimer);
        dispose(state);
        if(message!=WM_NCDESTROY)return placementRestored && trayRestored && buttonRestored ? TRUE : FALSE;
        return DefSubclassProc(hwnd, message, wparam, lparam);
    }
    if (message == WM_TIMER && wparam == geometryAnimTimer) {
        advanceGeometryAnim(hwnd, state);
        return 0;
    }
    if (message == WM_TIMER && wparam == surfaceRetryTimer) {
        KillTimer(hwnd, surfaceRetryTimer);
        if (!state->surfaceRetryPending) return 0;
        const RedrawGuard redrawGuard(hwnd);
        const HRESULT surface = applyConfigSurface(hwnd, state);
        if (SUCCEEDED(surface)) {
            state->surfaceRetryPending = false;
            state->surfaceAttempt = 0;
            context_menu::discovery::probe("config: surface retry ok");
            return 0;
        }
        if (++state->surfaceAttempt > 6) {
            state->surfaceRetryPending = false;
            cancelGeometryAnim(hwnd, state);
            context_menu::discovery::probe("config: surface retry failed");
            PostMessageW(state->owner, surfaceReadyMessage, reinterpret_cast<WPARAM>(hwnd),
                surfaceResult(state->surfaceGeneration, E_FAIL));
            return 0;
        }
        SetTimer(hwnd, surfaceRetryTimer, 120, nullptr);
        return 0;
    }
    if (message == WM_COPYDATA && reinterpret_cast<HWND>(wparam) == state->owner) {
        const auto* packet = reinterpret_cast<const COPYDATASTRUCT*>(lparam);
        if(packet && (packet->dwData==placementProtocol || packet->dwData==placementStatusProtocol) && packet->cbData==sizeof(ComponentLayoutRequest) && packet->lpData) {
            const auto request=*static_cast<const ComponentLayoutRequest*>(packet->lpData);
            if(!validComponentLayout(request) || (packet->dwData==placementStatusProtocol && request.count))return FALSE;
            HRESULT status=S_OK;
            if(packet->dwData==placementProtocol) {
                try {
                if(!state->buttonEdit.reset() || !state->trayOrder.reset())status=E_ABORT;
                component_layout::ClipFactory clip;
                if(state->islands)clip=[hwnd,state](auto boxes,double width,double height) {
                    return placement_surface::prepare(hwnd,state->smooth,state->lastMask,state->maskApplied,boxes,width,height);
                };
                unsigned measuredEdge=state->edge;
                if(!state->enabled) {
                    MONITORINFO monitor{sizeof(monitor)};
                    if(!GetMonitorInfoW(state->originalMonitor,&monitor))status=E_ABORT;
                    else measuredEdge=state->original.bottom==monitor.rcMonitor.bottom?3u:
                        state->original.top==monitor.rcMonitor.top?1u:4u;
                }
                const Nashella::taskbar::SurfaceSpec surface{true,measuredEdge,state->enabled?state->width:100u,state->enabled?state->thickness:48u,
                    state->detached || state->islands?16.:0.};
                if(SUCCEEDED(status))status=state->placement.configure(hwnd,request,{},std::move(clip),surface);
                if(SUCCEEDED(status) && request.count)state->placement.notifyFailure(state->owner,hwnd,request.serial);
                }catch(...){status=winrt::to_hresult();}
            }
            const auto report=state->placement.report(status);
            COPYDATASTRUCT reply{placementReportProtocol,sizeof(report),const_cast<ComponentLayoutReport*>(&report)};
            DWORD_PTR received{};
            return SendMessageTimeoutW(state->owner,WM_COPYDATA,reinterpret_cast<WPARAM>(hwnd),reinterpret_cast<LPARAM>(&reply),
                SMTO_ABORTIFHUNG|SMTO_BLOCK,1000,&received) && received;
        }
        if (packet && packet->dwData == componentInspectProtocol && packet->cbData == sizeof(Configuration) && packet->lpData) {
            const auto& request = *static_cast<const Configuration*>(packet->lpData);
            if (request.size != sizeof(Configuration) || request.version != 3 || request.enabled) return FALSE;
            auto snapshot = components::inspect(hwnd);
            if(!snapshot)return FALSE;
            COPYDATASTRUCT reply{componentSnapshotProtocol, sizeof(*snapshot), snapshot.get()};
            DWORD_PTR received{};
            return SendMessageTimeoutW(state->owner, WM_COPYDATA, reinterpret_cast<WPARAM>(hwnd),
                reinterpret_cast<LPARAM>(&reply), SMTO_ABORTIFHUNG | SMTO_BLOCK, 1000, &received) && received && SUCCEEDED(snapshot->status);
        }
        if (packet && packet->dwData == editProtocol && packet->cbData == sizeof(EditRequest) && packet->lpData) {
            const auto request = *static_cast<const EditRequest*>(packet->lpData);
            if (request.size != sizeof(request) || request.version != 1 || request.action > EditAction::TrayOrder) return FALSE;
            HRESULT status = S_OK;
            if(request.action!=EditAction::Inspect && request.action!=EditAction::Status && !state->placement.reset())return FALSE;
            if (request.action == EditAction::Begin) {
                // Experiment never combines with resizing, islands or native edge changes.
                status = state->enabled ? E_ACCESSDENIED : state->buttonEdit.begin(hwnd);
            } else if (request.action == EditAction::Place) {
                status = state->enabled ? E_ACCESSDENIED : state->buttonEdit.position(hwnd, request.position);
            } else if (request.action == EditAction::AfterWidgets) {
                status = state->enabled ? E_ACCESSDENIED : state->buttonEdit.afterWidgets(hwnd, request.position);
            } else if (request.action == EditAction::TrayOrder) {
                status=(!std::isfinite(request.position) || request.position<0 || request.position>=24 || std::floor(request.position)!=request.position)
                    ? E_ACCESSDENIED : state->trayOrder.apply(hwnd,static_cast<unsigned>(request.position));
            } else if (request.action == EditAction::TrayClockFirst) {
                status=(request.position!=0 && request.position!=1) ? E_ACCESSDENIED : state->trayOrder.clockBeforeQuickSettings(hwnd,request.position==1);
            } else if (request.action == EditAction::ResetTaskView) {
                if(!state->buttonEdit.reset())status=E_FAIL;
            } else if (request.action == EditAction::Preview && !state->buttonEdit.preview()) status = E_FAIL;
            else if (request.action == EditAction::Reset) {
                const bool tray=state->trayOrder.reset(), button=state->buttonEdit.reset();
                if(!tray || !button)status=E_FAIL;
            }
            EditReport report;
            if(request.action==EditAction::TrayClockFirst || request.action==EditAction::TrayOrder)report.status=status;
            else report=state->buttonEdit.report(hwnd,status);
            COPYDATASTRUCT reply{editReportProtocol, sizeof(report), &report};
            DWORD_PTR received{};
            return SendMessageTimeoutW(state->owner, WM_COPYDATA, reinterpret_cast<WPARAM>(hwnd),
                reinterpret_cast<LPARAM>(&reply), SMTO_ABORTIFHUNG | SMTO_BLOCK, 1000, &received) && received && SUCCEEDED(report.status);
        }
        if (packet && packet->dwData == islandsProtocol && packet->cbData == sizeof(IslandMask) && packet->lpData) {
            if (!state->islands) return FALSE;
            const auto& mask = *static_cast<const IslandMask*>(packet->lpData);
            // A slot transaction owns its mask until reset. UIA snapshots may
            // still describe the old parents and must not re-clip moved items.
            if(state->placement.ownsClip())return TRUE;
            RECT now{};
            if(!GetWindowRect(hwnd,&now) || !EqualRect(&now,&mask.bounds))return FALSE;
            if(state->maskApplied && !std::memcmp(&mask,&state->lastMask,sizeof(mask)))return TRUE;
            return placement_surface::applyPacket(hwnd,state->smooth,state->lastMask,state->maskApplied,mask)?TRUE:FALSE;
        }
        if (packet && packet->dwData == protocol && packet->cbData == sizeof(Configuration) && packet->lpData) {
            const auto config = *static_cast<const Configuration*>(packet->lpData);
            if (config.size != sizeof(config) || config.version != 3 || config.widthPercent < 40 ||
                config.widthPercent > 100 || config.enabled > 1 || config.edge > 3 ||
                config.thickness < 48u || config.thickness > 96 || config.islands > 1 || config.detached > 1) return FALSE;
            if (!config.enabled) return TRUE; // Attach handshake must not change Windows.
            bool cancelledAnim = false;
            RECT cancelledTarget{};
            if (state->geometryAnim.active) { cancelledAnim = true; cancelledTarget = state->geometryAnim.target; }
            cancelGeometryAnim(hwnd, state);
            context_menu::discovery::probe("config: enter");
            const RedrawGuard redrawGuard(hwnd);
            RECT rect{};
            GetWindowRect(hwnd, &rect);
            const bool vertical = config.edge == 0 || config.edge == 2;
            const bool edgeChanged = state->edge != config.edge;
            const bool firstNativeLayout = vertical && !state->nativeLayout;
            if (vertical || state->nativeLayout) {
                if (!state->nativeLayout) {
                    state->nativeLayout = native_layout::acquire();
                    if (!state->nativeLayout) return FALSE;
                }
                if ((edgeChanged || firstNativeLayout) && !native_layout::setEdge(config.edge)) return FALSE;
            }
            if (config.islands && !state->regionSaved) {
                HRGN saved = CreateRectRgn(0, 0, 0, 0);
                if (!saved) return FALSE;
                if (GetWindowRgn(hwnd, saved) == ERROR) { DeleteObject(saved); saved = nullptr; }
                state->originalRegion = saved;
                state->regionSaved = true;
            }
            state->islands = config.islands != 0;
            state->detached = config.detached != 0;
            state->clipSize = {};
            const bool visualsChanged = !state->enabled || edgeChanged || state->thickness != config.thickness;
            APPBARDATA shared{}; shared.cbSize = sizeof(shared);
            const bool gotSharedEdge = SHAppBarMessage(ABM_GETTASKBARPOS, &shared) != 0;
            const bool forceGeometry = config.edge == 1 || (FindWindowW(L"Shell_TrayWnd", nullptr) != hwnd && gotSharedEdge && config.edge != shared.uEdge);
            const bool geometryChanged = visualsChanged || state->width != config.widthPercent || state->forceGeometry != forceGeometry;
            state->forceGeometry = forceGeometry;
            if (visualsChanged) {
                state->visuals.suspend();
                // Explorer rebuilds its XAML island when the frame thickness or
                // the edge changes, so a clip bound to the previous tree would be
                // dead. Rebind lazily on the next mask/surface apply.
                state->smooth.reset();
            }
            state->thickness = config.thickness;
            state->edge = config.edge;
            state->width = config.widthPercent;
            state->enabled = true;
            if (edgeChanged || firstNativeLayout) {
                DWORD_PTR changed{};
                if (state->nativeLayout) SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
                    reinterpret_cast<LPARAM>(L"TraySettings"), SMTO_ABORTIFHUNG, 100, &changed);
                // Undocumented Explorer edge notification must reach this HWND:
                // FindWindowW("Shell_TrayWnd") is the primary panel only, so a
                // DISPLAY2 panel never received it and stayed on the old edge.
                DWORD_PTR edgeResult{};
                SendMessageTimeoutW(hwnd, 0x5ca, 6, config.edge, SMTO_ABORTIFHUNG, 1000, &edgeResult);
                context_menu::discovery::probe("config: edge notify");
            }
            bool geometryAnimStarted = false;
            if (geometryChanged) {
                RECT target{};
                // Animate only on the same edge/monitor: an edge switch rebuilds
                // Explorer's island, and the fixture asserts synchronous geometry.
                if (!edgeChanged && !firstNativeLayout && !isModuleFixture(hwnd) && animationsEnabled() &&
                    computeGeometryTarget(hwnd, state, target) && !EqualRect(&rect, &target)) {
                    state->geometryAnim = {true, rect, target, rect, GetTickCount64(), geometryAnimMs};
                    KillTimer(hwnd, geometryAnimTimer);
                    SetTimer(hwnd, geometryAnimTimer, geometryAnimStepMs, nullptr);
                    geometryAnimStarted = true;
                    context_menu::discovery::probe("config: geometry anim start");
                } else if (!vertical && config.widthPercent == 100) {
                    MONITORINFO monitor{sizeof(monitor)};
                    if (!GetMonitorInfoW(state->originalMonitor, &monitor)) return FALSE;
                    const int thickness = MulDiv(static_cast<int>(state->thickness), static_cast<int>(GetDpiForWindow(hwnd)), 96);
                    SetWindowPos(hwnd, nullptr, monitor.rcMonitor.left,
                        config.edge == 1 ? monitor.rcMonitor.top : monitor.rcMonitor.bottom - thickness,
                        monitor.rcMonitor.right - monitor.rcMonitor.left, thickness, SWP_NOACTIVATE | SWP_NOZORDER);
                } else SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
            } else if (cancelledAnim) {
                // A geometry-neutral config arrived mid-flight: settle on the
                // interrupted animation's target instead of resting mid-rect.
                SetWindowPos(hwnd, nullptr, cancelledTarget.left, cancelledTarget.top,
                             cancelledTarget.right - cancelledTarget.left,
                             cancelledTarget.bottom - cancelledTarget.top,
                             SWP_NOACTIVATE | SWP_NOZORDER);
            }
            if (config.edge == 3 && state->nativeLayout) {
                // Return to the standard bottom path so the normal autohide API remains available.
                state->nativeLayout = false;
                native_layout::release();
            }
            // Apply the XAML reflow/clip/surface stage. Root discovery can miss
            // while Explorer rebuilds its island after the resize, so a failure
            // there is retried on a timer instead of aborting the transaction.
            KillTimer(hwnd, surfaceRetryTimer);
            state->surfaceRetryPending = false;
            state->surfaceAttempt = 0;
            if(!++state->surfaceGeneration)++state->surfaceGeneration;
            // Animated path: the surface stage (visuals/clip/probe) runs once on
            // the final animation frame, not per frame and not before the HWND
            // reaches its target size. The generation returned here is the one
            // the final frame reports through surfaceReadyMessage.
            if (geometryAnimStarted) return state->surfaceGeneration;
            const HRESULT surface = applyConfigSurface(hwnd, state);
            if (SUCCEEDED(surface)) return state->surfaceGeneration;
            if (surface == E_PENDING && state->thickness != 48) {
                context_menu::discovery::probe("config: surface retry scheduled");
                state->surfaceRetryPending = true;
                SetTimer(hwnd, surfaceRetryTimer, 100, nullptr);
                return state->surfaceGeneration;
            }
            return FALSE;
        }
        return FALSE;
    }
    if (message == WM_WINDOWPOSCHANGING && state->enabled && !state->restoring &&
        !(state->edge == 3 && state->width == 100 && state->thickness == 48 && !state->forceGeometry)) {
        // Our own animation drives intermediate rects; rewriting them to the
        // final geometry here would collapse the animation to a jump.
        if (state->geometryAnim.active) return DefSubclassProc(hwnd, message, wparam, lparam);
        const LRESULT result = DefSubclassProc(hwnd, message, wparam, lparam);
        auto* position = reinterpret_cast<WINDOWPOS*>(lparam);
        MONITORINFO monitor{sizeof(monitor)};
        HMONITOR targetMonitor = state->originalMonitor;
        if (!GetMonitorInfoW(targetMonitor, &monitor)) {
            targetMonitor = MonitorFromRect(&state->original, MONITOR_DEFAULTTONEAREST);
        }
        if (GetMonitorInfoW(targetMonitor, &monitor)) {
            const bool vertical = state->edge == 0 || state->edge == 2;
            const int full = vertical ? monitor.rcMonitor.bottom - monitor.rcMonitor.top : monitor.rcMonitor.right - monitor.rcMonitor.left;
            const int extent = MulDiv(full, static_cast<int>(state->width), 100);
            RECT current{};
            GetWindowRect(hwnd, &current);
            APPBARDATA appbar{}; appbar.cbSize = sizeof(appbar);
            const bool autoHide = (SHAppBarMessage(ABM_GETSTATE, &appbar) & ABS_AUTOHIDE) != 0;
            if (position->flags & SWP_NOMOVE) { position->x = current.left; position->y = current.top; }
            if (position->flags & SWP_NOSIZE) position->cy = current.bottom - current.top;
            if (vertical) {
                const int thickness = MulDiv(static_cast<int>(state->thickness), static_cast<int>(GetDpiForWindow(hwnd)), 96);
                const int aligned = state->edge == 0 ? monitor.rcMonitor.left : monitor.rcMonitor.right - thickness;
                if (!autoHide) position->x = aligned;
                position->y = monitor.rcMonitor.top + (full - extent) / 2;
                position->cx = thickness;
                position->cy = extent;
            } else {
                const int thickness = MulDiv(static_cast<int>(state->thickness), static_cast<int>(GetDpiForWindow(hwnd)), 96);
                position->x = monitor.rcMonitor.left + (full - extent) / 2;
                const int aligned = state->edge == 1 ? monitor.rcMonitor.top : monitor.rcMonitor.bottom - thickness;
                if (!autoHide) position->y = aligned;
                position->cx = extent;
                position->cy = thickness;
            }
            if (position->x == current.left && position->y == current.top) position->flags |= SWP_NOMOVE;
            else position->flags &= ~SWP_NOMOVE;
            if (position->cx == current.right - current.left && position->cy == current.bottom - current.top) position->flags |= SWP_NOSIZE;
            else position->flags &= ~SWP_NOSIZE;
        }
        return result;
    }
    if (message == WM_WINDOWPOSCHANGED && state->enabled && !state->restoring) {
        const auto result = DefSubclassProc(hwnd, message, wparam, lparam);
        updateDetachedClip(hwnd, state);
        return result;
    }
    return DefSubclassProc(hwnd, message, wparam, lparam);
}
}

extern "C" __declspec(dllexport) LRESULT CALLBACK NashellaTaskbarHook(int code, WPARAM wparam, LPARAM lparam) {
    if (code >= 0) {
        const auto* call = reinterpret_cast<const CWPSTRUCT*>(lparam);
        if (call && (call->message == WM_WINDOWPOSCHANGING || call->message == WM_CREATE || call->message == WM_SHOWWINDOW)) {
            attachPopup(call->hwnd);
            DWORD_PTR reference{};
            if (call->message == WM_WINDOWPOSCHANGING && GetWindowSubclass(call->hwnd, popupSubclass, subclassId + 1, &reference))
                positionPopup(call->hwnd, reinterpret_cast<State*>(reference), reinterpret_cast<WINDOWPOS*>(call->lParam));
        }
        if (call && call->message == RegisterWindowMessageW(Nashella::explorer::attachMessage) &&
            call->wParam == Nashella::explorer::protocol && taskbarWindow(call->hwnd)) {
            DWORD_PTR existing{};
            if (!GetWindowSubclass(call->hwnd, subclass, subclassId, &existing)) {
                auto* state = new(std::nothrow) State;
                if (state) {
                    state->owner = reinterpret_cast<HWND>(call->lParam);
                    state->window = call->hwnd;
                    if (trustedOwner(state->owner, state->ownerProcess) && GetWindowRect(call->hwnd, &state->original) && saveRegion(state, call->hwnd)) {
                        state->originalMonitor = MonitorFromWindow(call->hwnd, MONITOR_DEFAULTTONEAREST);
                        MONITORINFO info{sizeof(info)};
                        const bool haveInfo = GetMonitorInfoW(state->originalMonitor, &info) != FALSE;
                        const unsigned touching = haveInfo ? touchingEdgeFor(state->original, info) : 4u;
                        if (touching <= 3u) {
                            state->originalEdge = touching;
                        } else if (call->hwnd == FindWindowW(L"Shell_TrayWnd", nullptr)) {
                            APPBARDATA appbar{}; appbar.cbSize = sizeof(appbar);
                            appbar.hWnd = call->hwnd;
                            if (SHAppBarMessage(ABM_GETTASKBARPOS, &appbar))
                                state->originalEdge = appbar.uEdge;
                            else if (haveInfo)
                                state->originalEdge = edgeFromBounds(state->original, info);
                        } else if (haveInfo) {
                            state->originalEdge = edgeFromBounds(state->original, info);
                        }
                        state->edge = state->originalEdge;
                        state->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                        auto* watch = new(std::nothrow) Watch;
                        bool prepared = state->stop && watch;
                        if (prepared) {
                            watch->target = call->hwnd;
                            prepared = DuplicateHandle(GetCurrentProcess(), state->ownerProcess, GetCurrentProcess(), &watch->owner, 0, FALSE, DUPLICATE_SAME_ACCESS)
                                && DuplicateHandle(GetCurrentProcess(), state->stop, GetCurrentProcess(), &watch->stop, 0, FALSE, DUPLICATE_SAME_ACCESS);
                        }
                        if (prepared && SetWindowSubclass(call->hwnd, subclass, subclassId, reinterpret_cast<DWORD_PTR>(state))) {
                            if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                                    reinterpret_cast<LPCWSTR>(&NashellaTaskbarHook), &watch->module))
                                state->worker = CreateThread(nullptr, 0, watchOwner, watch, 0, nullptr);
                            if (state->worker) {
                                state->visuals.prepare(call->hwnd);
                                for (auto& root : roots) if (!root) { root = state; break; }
                                state = nullptr;
                            }
                            else RemoveWindowSubclass(call->hwnd, subclass, subclassId);
                        }
                        if (state && watch) {
                            if (watch->owner) CloseHandle(watch->owner);
                            if (watch->stop) CloseHandle(watch->stop);
                            if (watch->module) FreeLibrary(watch->module);
                            delete watch;
                        }
                    }
                    if (state) dispose(state);
                }
            }
        }
    }
    return CallNextHookEx(nullptr, code, wparam, lparam);
}

// Separate entry point in the SAME module: no State, subclass, geometry,
// popup attachment or restore message. May coexist with an appearance session.
extern "C" __declspec(dllexport) LRESULT CALLBACK NashellaTaskbarInspectHook(int code, WPARAM wparam, LPARAM lparam) {
    if (code>=0) {
        const auto* call=reinterpret_cast<const CWPSTRUCT*>(lparam);
        if (call && call->message==RegisterWindowMessageW(componentObserveMessage) &&
            call->wParam==protocol && taskbarWindow(call->hwnd)) {
            const auto observer=reinterpret_cast<HWND>(call->lParam);
            HANDLE process{};
            if (trustedOwner(observer,process)) {
                CloseHandle(process);
                // A timed-out SendMessage can still be executing on this thread
                // after the host unhooks. Retain this diagnostic image once per
                // Explorer process, so that late completion cannot unload code.
                // No workers, subscriptions or XAML refs survive the callback.
                static const bool retained=[] {
                    HMODULE image{};
                    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                        reinterpret_cast<LPCWSTR>(&NashellaTaskbarInspectHook),&image)!=FALSE;
                }();
                if (retained) {
                    const auto snapshot=components::inspect(call->hwnd);
                    if(!snapshot)return CallNextHookEx(nullptr,code,wparam,lparam);
                    COPYDATASTRUCT packet{componentSnapshotProtocol,sizeof(*snapshot),snapshot.get()};
                    DWORD_PTR accepted{};
                    SendMessageTimeoutW(observer,WM_COPYDATA,reinterpret_cast<WPARAM>(call->hwnd),
                        reinterpret_cast<LPARAM>(&packet),SMTO_ABORTIFHUNG,1000,&accepted);
                }
            }
        }
    }
    return CallNextHookEx(nullptr,code,wparam,lparam);
}

