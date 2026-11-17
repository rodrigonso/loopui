#pragma once
#include "loopui/core/types/basictypes.h"

// Borrowed models use unique nonzero keys and untransformed layout coordinates.
namespace UI::ReorderCore
{
    struct Item
    {
        u64 Key = 0;
        f32 Start = 0;
        f32 Extent = 0;
        u8 Reorderable : 1 = true;
        u8 DropTarget : 1 = true;
    };

    struct Model
    {
        const Item* Items = nullptr;
        i64 Count = 0;
    };

    struct Destination
    {
        u64 AnchorKey = 0;
        u8 After : 1 = false;
        u8 AllowUnchangedOrder : 1 = false; // Reparenting can preserve flat order.
    };

    // Move the inclusive SourceKey..LastSourceKey span beside an external anchor.
    struct Move
    {
        u64 SourceKey = 0;
        u64 LastSourceKey = 0;
        u64 AnchorKey = 0;
        u8 After : 1 = false;
        u8 Valid : 1 = false;
    };

    enum class Phase : u8 { Idle, Pressed, Dragging, Settling };

    struct State
    {
        Phase Phase = Phase::Idle;
        u64 SourceKey = 0;
        u64 LastSourceKey = 0;
        i64 SourceCount = 0;
        u64 SourceFingerprint = 0;
        f32 Origin = 0;
        f32 Offset = 0;
        Destination Drop = {};
        // Where SourceKey and Drop.AnchorKey were last found; checked before searching the model.
        i64 SourceIndex = -1;
        i64 DropIndex = -1;

        bool Active() const { return Phase == Phase::Pressed || Phase == Phase::Dragging; }
        bool Arranged() const { return Phase != Phase::Idle; }
    };

    struct Input
    {
        f32 Pointer = 0;
        f32 Threshold = 4;
        f32 Hysteresis = 4;
        f32 MinOffset = -3.402823466e+38F;
        f32 MaxOffset = 3.402823466e+38F;
        u8 Enabled : 1 = true;
        u8 AllowDrop : 1 = true;
        u8 Released : 1 = false;
        u8 Cancel : 1 = false;
        u8 ForceDrag : 1 = false;
        u8 OverrideDestination : 1 = false;
        Destination Drop = {};
    };

    struct Result
    {
        Move Reorder = {};
        u8 Active : 1 = false; // Includes release/cancellation.
        u8 Dragging : 1 = false; // Latched even on an invalid release.
        u8 Released : 1 = false;
        u8 Cancelled : 1 = false;
    };

    // How a drag displaces the model: the source span follows the pointer by Offset, and the items
    // between it and the insertion point, [ShiftFirst, ShiftLast), move by Shift to make room.
    struct Arrangement
    {
        i64 First = -1;
        i64 Last = -1;
        i64 ShiftFirst = 0;
        i64 ShiftLast = 0;
        f32 Offset = 0;
        f32 Shift = 0;
    };

    i64 Find(const Model& model, u64 key);
    Move Normalize(const Model& model, u64 sourceKey, u64 lastSourceKey, Destination destination);
    void Cancel(State* state);
    bool Sync(State* state, const Model& model, bool enabled = true);
    bool Begin(State* state, const Model& model, u64 sourceKey, f32 pointer, u64 lastSourceKey = 0);
    Result Update(State* state, const Model& model, const Input& input);
    Arrangement Arrange(const State& state, const Model& model);
    f32 DisplacementAt(const Arrangement& arrangement, i64 index);
    void Displacements(const State& state, const Model& model, f32* offsets);
}
