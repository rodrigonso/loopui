#pragma once

#include "loopui/platform/renderer/types.h"
#include "loopui/platform/windowing/windowing.h"
#include "loopui/core/types/schar.h"
#include "loopui/ui/action_types.h"
#include "loopui/ui/frame.h"
#include "loopui/ui/layout.h"
#include "loopui/ui/theme.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/input/drop.h"
#include "loopui/platform/input/input.h"
#include "loopui/core/json.h"

struct SArena;
namespace Icons
{
    struct Icon;
}

namespace UI
{
    struct Element;

    struct ElementType
    {
        const SChar* Name;
        size_t DataSize;
        size_t DataAlignment;
        void (*Initialize)(void*);
        Json::Value (*Capture)(const void*, SArena*);
    };

    template <typename TResult>
    inline const ElementType ElementTypeOf = { TResult::TypeName,
        __is_empty(typename TResult::Data) ? 0 : sizeof(typename TResult::Data),
        __is_empty(typename TResult::Data) ? 1 : alignof(typename TResult::Data),
        [](void* data)
        {
            using Data = typename TResult::Data;
            static_assert(__is_trivially_copyable(Data), "Element data must be trivially copyable");
            if constexpr (!__is_empty(Data))
            {
                const Data initial = {};
                memcpy(data, &initial, sizeof(Data));
            }
        },
        [](const void* data, SArena* arena)
        {
            if constexpr (__is_empty(typename TResult::Data))
            {
                const typename TResult::Data empty = {};
                return TResult::CaptureData(empty, arena);
            }
            else
            {
                return TResult::CaptureData(*static_cast<const typename TResult::Data*>(data), arena);
            }
        },
    };

    namespace Internal
    {
        void ValidateElementData(const Element& element, const ElementType& type);
        void RequestStateAnimation();
    }

    enum class KeyboardFocusState : u8
    {
        None = 0,
        Hot,
        Active
    };

    using BorderRadius = Corners;
    using Cursor = Windowing::Cursor;

    enum class Material : u8
    {
        Solid = 0,
        Frost
    };

    enum class Layer : u8
    {
        Normal = 0,
        Raised,
        Overlay,
        Drag,
        Chrome,
        Popup,
        Modal,
        Debug,
        Count
    };

    enum class TextWrap : u8
    {
        NoWrap = 0,
        Wrap
    };

    using ElementRenderFn = void (*)(Element* element);
    using ElementMeasureFn = LayoutMeasureFn;

    enum class TouchAction : u8
    {
        Auto = 0,
        None,
    };

    enum class ArrowNav : u8
    {
        None = 0,
        Horizontal = (1 << 0),
        Vertical = (1 << 1),
        Both = Horizontal | Vertical,
    };

    constexpr ArrowNav operator|(ArrowNav a, ArrowNav b) { return (ArrowNav)((u8)a | (u8)b); }
    constexpr ArrowNav operator&(ArrowNav a, ArrowNav b) { return (ArrowNav)((u8)a & (u8)b); }

    struct ElementBehavior
    {
        u32 Hoverable : 1 = false;
        u32 Draggable : 1 = false;
        u32 HideScrollbar : 1 = false;
        u32 MouseClickable : 1 = false;
        u32 Droppable : 1 = false;
        u32 DropKinds : 6 = 0;
        u32 KeyboardFocusable : 1 = false;
        u32 KeyboardActivatable : 1 = false;
        u32 ArrowNav : 2 = 0;
        u32 FocusScope : 1 = false;
        u32 Disabled : 1 = false;
        u32 Selected : 1 = false;
        u32 SuppressHoverOverlay : 1 = false;
        u32 SuppressPressedOverlay : 1 = false;
        u32 SuppressKeyboardFocusRing : 1 = false;
        u32 SkipTabOrder : 1 = false;
        u32 CaptureTab : 1 = false;
        u32 TouchActionNone : 1 = false;

        inline bool HasArrowNav(UI::ArrowNav axis) const { return (ArrowNav & (u32)axis) != 0; }
    };

    struct ElementStyle
    {
        ElementRenderFn RenderBackground = nullptr;
        ElementRenderFn RenderForeground = nullptr;
        const Theme::ElevationShadow* Shadow = nullptr;
        UI::Cursor Cursor = UI::Cursor::Arrow;
        UI::Layer Layer = UI::Layer::Normal;
        UI::Material Material = UI::Material::Solid;
        UI::Material SurfaceMaterial = UI::Material::Solid;
        Color BackgroundColor = {};
        Color BorderColor = {};
        UI::BorderRadius BorderRadius = {};
        f32 Opacity = 1.0f;

        u8 HasShadow : 1 = false;
        u8 PixelSnapping : 2 = 0;
    };

    struct ElementState
    {
        ElementID FloatingRootID = {};

        u32 LastFrameUsed = 0;
        f32 HotT = 0.0f;
        f32 ActiveT = 0.0f;
        f32 FocusT = 0.0f;

        KeyboardFocusState KeyboardFocus = KeyboardFocusState::None;
        u8 IsHot : 1 = false;
        u8 IsActive : 1 = false;
        u8 IsDropTarget : 1 = false;
        u8 HotSettling : 1 = false;
        u8 ActiveSettling : 1 = false;
        u8 FocusSettling : 1 = false;

