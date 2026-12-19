#pragma once
#include <d2d1.h>
#include <windows.graphics.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <wrl/client.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace Nashella::explorer::smooth_clip {
using Microsoft::WRL::ComPtr;
using Interop = ABI::Windows::Graphics::IGeometrySource2DInterop;
// The taskbar backdrop is painted by Taskbar.TaskbarBackground (BackgroundControl),
// not by the XAML content root: clipping the root leaves the bar untouched. Clip
// that element so the composition clip can cut the painted bar into rounded,
// anti-aliased islands on any Windows 11 tree that exposes it.
inline winrt::Windows::UI::Xaml::UIElement preferredVisualRoot(
    const winrt::Windows::UI::Xaml::UIElement& root, bool* backgroundFound = nullptr) {
    using namespace winrt::Windows::UI::Xaml;
    if (backgroundFound) *backgroundFound = false;
    if (!root) return root;
    UIElement control{nullptr};
    std::vector<DependencyObject> stack{root};
    unsigned visited = 0;
    while (!stack.empty() && visited++ < 1024) {
        auto node = stack.back(); stack.pop_back();
        try {
            if (auto element = node.try_as<FrameworkElement>()) {
                if (element.Name() == L"BackgroundControl") control = element;
            }
        } catch (...) {}
        try {
            const int count = Media::VisualTreeHelper::GetChildrenCount(node);
            for (int i = 0; i < count && stack.size() < 1024; ++i)
                stack.push_back(Media::VisualTreeHelper::GetChild(node, i));
        } catch (...) {}
    }
    if (control) {
        if (backgroundFound) *backgroundFound = true;
        // A clip on the backdrop element is multiplied by the backdrop's own
        // thickness RenderTransform, so its island edges drift on a taller bar.
        // The surrounding container paints the same backdrop without that
        // scale; clip there when it is a real ancestor of the content.
        try {
            if (auto parent = Media::VisualTreeHelper::GetParent(control)) {
                if (auto element = parent.try_as<FrameworkElement>(); element && element != root) return element;
            }
        } catch (...) {}
        return control;
    }
    return root;
}
struct Source : winrt::implements<Source, winrt::Windows::Graphics::IGeometrySource2D, Interop> {
    struct Rounded { D2D1_RECT_F rect; float radiusX{}, radiusY{}; };
    std::array<Rounded, maxIslands> rectangles{};
    unsigned count{};
    ComPtr<ID2D1Factory> factory;
    Source(const Rounded* bounds, unsigned size) : count(size) {
        winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, factory.GetAddressOf()));
        for (unsigned i = 0; i < count; ++i) rectangles[i] = bounds[i];
    }
    HRESULT create(ID2D1Factory* target, ID2D1Geometry** result) noexcept {
        if (!target || !result) return E_POINTER;
        *result = nullptr;
        std::array<ComPtr<ID2D1RoundedRectangleGeometry>, maxIslands> owned;
        std::array<ID2D1Geometry*, maxIslands> raw{};
        for (unsigned i = 0; i < count; ++i) {
            const D2D1_ROUNDED_RECT shape{rectangles[i].rect, rectangles[i].radiusX, rectangles[i].radiusY};
            HRESULT hr = target->CreateRoundedRectangleGeometry(shape, &owned[i]);
            if (FAILED(hr)) return hr;
            raw[i] = owned[i].Get();
        }
        ComPtr<ID2D1GeometryGroup> group;
        HRESULT hr = target->CreateGeometryGroup(D2D1_FILL_MODE_WINDING, raw.data(), count, &group);
        if (FAILED(hr)) return hr;
        *result = group.Detach();
        return S_OK;
    }
    HRESULT __stdcall GetGeometry(ID2D1Geometry** result) noexcept final { return create(factory.Get(), result); }
    HRESULT __stdcall TryGetGeometryUsingFactory(ID2D1Factory* target, ID2D1Geometry** result) noexcept final { return create(target, result); }
};
// A scaled backdrop (taller/thinner taskbar) scales its own composition clip:
// the clip lives in the element's local space, so an island edge expressed in
// window pixels would drift once RenderTransform shrinks or grows the backdrop.
// Fold each disjoint scale factor into the geometry so the visible island lands
// exactly on the native mask.
inline void collectScale(const winrt::Windows::UI::Xaml::Media::Transform& transform, double& sx, double& sy) {
    using namespace winrt::Windows::UI::Xaml;
    if (!transform) return;
    try {
        if (auto scale = transform.try_as<Media::ScaleTransform>()) {
            sx *= scale.ScaleX(); sy *= scale.ScaleY(); return;
        }
        if (auto composite = transform.try_as<Media::CompositeTransform>()) {
            sx *= composite.ScaleX(); sy *= composite.ScaleY(); return;
        }
        if (auto group = transform.try_as<Media::TransformGroup>()) {
            for (const auto& child : group.Children()) collectScale(child, sx, sy);
        }
    } catch (...) {}
}
class Session {
    winrt::Windows::UI::Composition::Visual visual_{nullptr};
    winrt::Windows::UI::Xaml::UIElement target_{nullptr};
    winrt::Windows::UI::Xaml::UIElement root_{nullptr};
    winrt::Windows::UI::Composition::CompositionClip original_{nullptr};
    winrt::Windows::UI::Composition::CompositionBorderMode border_{};
    bool smoothApplied_ = false;
public:
    struct Snapshot {
        winrt::Windows::UI::Composition::Visual visual{nullptr};
        winrt::Windows::UI::Composition::CompositionClip clip{nullptr};
        winrt::Windows::UI::Composition::CompositionClip original{nullptr};
        winrt::Windows::UI::Composition::CompositionBorderMode border{};
        winrt::Windows::UI::Composition::CompositionBorderMode originalBorder{};
        bool bound=false;
    };
    bool bind(const winrt::Windows::UI::Xaml::UIElement& root) noexcept {
        if(visual_)return true;
        try {
            if(!root || !root.XamlRoot())return false;
            bool background=false;
            const auto target=preferredVisualRoot(root,&background);
            visual_=winrt::Windows::UI::Xaml::Hosting::ElementCompositionPreview::GetElementVisual(target);
            original_=visual_.Clip();border_=visual_.BorderMode();
            target_=target;root_=root;
            context_menu::discovery::probe(background?"smooth: bind background":"smooth: bind root");
            return true;
        }catch(...){reset();return false;}
    }
    Snapshot snapshot() const { return visual_?Snapshot{visual_,visual_.Clip(),original_,visual_.BorderMode(),border_,true}:Snapshot{}; }
    bool everApplied() const noexcept { return smoothApplied_; }
    bool restore(const Snapshot& value) noexcept {
        try {
            if(!value.bound){reset();return true;}
            visual_=value.visual;original_=value.original;border_=value.originalBorder;
            if(!visual_)return false;
            visual_.Clip(value.clip);visual_.BorderMode(value.border);return true;
        }catch(...){return false;}
    }
    ~Session() { reset(); }
    Session() = default;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    void reset() noexcept {
        if (visual_) {
            try { visual_.Clip(original_); visual_.BorderMode(border_); } catch (...) {}
        }
        visual_ = nullptr; original_ = nullptr; target_ = nullptr; root_ = nullptr;
        smoothApplied_ = false;
    }
    bool apply(HWND hwnd, const RECT* rectangles, unsigned count, float radius,
               const winrt::Windows::UI::Xaml::FrameworkElement& known = nullptr) noexcept {
        if (!count || count > maxIslands) return false;
        wchar_t name[64]{};
        if (GetClassNameW(hwnd, name, 64) && !wcscmp(name, L"Nashella.Taskbar.ModuleFixture.1")) return true;
        try {
            if (!visual_) {
                auto frame = known;
                if (!frame || !frame.XamlRoot()) frame = context_menu::taskbarElement(hwnd);
                if (!frame || !frame.XamlRoot()) {
                    char line[96]{};
                    std::snprintf(line, sizeof(line), "smooth: no root hwnd=%p", static_cast<void*>(hwnd));
                    context_menu::discovery::probe(line);
                    return false;
                }
                if(!bind(frame.XamlRoot().Content())){
                    char line[96]{};
                    std::snprintf(line, sizeof(line), "smooth: bind failed hwnd=%p", static_cast<void*>(hwnd));
                    context_menu::discovery::probe(line);
                    return false;
                }
                char line[96]{};
                std::snprintf(line, sizeof(line), "smooth: bound hwnd=%p", static_cast<void*>(hwnd));
                context_menu::discovery::probe(line);
            }
            const float dpi = static_cast<float>(GetDpiForWindow(hwnd));
            if (dpi <= 0) return false;
            // Composition clips are expressed in the visual's local space. The
            // backdrop may carry our thickness RenderTransform (a scale about
            // its center), so map every island rectangle from window pixels into
            // that local space; otherwise the anti-aliased cut drifts away from
            // the native mask on a taller or thinner bar.
            double sx = 1, sy = 1;
            try {
                if (target_) {
                    collectScale(target_.RenderTransform(), sx, sy);
                    if (!(sx > 0 && sy > 0 && std::isfinite(sx) && std::isfinite(sy))) { sx = sy = 1; }
                }
            } catch (...) {}
            winrt::Windows::UI::Xaml::Media::GeneralTransform toLocal{nullptr};
            try {
                if (const auto element = target_.try_as<winrt::Windows::UI::Xaml::FrameworkElement>(); element && root_)
                    toLocal = element.TransformToVisual(root_).Inverse();
            } catch (...) {}
            std::array<Source::Rounded, maxIslands> shapes{};
            const double unit = 96.0 / dpi;
            for (unsigned i = 0; i < count; ++i) {
                double left = rectangles[i].left * unit, top = rectangles[i].top * unit;
                double right = rectangles[i].right * unit, bottom = rectangles[i].bottom * unit;
                if (toLocal) {
                    try {
                        const auto local = toLocal.TransformBounds({static_cast<float>(left),
                            static_cast<float>(top), static_cast<float>(right - left),
                            static_cast<float>(bottom - top)});
                        left = local.X; top = local.Y; right = local.X + local.Width; bottom = local.Y + local.Height;
                    } catch (...) {}
                }
                shapes[i] = {{static_cast<float>(left), static_cast<float>(top),
                    static_cast<float>(right), static_cast<float>(bottom)},
                    static_cast<float>(radius / sx), static_cast<float>(radius / sy)};
            }
            auto source = winrt::make<Source>(shapes.data(), count);
            const auto compositor = visual_.Compositor();
            const auto geometry = compositor.CreatePathGeometry(winrt::Windows::UI::Composition::CompositionPath(source));
            visual_.BorderMode(winrt::Windows::UI::Composition::CompositionBorderMode::Soft);
            visual_.Clip(compositor.CreateGeometricClip(geometry));
            {
                char line[96]{};
                std::snprintf(line, sizeof(line), "smooth: applied hwnd=%p", static_cast<void*>(hwnd));
                context_menu::discovery::probe(line);
            }
            smoothApplied_ = true;
            return true;
        } catch (...) { context_menu::discovery::probe("smooth: exception"); reset(); return false; }
    }
};
}

