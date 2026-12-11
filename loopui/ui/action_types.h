#pragma once
#include "loopui/core/types/basictypes.h"

namespace UI::Input
{
    struct ActionHandle
    {
        u32 Value = 0;

        constexpr bool IsValid() const { return Value != 0; }
        constexpr explicit operator bool() const { return IsValid(); }
        constexpr bool operator==(const ActionHandle& other) const { return Value == other.Value; }
        constexpr bool operator!=(const ActionHandle& other) const { return Value != other.Value; }
    };
    static_assert(sizeof(ActionHandle) == 4);

    enum class ActionScope : u8 { ActiveElement, NavRoot, Global };
    enum class Semantic : u8 { None, Navigate, Edit, Accept, Cancel };
    enum class Unit : u8 { Char, Word, Line, Page, Document };
    enum class EditOp : u8 { None, Delete, Copy, Cut, Paste, SelectAll, Undo, Redo };

    struct ActionSemantics
    {
        Semantic Kind = Semantic::None;
        EditOp Op = EditOp::None;
        Unit DeltaUnit = Unit::Char;
        i8 DeltaX = 0;
        i8 DeltaY = 0;
    };

    struct NavigateInfo
    {
        bool Valid = false;
        Unit DeltaUnit = Unit::Char;
        i8 DeltaX = 0;
        i8 DeltaY = 0;
        bool KeepMark = false;
    };

    struct EditInfo
    {
        bool Valid = false;
        EditOp Op = EditOp::None;
        Unit DeltaUnit = Unit::Char;
        i8 DeltaX = 0;
    };
}