        inline bool IsKeyboardHot() const { return KeyboardFocus == KeyboardFocusState::Hot; }
        inline bool IsKeyboardActive() const { return KeyboardFocus == KeyboardFocusState::Active; }

        inline f32 SampleHotT() const
        {
            if (HotSettling) Internal::RequestStateAnimation();
            return HotT;
        }

        inline f32 SampleActiveT() const
        {
            if (ActiveSettling) Internal::RequestStateAnimation();
            return ActiveT;
        }

        inline f32 SampleFocusT() const
        {
            if (FocusSettling) Internal::RequestStateAnimation();
            return FocusT;
        }

        inline f32 EngagedT() const
        {
            const f32 t = SampleHotT() + SampleActiveT();
            return t < 1.0f ? t : 1.0f;
        }
    };
    static_assert(__is_trivially_copyable(ElementState));
    static_assert(sizeof(ElementState) == 32, "ElementState layout changed; audit hot-state padding");

    struct Element : LayoutNode
    {
        ElementID ID = {};
        const SChar* IDText = nullptr;
        const ElementType* Type = nullptr;
        void* Data = nullptr;
        Element* LogicalParent = nullptr;
        ElementStyle Style = {};
        ElementState State = {};
        ElementBehavior Behavior = {};

        u8 PushedInheritedStyle : 1 = false;
        u8 HasScrollExemptChild : 1 = false;
        u8 OwnsScroll : 1 = false;
        u8 ScrollEnds : 4 = 0;
        u8 ChildLayerMask = 0;
        u32 PerfPlace = 0;

        template <typename TResult> bool Is() const { return Type == &ElementTypeOf<TResult>; }

        template <typename TResult> const typename TResult::Data& DataAs() const
        {
            Internal::ValidateElementData(*this, ElementTypeOf<TResult>);
            return *static_cast<const typename TResult::Data*>(Data);
        }

        template <typename TResult> typename TResult::Data& DataAs()
        {
            Internal::ValidateElementData(*this, ElementTypeOf<TResult>);
            return *static_cast<typename TResult::Data*>(Data);
        }
    };
    static_assert(__is_trivially_copyable(Element));
    static_assert(sizeof(Element) <= 488, "Element layout grew; audit hot-element padding");

