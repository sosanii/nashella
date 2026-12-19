#pragma once
#include <Windows.h>
#include <cstdint>

namespace Nashella::explorer {
inline constexpr wchar_t attachMessage[] = L"Nashella.Taskbar.Attach.3";
inline constexpr wchar_t restoreMessage[] = L"Nashella.Taskbar.Restore.3";
inline constexpr wchar_t componentObserveMessage[] = L"Nashella.Taskbar.ObserveComponents.1";
inline constexpr wchar_t suspendVisualsMessage[] = L"Nashella.Taskbar.SuspendVisuals.1";
inline constexpr wchar_t ownerClass[] = L"Nashella.Taskbar.ModuleHost.3";
inline constexpr ULONG_PTR protocol = 0x554d4203;
struct Configuration {
    std::uint32_t size = sizeof(Configuration);
    std::uint32_t version = 3;
    std::uint32_t widthPercent = 100;
    std::uint32_t enabled = 0;
    std::uint32_t edge = 3;
    std::uint32_t thickness = 48;
    std::uint32_t islands = 0;
    std::uint32_t detached = 0;
};
inline constexpr ULONG_PTR islandsProtocol = protocol + 1;
inline constexpr unsigned maxIslands = 128;
struct IslandMask {
    RECT bounds{}; // Screen coordinates from the same UI Automation snapshot.
    std::uint32_t count{};
    RECT rectangles[maxIslands]{}; // Window-relative physical pixels.
};
static_assert(sizeof(Configuration) == 32);

// Opt-in developer experiment; never included in the persistent configuration.
inline constexpr ULONG_PTR editProtocol = protocol + 2;
inline constexpr ULONG_PTR editReportProtocol = protocol + 3;
enum class EditAction : std::uint32_t { Inspect, Begin, Preview, Reset, Status, Place, AfterWidgets, TrayClockFirst, ResetTaskView, TrayOrder };
struct EditRequest {
    std::uint32_t size = sizeof(EditRequest);
    std::uint32_t version = 1;
    EditAction action = EditAction::Inspect;
    double position = 0; // Absolute X within the existing parent, DIP; Place only.
};
struct EditAncestor {
    wchar_t type[128]{};
    wchar_t name[80]{};
    double width{}, height{};
};
struct EditReport {
    std::uint32_t size = sizeof(EditReport);
    std::uint32_t version = 1;
    HRESULT status = E_FAIL;
    std::uint32_t editing{}, dragging{}, moves{}, clicks{}, focusEvents{};
    std::uint32_t hitTestVisible{}, rootBackground{};
    double offset{}, buttonX{}, buttonY{}, buttonWidth{}, parentWidth{};
    wchar_t blockerType[128]{};
    double blockerX{}, blockerWidth{};
    std::uint32_t ancestors{};
    EditAncestor chain[8]{}; // Interactive button first, then immediate visual parents.
};
// Separate, versioned read-only diagnostic protocol; legacy edit ABI is intact.
inline constexpr ULONG_PTR componentInspectProtocol = protocol + 4;
inline constexpr ULONG_PTR componentSnapshotProtocol = protocol + 5;
inline constexpr unsigned maxComponentSnapshot = 48;
// Interface discovery is read-only; none of these flags grants model mutation.
enum SourceContract : std::uint32_t {
    SourceVector=1,SourceVectorView=2,SourceBindableVector=4,
    SourceNotifyCollection=8,SourceObservableVector=16,SourceBindableObservable=32
};
inline constexpr std::uint32_t knownSourceContracts=63;
struct ComponentSnapshotEntry {
    wchar_t id[24]{}, type[96]{}, parentType[96]{}, parentName[80]{};
    wchar_t name[64]{}, sourceType[64]{};
    wchar_t layoutType[96]{};
    HRESULT layoutStatus = E_NOINTERFACE;
    HRESULT sourceStatus = E_NOINTERFACE;
    std::uint32_t sourceContracts{};
    std::int32_t modelIndex = -1;
    wchar_t ownerType[96]{};
    HRESULT ownerStatus = E_NOINTERFACE;
    std::uint32_t ownerDepth{}, containerId{}, ownerId{}; // Snapshot-local, never pointers or persisted IDs.
    double x{}, y{}, width{}, height{};
    std::uint32_t visible{}, hitTestVisible{};
};
struct ComponentSnapshot {
    std::uint32_t size = sizeof(ComponentSnapshot), version = 5;
    HRESULT status = E_FAIL;
    std::uint32_t count{}, visited{};
    ComponentSnapshotEntry entries[maxComponentSnapshot]{};
};
static_assert(sizeof(ComponentSnapshot) < 65536);
inline bool validComponentSnapshot(const ComponentSnapshot& snapshot) noexcept {
    if (snapshot.size!=sizeof(ComponentSnapshot) || snapshot.version!=5 ||
        snapshot.count>maxComponentSnapshot || snapshot.visited>512) return false;
    for(unsigned i=0;i<snapshot.count;++i) {
        const auto& entry=snapshot.entries[i];
        if((entry.sourceContracts&~knownSourceContracts) ||
            (FAILED(entry.sourceStatus) && entry.sourceContracts))return false;
        if (SUCCEEDED(entry.ownerStatus)) {
            if (entry.ownerDepth>=8 || entry.modelIndex<0 || !entry.ownerId || !entry.containerId ||
                entry.ownerId>snapshot.count || entry.containerId>snapshot.count) return false;
        } else if (entry.ownerDepth || entry.ownerId || entry.containerId || entry.modelIndex!=-1 ||
            entry.sourceContracts || SUCCEEDED(entry.sourceStatus)) return false;
    }
    return true;
}
}