    inline Element* AsElement(LayoutNode* node) { return static_cast<Element*>(node); }
    inline Element* FirstChildOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.First) : nullptr; }
    inline Element* LastChildOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.Last) : nullptr; }
    inline Element* NextSiblingOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.Next) : nullptr; }
    inline Element* PrevSiblingOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.Prev) : nullptr; }
    inline Element* VisualParentOf(const LayoutNode* element) { return element ? AsElement(element->Hierarchy.Parent) : nullptr; }
    inline Element* LogicalParentOf(const Element* element) { return element ? element->LogicalParent : nullptr; }

    enum class FieldStyle : u8
    {
        Outlined = 0,
        Bare,
    };

    using EventKind = ::Input::EventKind;

    struct Event : ::Input::Event
    {
        Input::ActionHandle Action = {};
        Input::ActionScope ActionScope = Input::ActionScope::Global;
        Input::ActionSemantics Semantics = {};
        ElementID TargetID = {};

        Event* Next = nullptr;
        Event* Prev = nullptr;
    };

    enum ElementResultFlag : u32
    {
        LeftPressed = (1 << 0),
        MiddlePressed = (1 << 1),
        RightPressed = (1 << 2),

        LeftDragging = (1 << 3),
        MiddleDragging = (1 << 4),
        RightDragging = (1 << 5),

        LeftDoubleDragging = (1 << 6),
        MiddleDoubleDragging = (1 << 7),
        RightDoubleDragging = (1 << 8),

        LeftTripleDragging = (1 << 9),
        MiddleTripleDragging = (1 << 10),
        RightTripleDragging = (1 << 11),

        LeftReleased = (1 << 12),
        MiddleReleased = (1 << 13),
        RightReleased = (1 << 14),

        LeftClicked = (1 << 15),
        MiddleClicked = (1 << 16),
        RightClicked = (1 << 17),

        LeftDoubleClicked = (1 << 18),
        MiddleDoubleClicked = (1 << 19),
        RightDoubleClicked = (1 << 20),

        LeftTripleClicked = (1 << 21),
        MiddleTripleClicked = (1 << 22),
        RightTripleClicked = (1 << 23),

        KeyboardPressed = (1 << 24),

        Hovering = (1 << 25),
        MouseOver = (1 << 26),

        DragStarted = (1 << 27),
        DragEnded = (1 << 28),

        DropHovering = (1 << 29),
        Dropped = (1 << 30),

        Activating = LeftPressed | KeyboardPressed,
        Activated = LeftClicked | KeyboardPressed,
    };

    struct KeyboardInput
    {
        Input::NavigateInfo Navigate = {};
        Input::EditInfo Edit = {};
        SString Text = {};
        u16 Modifiers = 0;
        i8 TabDirection = 0;
        u8 Submitted : 1 = false;
        u8 SpacePressed : 1 = false;
        u8 Cancelled : 1 = false;

        bool DeletePressed() const { return Edit.Valid && Edit.Op == Input::EditOp::Delete; }
    };

    struct ElementResult
    {
        struct Data {};
        static constexpr const SChar* TypeName = LOOPUI_S("element");
        static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
        Element* Box = nullptr;
        u32 Flags = 0;
        u16 Modifiers = 0;
        // The modifiers held on the key that set Submitted: physical, so test Ctrl/Cmd with Input::HasPrimaryModifier.
        u16 SubmitModifiers = 0;
        Point32 PressPosition = {};
        f32 ScrollX = 0;
        f32 ScrollY = 0;
        KeyboardFocusState KeyboardFocus = KeyboardFocusState::None;

        Input::NavigateInfo Navigate = {};
        Input::EditInfo Edit = {};
        SString Text = {};
        i8 TabDirection = 0;
        u8 Submitted : 1 = false;
        u8 SpacePressed : 1 = false;
        u8 Cancelled : 1 = false;

        bool DeletePressed() const { return Edit.Valid && Edit.Op == Input::EditOp::Delete; }

        inline bool Activated() const { return !!(Flags & ElementResultFlag::Activated); }
        inline bool Activating() const { return !!(Flags & ElementResultFlag::Activating); }

        inline bool _MouseFlag(ElementResultFlag leftOfFamily, ::Input::PointerButton button) const
        {
            return button >= ::Input::PointerButton::Left && button <= ::Input::PointerButton::Right
                && !!(Flags & ((u32)leftOfFamily << ((u8)button - (u8)::Input::PointerButton::Left)));
        }

        inline bool MousePressed(::Input::PointerButton b) const { return _MouseFlag(ElementResultFlag::LeftPressed, b); }
        inline bool MouseReleased(::Input::PointerButton b) const { return _MouseFlag(ElementResultFlag::LeftReleased, b); }
        inline bool MouseClicked(::Input::PointerButton b) const { return _MouseFlag(ElementResultFlag::LeftClicked, b); }
        inline bool MouseDoubleClicked(::Input::PointerButton b) const { return _MouseFlag(ElementResultFlag::LeftDoubleClicked, b); }
        inline bool MouseTripleClicked(::Input::PointerButton b) const { return _MouseFlag(ElementResultFlag::LeftTripleClicked, b); }
        inline bool MouseDragging(::Input::PointerButton b) const { return _MouseFlag(ElementResultFlag::LeftDragging, b); }

        inline bool Hovering() const { return !!(Flags & ElementResultFlag::Hovering); }
        inline bool MouseOver() const { return !!(Flags & ElementResultFlag::MouseOver); }
        inline bool IsKeyboardHot() const { return KeyboardFocus == KeyboardFocusState::Hot; }
        inline bool IsKeyboardActive() const { return KeyboardFocus == KeyboardFocusState::Active; }
        inline bool DragStarted() const { return !!(Flags & ElementResultFlag::DragStarted); }
        inline bool DragEnded() const { return !!(Flags & ElementResultFlag::DragEnded); }
        inline bool DropHovering() const { return !!(Flags & ElementResultFlag::DropHovering); }
        inline bool Dropped() const { return !!(Flags & ElementResultFlag::Dropped); }
    };

    struct KeyboardFocusInfo
    {
        ElementID TargetID = {};
        KeyboardFocusState State = KeyboardFocusState::None;
    };

    struct ElementBehaviorOptions
    {
        Opt<bool> Hoverable = {};
        Opt<bool> Draggable = {};
        Opt<bool> HideScrollbar = {};
        Opt<bool> MouseClickable = {};
        Opt<u32> DropKinds = {};
        Opt<bool> KeyboardFocusable = {};
        Opt<bool> KeyboardActivatable = {};
        Opt<UI::ArrowNav> ArrowNav = {};
        Opt<bool> FocusScope = {};
        Opt<bool> Disabled = {};
        Opt<bool> Selected = {};
        Opt<bool> SuppressHoverOverlay = {};
        Opt<bool> SuppressPressedOverlay = {};
        Opt<bool> SuppressKeyboardFocusRing = {};
        Opt<bool> SkipTabOrder = {};
        Opt<bool> CaptureTab = {};
        Opt<UI::TouchAction> TouchAction = {};
    };

    struct ElementLayout
    {
        Opt<Margin> Margin = {};
        Opt<Padding> Padding = {};
        Opt<Border> Border = {};
        Opt<Size> Width = {};
        Opt<Size> Height = {};
        Opt<Size> MaxWidth = {};
        Opt<Size> MaxHeight = {};
        Opt<Size> MinWidth = {};
        Opt<Size> MinHeight = {};
        Opt<u16> RowGap = {};
        Opt<u16> ColumnGap = {};
        Opt<UI::Inset> Inset = {};
        Opt<u16> FlexGrow = {};
        Opt<u8> FlexShrink = {};
        Opt<FlexDirection> Direction = {};
        Opt<JustifyContent> JustifyContent = {};
        Opt<AlignItems> AlignItems = {};
        Opt<AlignSelf> AlignSelf = {};
        Opt<AlignContent> AlignContent = {};
        Opt<Overflow> Overflow = {};
        Opt<Position> Position = {};
        Opt<u8> Wrap = {};
        Opt<u8> Reverse = {};
    };

    struct ElementText
    {
        Opt<Color> FontColor = {};
        const SChar* FontFamily = nullptr;
        Opt<u16> FontSize = {};
        Opt<Renderer::TextAlign> Alignment = {};
        Opt<Renderer::TextOverflow> Overflow = {};
        Opt<TextWrap> Wrapping = {};
        Opt<u16> StyleFlags = {};
    };

    struct ElementStyleOptions
    {
        ElementRenderFn RenderBackground = nullptr;
        ElementRenderFn RenderForeground = nullptr;
        Opt<UI::Cursor> Cursor = {};
        Opt<UI::Layer> Layer = {};
        ElementMeasureFn MeasureContent = nullptr;
        Opt<Color> BackgroundColor = {};
        Opt<Color> BorderColor = {};
        Opt<BorderRadius> BorderRadius = {};
        Opt<f32> Opacity = {};
        Opt<bool> PixelSnapping = {};
        Opt<Material> Material = {};
        Opt<Theme::ElevationShadow> Shadow = {};
    };

    struct ElementOptions;

    struct ElementOptionsData
    {
        ElementLayout Layout = {};
        ElementText Text = {};
        ElementStyleOptions Style = {};
        ElementBehaviorOptions Behavior = {};
        Opt<ComponentSize> _Size = {};

        ElementOptions WithDefaults(const ElementOptionsData& defaults) const;
    };

    namespace OptionCap
    {
        enum : u32
        {
            None          = 0,
            Box           = 1u << 0,
            Place         = 1u << 1,
            Surface       = 1u << 2,
            Direction     = 1u << 3,
            Arrange       = 1u << 4,
            Flow          = Direction | Arrange,
            Glyph         = 1u << 5,
            Face          = 1u << 6,
            Paragraph     = 1u << 7,
            Text          = Glyph | Face | Paragraph,
            InheritedText = 1u << 8,
            Interaction   = 1u << 9,
            Size          = 1u << 10,
            Control       = Box | Place | Surface | Interaction | Size,
            TextControl   = Control | Text,
            Element       = Control | Flow | InheritedText,
        };
    }

    template <typename Derived, u32 Caps, typename Data = ElementOptionsData>
    struct OptionsBase : Data
    {
        static_assert(((Caps & OptionCap::InheritedText) == 0) || ((Caps & OptionCap::Text) == 0),
            "Use either OptionCap::Text (Glyph/Face/Paragraph) or OptionCap::InheritedText, not both");

        OptionsBase() = default;
        explicit OptionsBase(const ElementOptionsData& data) { static_cast<ElementOptionsData&>(*this) = data; }

        // Box
        Derived& Width(UI::Size w) requires ((Caps & OptionCap::Box) != 0) { this->Layout.Width = w; return static_cast<Derived&>(*this); }
        Derived& Height(UI::Size h) requires ((Caps & OptionCap::Box) != 0) { this->Layout.Height = h; return static_cast<Derived&>(*this); }
        Derived& MinWidth(UI::Size w) requires ((Caps & OptionCap::Box) != 0) { this->Layout.MinWidth = w; return static_cast<Derived&>(*this); }
        Derived& MinHeight(UI::Size h) requires ((Caps & OptionCap::Box) != 0) { this->Layout.MinHeight = h; return static_cast<Derived&>(*this); }
        Derived& MaxWidth(UI::Size w) requires ((Caps & OptionCap::Box) != 0) { this->Layout.MaxWidth = w; return static_cast<Derived&>(*this); }
        Derived& MaxHeight(UI::Size h) requires ((Caps & OptionCap::Box) != 0) { this->Layout.MaxHeight = h; return static_cast<Derived&>(*this); }
        Derived& Opacity(f32 o) requires ((Caps & OptionCap::Box) != 0) { this->Style.Opacity = o; return static_cast<Derived&>(*this); }
        Derived& PixelSnapping(bool v) requires ((Caps & OptionCap::Box) != 0) { this->Style.PixelSnapping = v; return static_cast<Derived&>(*this); }
        Derived& Disabled(bool v = true) requires ((Caps & OptionCap::Box) != 0) { this->Behavior.Disabled = v; return static_cast<Derived&>(*this); }

        // Place
        Derived& Margin(UI::Margin m) requires ((Caps & OptionCap::Place) != 0) { this->Layout.Margin = m; return static_cast<Derived&>(*this); }
        Derived& FlexGrow(u16 v) requires ((Caps & OptionCap::Place) != 0) { this->Layout.FlexGrow = v; return static_cast<Derived&>(*this); }
        Derived& FlexShrink(u8 v) requires ((Caps & OptionCap::Place) != 0) { this->Layout.FlexShrink = v; return static_cast<Derived&>(*this); }
        Derived& AlignSelf(UI::AlignSelf a) requires ((Caps & OptionCap::Place) != 0) { this->Layout.AlignSelf = a; return static_cast<Derived&>(*this); }
        Derived& Position(UI::Position p) requires ((Caps & OptionCap::Place) != 0) { this->Layout.Position = p; return static_cast<Derived&>(*this); }
        Derived& Inset(UI::Inset o) requires ((Caps & OptionCap::Place) != 0) { this->Layout.Inset = o; return static_cast<Derived&>(*this); }
        Derived& Layer(UI::Layer layer) requires ((Caps & OptionCap::Place) != 0) { this->Style.Layer = layer; return static_cast<Derived&>(*this); }

        // Surface
        Derived& Padding(UI::Padding p) requires ((Caps & OptionCap::Surface) != 0) { this->Layout.Padding = p; return static_cast<Derived&>(*this); }
        Derived& Border(UI::Border b) requires ((Caps & OptionCap::Surface) != 0) { this->Layout.Border = b; return static_cast<Derived&>(*this); }
        Derived& BackgroundColor(Color c) requires ((Caps & OptionCap::Surface) != 0) { this->Style.BackgroundColor = c; return static_cast<Derived&>(*this); }
        Derived& BorderColor(Color c) requires ((Caps & OptionCap::Surface) != 0) { this->Style.BorderColor = c; return static_cast<Derived&>(*this); }
        Derived& BorderRadius(UI::BorderRadius r) requires ((Caps & OptionCap::Surface) != 0) { this->Style.BorderRadius = r; return static_cast<Derived&>(*this); }
        Derived& BoxShadow(Theme::ElevationShadow s) requires ((Caps & OptionCap::Surface) != 0) { this->Style.Shadow = s; return static_cast<Derived&>(*this); }
        Derived& BoxShadow(Renderer::ShadowStyle s) requires ((Caps & OptionCap::Surface) != 0)
        {
            this->Style.Shadow = Theme::ElevationShadow{ s, { Color(0, 0, 0, 0), 0.0f, 0.0f, 0.0f, 0.0f } };
            return static_cast<Derived&>(*this);
        }
        Derived& BoxShadow() requires ((Caps & OptionCap::Surface) != 0)
        {
            this->Style.Shadow = Theme::ElevationShadow{ Renderer::ShadowStyle{}, { Color(0, 0, 0, 0), 0.0f, 0.0f, 0.0f, 0.0f } };
            return static_cast<Derived&>(*this);
        }
        Derived& Material(UI::Material m) requires ((Caps & OptionCap::Surface) != 0) { this->Style.Material = m; return static_cast<Derived&>(*this); }
        Derived& Frost(bool v = true) requires ((Caps & OptionCap::Surface) != 0) { this->Style.Material = v ? UI::Material::Frost : UI::Material::Solid; return static_cast<Derived&>(*this); }
        Derived& RenderBackground(UI::ElementRenderFn fn) requires ((Caps & OptionCap::Surface) != 0) { this->Style.RenderBackground = fn; return static_cast<Derived&>(*this); }
        Derived& RenderForeground(UI::ElementRenderFn fn) requires ((Caps & OptionCap::Surface) != 0) { this->Style.RenderForeground = fn; return static_cast<Derived&>(*this); }

        // Direction
        Derived& FlexDirection(UI::FlexDirection d) requires ((Caps & OptionCap::Direction) != 0) { this->Layout.Direction = d; return static_cast<Derived&>(*this); }
        Derived& Row() requires ((Caps & OptionCap::Direction) != 0) { this->Layout.Direction = UI::FlexDirection::Row; return static_cast<Derived&>(*this); }
        Derived& Column() requires ((Caps & OptionCap::Direction) != 0) { this->Layout.Direction = UI::FlexDirection::Column; return static_cast<Derived&>(*this); }

        // Arrange
        Derived& Gap(u16 g) requires ((Caps & OptionCap::Arrange) != 0) { this->Layout.RowGap = g; this->Layout.ColumnGap = g; return static_cast<Derived&>(*this); }
        Derived& Gap(u16 row, u16 column) requires ((Caps & OptionCap::Arrange) != 0) { this->Layout.RowGap = row; this->Layout.ColumnGap = column; return static_cast<Derived&>(*this); }
        Derived& RowGap(u16 g) requires ((Caps & OptionCap::Arrange) != 0) { this->Layout.RowGap = g; return static_cast<Derived&>(*this); }
        Derived& ColumnGap(u16 g) requires ((Caps & OptionCap::Arrange) != 0) { this->Layout.ColumnGap = g; return static_cast<Derived&>(*this); }
        Derived& JustifyContent(UI::JustifyContent j) requires ((Caps & OptionCap::Arrange) != 0) { this->Layout.JustifyContent = j; return static_cast<Derived&>(*this); }
        Derived& AlignItems(UI::AlignItems a) requires ((Caps & OptionCap::Arrange) != 0) { this->Layout.AlignItems = a; return static_cast<Derived&>(*this); }
        Derived& AlignContent(UI::AlignContent a) requires ((Caps & OptionCap::Arrange) != 0) { this->Layout.AlignContent = a; return static_cast<Derived&>(*this); }
        Derived& Overflow(UI::Overflow o) requires ((Caps & OptionCap::Arrange) != 0) { this->Layout.Overflow = o; return static_cast<Derived&>(*this); }
        Derived& FlexWrap(bool w = true) requires ((Caps & OptionCap::Arrange) != 0) { this->Layout.Wrap = w; return static_cast<Derived&>(*this); }
        Derived& Reverse(bool r = true) requires ((Caps & OptionCap::Arrange) != 0) { this->Layout.Reverse = r; return static_cast<Derived&>(*this); }
        Derived& HideScrollbar(bool v = true) requires ((Caps & OptionCap::Arrange) != 0) { this->Behavior.HideScrollbar = v; return static_cast<Derived&>(*this); }

        // Text (Glyph / Face / Paragraph / InheritedText)
        Derived& FontColor(Color c) requires ((Caps & (OptionCap::Glyph | OptionCap::InheritedText)) != 0) { this->Text.FontColor = c; return static_cast<Derived&>(*this); }
        Derived& FontSize(u16 s) requires ((Caps & (OptionCap::Glyph | OptionCap::InheritedText)) != 0) { this->Text.FontSize = s; return static_cast<Derived&>(*this); }
        Derived& FontFamily(const SChar* f) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { this->Text.FontFamily = f; return static_cast<Derived&>(*this); }
        Derived& TextStyleFlags(u16 flags) requires ((Caps & OptionCap::Face) != 0) { this->Text.StyleFlags = flags; return static_cast<Derived&>(*this); }
        Derived& Bold(bool v = true) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { const u16 f = this->Text.StyleFlags.Or(Renderer::TextStyle_None); this->Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_Bold) : (u16)(f & (u16)~Renderer::TextStyle_Bold); return static_cast<Derived&>(*this); }
        Derived& Italic(bool v = true) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { const u16 f = this->Text.StyleFlags.Or(Renderer::TextStyle_None); this->Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_Italic) : (u16)(f & (u16)~Renderer::TextStyle_Italic); return static_cast<Derived&>(*this); }
        Derived& Underline(bool v = true) requires ((Caps & OptionCap::Face) != 0) { const u16 f = this->Text.StyleFlags.Or(Renderer::TextStyle_None); this->Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_Underline) : (u16)(f & (u16)~Renderer::TextStyle_Underline); return static_cast<Derived&>(*this); }
        Derived& DoubleUnderline(bool v = true) requires ((Caps & OptionCap::Face) != 0) { const u16 f = this->Text.StyleFlags.Or(Renderer::TextStyle_None); this->Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_DoubleUnderline) : (u16)(f & (u16)~Renderer::TextStyle_DoubleUnderline); return static_cast<Derived&>(*this); }
        Derived& Strikethrough(bool v = true) requires ((Caps & OptionCap::Face) != 0) { const u16 f = this->Text.StyleFlags.Or(Renderer::TextStyle_None); this->Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_Strikethrough) : (u16)(f & (u16)~Renderer::TextStyle_Strikethrough); return static_cast<Derived&>(*this); }
        Derived& TextOverflow(Renderer::TextOverflow o) requires ((Caps & OptionCap::Paragraph) != 0) { this->Text.Overflow = o; return static_cast<Derived&>(*this); }
        Derived& TextAlign(Renderer::TextAlign a) requires ((Caps & (OptionCap::Paragraph | OptionCap::InheritedText)) != 0) { this->Text.Alignment = a; return static_cast<Derived&>(*this); }
        Derived& TextWrap(UI::TextWrap v) requires ((Caps & (OptionCap::Paragraph | OptionCap::InheritedText)) != 0) { this->Text.Wrapping = v; return static_cast<Derived&>(*this); }

        // Interaction
        Derived& Hoverable(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.Hoverable = v; return static_cast<Derived&>(*this); }
        Derived& Clickable(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.MouseClickable = v; return static_cast<Derived&>(*this); }
        Derived& Draggable(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.Draggable = v; return static_cast<Derived&>(*this); }
        Derived& Droppable(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.DropKinds = v ? ::Input::DropKind::All : 0u; return static_cast<Derived&>(*this); }
        Derived& Droppable(u32 kinds) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.DropKinds = kinds & ::Input::DropKind::All; return static_cast<Derived&>(*this); }
        Derived& KeyboardFocusable(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.KeyboardFocusable = v; return static_cast<Derived&>(*this); }
        Derived& KeyboardActivatable(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.KeyboardActivatable = v; if (v) this->Behavior.KeyboardFocusable = true; return static_cast<Derived&>(*this); }
        Derived& ArrowNav(UI::ArrowNav axes) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.ArrowNav = axes; return static_cast<Derived&>(*this); }
        Derived& FocusScope(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.FocusScope = v; return static_cast<Derived&>(*this); }
        Derived& SkipTabOrder(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.SkipTabOrder = v; return static_cast<Derived&>(*this); }
        Derived& CaptureTab(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.CaptureTab = v; return static_cast<Derived&>(*this); }
        Derived& Selected(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.Selected = v; return static_cast<Derived&>(*this); }
        Derived& SuppressHoverOverlay(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.SuppressHoverOverlay = v; return static_cast<Derived&>(*this); }
        Derived& SuppressPressedOverlay(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.SuppressPressedOverlay = v; return static_cast<Derived&>(*this); }
        Derived& SuppressKeyboardFocusRing(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.SuppressKeyboardFocusRing = v; return static_cast<Derived&>(*this); }
        Derived& SuppressInteractionOverlays(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.SuppressHoverOverlay = v; this->Behavior.SuppressPressedOverlay = v; this->Behavior.SuppressKeyboardFocusRing = v; return static_cast<Derived&>(*this); }
        Derived& TouchAction(UI::TouchAction a) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.TouchAction = a; return static_cast<Derived&>(*this); }
        Derived& SetCursor(UI::Cursor c) requires ((Caps & OptionCap::Interaction) != 0) { this->Style.Cursor = c; return static_cast<Derived&>(*this); }

        // Size
        Derived& Size(UI::ComponentSize s) requires ((Caps & OptionCap::Size) != 0) { this->_Size = s; return static_cast<Derived&>(*this); }
        Derived& Small() requires ((Caps & OptionCap::Size) != 0) { this->_Size = UI::ComponentSize::Small; return static_cast<Derived&>(*this); }
        Derived& Large() requires ((Caps & OptionCap::Size) != 0) { this->_Size = UI::ComponentSize::Large; return static_cast<Derived&>(*this); }
    };

    struct ElementOptions : OptionsBase<ElementOptions, OptionCap::Element>
    {
        ElementOptions() = default;
        ElementOptions(const ElementOptionsData& data) : OptionsBase(data) {}
    };
    static_assert(sizeof(ElementOptions) == sizeof(ElementOptionsData), "OptionsBase must add zero size overhead");

    struct TextOptions : OptionsBase<TextOptions, OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Text | OptionCap::Interaction>
    {
        TextOptions() = default;
        explicit TextOptions(const ElementOptionsData& options) : OptionsBase(options) {}
        static TextOptions Of(const ElementOptionsData& owner)
        {
            TextOptions options;
            options.Text = owner.Text;
            options.Text.Wrapping = owner.Text.Wrapping.Or(TextWrap::NoWrap);
            return options;
        }
        static TextOptions Of(const ElementOptionsData& owner, const ElementOptionsData& label)
        {
            TextOptions options(label);
            options.Text.FontColor = label.Text.FontColor.Or(owner.Text.FontColor);
            options.Text.FontSize = label.Text.FontSize.Or(owner.Text.FontSize);
            options.Text.Overflow = label.Text.Overflow.Or(owner.Text.Overflow);
            options.Text.StyleFlags = label.Text.StyleFlags.Or(owner.Text.StyleFlags);
            if (!label.Text.FontFamily) options.Text.FontFamily = owner.Text.FontFamily;
            options.Text.Alignment = label.Text.Alignment.Or(owner.Text.Alignment);
            options.Text.Wrapping = label.Text.Wrapping.Or(owner.Text.Wrapping.Or(TextWrap::NoWrap));
            return options;
        }
    };

    void DefaultRenderBackground(Element* element);
    void DefaultRenderForeground(Element* element);
    void DrawFocusRing(Rect32 rect, BorderRadius radius, f32 t, i32 offset = 2);
    Corners InnerClipRadii(const Element* element);

    Element& MakeElement(const SChar* id, const ElementOptionsData& options = {},
        const ElementType& type = ElementTypeOf<ElementResult>);
    template <typename TResult>
    Element& MakeElement(const SChar* id, const ElementOptionsData& options = {})
    {
        return MakeElement(id, options, ElementTypeOf<TResult>);
    }
    Element& MakeElement(const SChar* prefix, u64 key, const ElementOptionsData& options = {},
        const ElementType& type = ElementTypeOf<ElementResult>);
    template <typename TResult>
    Element& MakeElement(const SChar* prefix, u64 key, const ElementOptionsData& options = {})
    {
        return MakeElement(prefix, key, options, ElementTypeOf<TResult>);
    }
    const SChar* KeyedID(const SChar* prefix, u64 key);
    SString CopyFrameString(SString value);
    const SChar* CopyFrameText(const SChar* text);

    Json::Value CaptureString(SArena* arena, SString value);
    Json::Value CaptureColor(SArena* arena, Color color);
    Json::Value CaptureIcon(SArena* arena, const Icons::Icon& icon);
    struct FrameSnapshot
    {
        u32 Frame = 0;
        Json::Value Root = {};
        Json::Value ElementDefaults = {};
        Json::Value DataDefaults = {};
    };
    // Completed frame only, on the UI thread. Output owns its data in a separate caller arena.
    FrameSnapshot CaptureFrame(SArena* destination);
    struct PropertyLookup
    {
        const Json::Value* Value = nullptr;
        const Json::Value* Known = nullptr;
        u32 Depth = 0;
    };
    PropertyLookup FindProperty(const FrameSnapshot& snapshot, const Json::Value* element, const Json::Value* path);
    Element* GetElement(ElementID ID);
    const SChar* GetElementIDText(ElementID ID);
    ElementResult ResultFromElement(Element* element);
    KeyboardInput TakeKeyboardInput(Element* element);

    const Element* GetRootElement();
    const Element* FindChild(const Element* parent, const SChar* id);
    void BeginParent(Element* element);
    void EndParent();
    Element* GetCurrentParent();

    void BeginFloatingLayer(Layer layer);
    void EndFloatingLayer();

    bool SetKeyboardFocus(ElementID ID, KeyboardFocusState state);
    void ClearKeyboardFocus();
    KeyboardFocusInfo GetKeyboardFocus();

    void PushFocusScope(ElementID scopeID, bool holdsCancel = false);
    void PopFocusScope(ElementID scopeID);
    bool IsFocusScopeActive(ElementID scopeID);
    bool WasFocusScopeCancelled(ElementID scopeID);
    bool IsInActiveFocusScope(const Element* element);

    struct InheritedStyle
    {
        Opt<ComponentSize> Size;

        Opt<Color> FontColor;
        const SChar* FontFamily = nullptr;
        Opt<u16> FontSize;
        Opt<u16> StyleFlags;
        Opt<Renderer::TextAlign> TextAlign;
        Opt<TextWrap> Wrapping;
        Opt<Renderer::TextOverflow> Overflow;
    };
    inline constexpr u16 InheritedStyleFlags = Renderer::TextStyle_Bold | Renderer::TextStyle_Italic;
    inline bool IsComponentPart(const SChar* id) { return id && id[0] == u'_' && id[1] == u'_'; }
    void PushInheritedStyle(const InheritedStyle& style);
    void PopInheritedStyle();
    const InheritedStyle& GetInheritedStyle();

    ComponentSize EffectiveComponentSize(Opt<ComponentSize> explicitSize = {});

    struct ControlMetrics
    {
        UI::Padding Padding = {};
        u16 Gap = 0;
        f32 Height = 0.0f;
        u16 CornerRadius = 0;
        u16 BorderWidth = 0;
    };
    ControlMetrics GetControlMetrics(Opt<ComponentSize> size = {});

    bool NextEvent(Event** evt);
    void ConsumeEvent(Event* evt);
    bool CancelPressed();

    Point32 GetMousePosition();
    Point32 GetMousePositionInScrollSpace(const Element* element);
    ElementID GetHotID();
    ElementID GetActiveID(::Input::PointerButton button = ::Input::PointerButton::Left);

    bool IsMouseButtonDown(::Input::PointerButton button = ::Input::PointerButton::Left);
    bool IsKeyboardModality();

    void ScrollTo(ElementID ID, ScrollOffset target);
    bool ScrollIntoView(ElementID ID, ElementID outermost = {});
    void ReportScrollEnds(Element* element, bool atTop, bool atBottom, bool atLeft, bool atRight);
    f32 ScrollPixelsFromDelta(f32 delta, ::Input::ScrollUnit unit);

    struct WheelDelta
    {
        f32 X = 0.0f;
        f32 Y = 0.0f;
    };

    enum class ScrollAxes : u8
    {
        None = 0,
        Horizontal = (1 << 0),
        Vertical = (1 << 1),
        Both = Horizontal | Vertical,
    };

    constexpr ScrollAxes operator|(ScrollAxes a, ScrollAxes b) { return (ScrollAxes)((u8)a | (u8)b); }
    constexpr bool HasAxis(ScrollAxes axes, ScrollAxes axis) { return ((u8)axes & (u8)axis) != 0; }

    ScrollAxes ScrollableAxes(const Element* element);
    WheelDelta ResolveWheelDelta(const Event& event, ScrollAxes available);

    template <typename Fn>
    inline bool ConsumeScrollEvents(ElementID targetID, ScrollAxes axes, Fn&& onScroll)
    {
        bool consumed = false;
        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            if (evt->Kind != EventKind::Scroll || evt->TargetID != targetID) continue;
            onScroll(*evt, ResolveWheelDelta(*evt, axes));
            ConsumeEvent(evt);
            consumed = true;
        }
        return consumed;
    }

    struct DragSample
    {
        Point32 Position = {};
        DragSample* Next = nullptr;
    };

    struct DragState
    {
        ElementID DragID = {};
        f32 DragStartValue = 0.0f;
        ElementID SourceID = {};
        Point32 PressPosition = {};
        Point32 Position = {};
        const DragSample* Samples = nullptr;
        u8 Started : 1 = false;
        u8 Released : 1 = false;
        u8 Cancelled : 1 = false;
    };
    DragState GetDragState(ElementID id = {});
    void CancelDrag(ElementID id);
    void SetDragStartValue(ElementID id, f32 value);

    struct DropState
    {
        bool Active = false;
        Point32 Position = {};
        ::Input::DropSummary Summary = {};
        ElementID TargetID = {};
    };
    DropState GetDropState();
    const ::Input::DropPayload* GetDropPayload(ElementID id);

    struct TextHighlight
    {
        u32 Start = 0;
        u32 Length = 0;
        Opt<Color> TextColor = {};
        Opt<Color> BackgroundColor = {};
        Opt<u16> Decorations = {};
        Opt<Color> DecorationColor = {};
        u16 CornerRadius = 0;
        u16 HorizontalPadding = 0;
    };

    struct TextVisibleRange
    {
        const SChar* Text = nullptr;
        u32 TextLength = 0;
        u32 Start = 0;
        u32 Length = 0;
        u32 FirstLine = 0;
        u32 LastLine = 0;
        u64 Revision = 0;
    };

    struct TextHighlightSink
    {
        void* _Context = nullptr;
        void (*_Add)(void* context, const TextHighlight& highlight) = nullptr;
        void (*_AddLineBackground)(void* context, u32 lineIndex, Color color) = nullptr;

        void Add(const TextHighlight& highlight)
        {
            if (_Add) _Add(_Context, highlight);
        }

        void AddLineBackground(u32 lineIndex, Color color)
        {
            if (_AddLineBackground) _AddLineBackground(_Context, lineIndex, color);
        }
    };

    using TextHighlightCallback = void (*)(void* userData, const TextVisibleRange& range, TextHighlightSink* sink);

    SArena* GetArena();
    SArena* GetPermanentArena();
    Size32 GetWindowSize();
    Layer GetCurrentFloatingLayer();
    u32 GetCurrentFrame();

    f32 GetAnimationRate();

    bool IsFrostEnabled();

    u32 GetElementPoolCount();
    u32 GetElementPoolCapacity();
    struct PhaseTimings
    {
        f32 MeasureMs = 0.0f;
        f32 ArrangeMs = 0.0f;
        f32 RenderMs = 0.0f;
    };
    PhaseTimings GetPhaseTimings();
}
