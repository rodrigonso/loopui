#pragma once

#include "loopui/platform/renderer/types.h"
#include "loopui/platform/windowing/windowing.h"
#include "loopui/core/types/schar.h"
#include "loopui/ui/layout.h"
#include "loopui/ui/theme.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/input/drop.h"
#include "loopui/platform/input/input.h"
#include "loopui/ui/input/actions.h"
#include "loopui/core/json.h"

struct SArena;
namespace Icons
{
    struct Icon;
}

namespace UI
{
    struct Element;
    struct ElementID
    {
        u64 Value = 0;
        const SChar* Text = nullptr;

        constexpr ElementID() = default;
        constexpr ElementID(u64 value, const SChar* text = nullptr) : Value(value), Text(text) {}
        constexpr bool IsValid() const { return Value != 0; }
        constexpr bool operator==(ElementID other) const { return Value == other.Value; }
        constexpr bool operator!=(ElementID other) const { return Value != other.Value; }
    };

    struct ElementType
    {
        const SChar* Name;
        size_t DataSize;
        size_t DataAlignment;
        void (*Initialize)(void*);
        void (*Release)(void*);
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
        [](void* data)
        {
            if constexpr (requires(typename TResult::Data& value) { TResult::ReleaseData(value); })
            {
                TResult::ReleaseData(*static_cast<typename TResult::Data*>(data));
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

    void ValidateElementData(const Element& element, const ElementType& type);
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
        u32 KeyboardNavRootX : 1 = false;
        u32 KeyboardNavRootY : 1 = false;
        u32 KeyboardNavRootTransparent : 1 = false;
        u32 KeyboardNavRootHoldsCancel : 1 = false;
        u32 Disabled : 1 = false;
        u32 Selected : 1 = false;
        u32 SuppressHoverOverlay : 1 = false;
        u32 SuppressPressedOverlay : 1 = false;
        u32 SuppressKeyboardFocusRing : 1 = false;
        u32 SkipTabOrder : 1 = false;
        Input::KeyboardCapture KeyboardCapture = Input::KeyboardCapture::None;

        inline bool IsKeyboardNavRoot() const { return KeyboardNavRootX || KeyboardNavRootY; }
        inline bool IsOpaqueKeyboardNavRoot() const { return IsKeyboardNavRoot() && !KeyboardNavRootTransparent; }
        inline bool HasKeyboardCapture(Input::KeyboardCapture bit) const { return Input::HasKeyboardCapture(KeyboardCapture, bit); }
    };

    struct ElementStyle
    {
        ElementRenderFn RenderBackground = nullptr;
        ElementRenderFn RenderForeground = nullptr;
        UI::Cursor Cursor = UI::Cursor::Arrow;
        UI::Layer Layer = UI::Layer::Normal;
        Color BackgroundColor = {};
        Color BorderColor = {};
        UI::BorderRadius BorderRadius = {};
        f32 Opacity = 1.0f;
        UI::Material Material = UI::Material::Solid;
        UI::Material SurfaceMaterial = UI::Material::Solid;

        u8 HasShadow = false;
        Renderer::ShadowStyle Shadow = {};
    };

    void RequestStateAnimation();

    struct ElementState
    {
        u64 KeyboardFocusTargetID = 0;
        u64 SuspendedKeyboardFocusTargetID = 0;
        u64 FloatingRootID = 0;
        u64 ParentKeyboardNavRootID = 0;

        u32 LastFrameUsed = 0;
        f32 HotT = 0.0f;
        f32 ActiveT = 0.0f;
        f32 FocusT = 0.0f;

        KeyboardFocusState KeyboardFocus = KeyboardFocusState::None;
        KeyboardFocusState KeyboardFocusTargetState = KeyboardFocusState::None;
        KeyboardFocusState SuspendedKeyboardFocusTargetState = KeyboardFocusState::None;
        u8 IsHot : 1 = false;
        u8 IsActive : 1 = false;
        u8 KeyboardFocusInitialized : 1 = false;
        u8 ParentKeyboardFocusSuspended : 1 = false;
        u8 IsDropTarget : 1 = false;
        u8 HotSettling : 1 = false;
        u8 ActiveSettling : 1 = false;
        u8 FocusSettling : 1 = false;

        inline bool IsKeyboardHot() const { return KeyboardFocus == KeyboardFocusState::Hot; }
        inline bool IsKeyboardActive() const { return KeyboardFocus == KeyboardFocusState::Active; }

        inline f32 SampleHotT() const
        {
            if (HotSettling) RequestStateAnimation();
            return HotT;
        }

        inline f32 SampleActiveT() const
        {
            if (ActiveSettling) RequestStateAnimation();
            return ActiveT;
        }

        inline f32 SampleFocusT() const
        {
            if (FocusSettling) RequestStateAnimation();
            return FocusT;
        }

        inline f32 EngagedT() const
        {
            const f32 t = SampleHotT() + SampleActiveT();
            return t < 1.0f ? t : 1.0f;
        }
    };
    static_assert(__is_trivially_copyable(ElementState));
    static_assert(sizeof(ElementState) == 56, "ElementState layout changed; audit hot-state padding");

    struct Element : LayoutNode
    {
        ElementID ID = 0;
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
            ValidateElementData(*this, ElementTypeOf<TResult>);
            return *static_cast<const typename TResult::Data*>(Data);
        }

        template <typename TResult> typename TResult::Data& DataAs()
        {
            ValidateElementData(*this, ElementTypeOf<TResult>);
            return *static_cast<typename TResult::Data*>(Data);
        }
    };
    static_assert(__is_trivially_copyable(Element));
    static_assert(sizeof(Element) <= 496, "Element layout grew; audit hot-element padding");

    inline Element* AsElement(LayoutNode* node) { return static_cast<Element*>(node); }
    inline Element* FirstChildOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.First) : nullptr; }
    inline Element* LastChildOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.Last) : nullptr; }
    inline Element* NextSiblingOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.Next) : nullptr; }
    inline Element* PrevSiblingOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.Prev) : nullptr; }
    inline Element* VisualParentOf(const LayoutNode* element) { return element ? AsElement(element->Hierarchy.Parent) : nullptr; }
    inline Element* LogicalParentOf(const Element* element) { return element ? element->LogicalParent : nullptr; }

    enum class MouseButton : u8
    {
        Left = 0,
        Middle,
        Right,
        COUNT
    };
    enum class ComponentSize : u8
    {
        Small = 0,
        Medium,
        Large,
        Count
    };

    enum class FieldStyle : u8
    {
        Outlined = 0,
        Bare,
    };

    enum class EventKind : u8
    {
        None = 0,
        MouseMove,
        PointerDown,
        PointerUp,
        Scroll,
        Text,
        Key,
        Action,
        InputReset,
        DropEnter,
        DropMove,
        DropLeave,
        Drop,
    };

    struct Event
    {
        EventKind Kind = EventKind::None;
        u16 Modifiers = 0;
        u16 ConsumedModifiers = 0;
        ::Input::Key Key = {};
        u8 IsText : 1 = false;
        u8 IsGlobalChord : 1 = false;

        Input::ActionHandle Action = {};
        Input::ActionScope ActionScope = Input::ActionScope::Global;
        Input::ActionSemantics Semantics = {};
        ::Input::KeyPhase KeyPhase = ::Input::KeyPhase::Press;

        ::Input::PointerButton PointerButton = ::Input::PointerButton::None;
        Point32 Position = {};
        f32 ScrollDeltaX = 0;
        f32 ScrollDeltaY = 0;
        ::Input::ScrollUnit ScrollUnit = ::Input::ScrollUnit::Line;
        u32 CodePoint = 0;
        u64 TimestampUs = 0;
        ElementID TargetID = 0;
        ::Input::DropSummary DropSummary = {};
        ::Input::DropPayload* DropPayload = nullptr;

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
        u8 Submitted : 1 = false;
        u8 Cancelled : 1 = false;

        inline bool Activated() const { return !!(Flags & ElementResultFlag::Activated); }
        inline bool Activating() const { return !!(Flags & ElementResultFlag::Activating); }

        inline bool _MouseFlag(ElementResultFlag leftOfFamily, MouseButton button) const
        {
            return button < MouseButton::COUNT && !!(Flags & ((u32)leftOfFamily << (u8)button));
        }

        inline bool MousePressed(MouseButton b) const { return _MouseFlag(ElementResultFlag::LeftPressed, b); }
        inline bool MouseReleased(MouseButton b) const { return _MouseFlag(ElementResultFlag::LeftReleased, b); }
        inline bool MouseClicked(MouseButton b) const { return _MouseFlag(ElementResultFlag::LeftClicked, b); }
        inline bool MouseDoubleClicked(MouseButton b) const { return _MouseFlag(ElementResultFlag::LeftDoubleClicked, b); }
        inline bool MouseTripleClicked(MouseButton b) const { return _MouseFlag(ElementResultFlag::LeftTripleClicked, b); }
        inline bool MouseDragging(MouseButton b) const { return _MouseFlag(ElementResultFlag::LeftDragging, b); }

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
        ElementID TargetID = 0;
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
        Opt<bool> KeyboardNavRootX = {};
        Opt<bool> KeyboardNavRootY = {};
        Opt<bool> KeyboardNavRootTransparent = {};
        Opt<bool> Disabled = {};
        Opt<bool> Selected = {};
        Opt<bool> SuppressHoverOverlay = {};
        Opt<bool> SuppressPressedOverlay = {};
        Opt<bool> SuppressKeyboardFocusRing = {};
        Opt<bool> SkipTabOrder = {};
        Opt<Input::KeyboardCapture> KeyboardCapture = {};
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
        Opt<Material> Material = {};
        Opt<Renderer::ShadowStyle> Shadow = {};
    };

#define S_UI_BOX_BUILDERS(Type)                                                                                                            \
    Type& Width(UI::Size w) { Layout.Width = w; return *this; }                                                                            \
    Type& Height(UI::Size h) { Layout.Height = h; return *this; }                                                                          \
    Type& MinWidth(UI::Size w) { Layout.MinWidth = w; return *this; }                                                                      \
    Type& MinHeight(UI::Size h) { Layout.MinHeight = h; return *this; }                                                                    \
    Type& MaxWidth(UI::Size w) { Layout.MaxWidth = w; return *this; }                                                                      \
    Type& MaxHeight(UI::Size h) { Layout.MaxHeight = h; return *this; }                                                                    \
    Type& Opacity(f32 o) { Style.Opacity = o; return *this; }                                                                              \
    Type& Disabled(bool v = true) { Behavior.Disabled = v; return *this; }

#define S_UI_PLACE_BUILDERS(Type)                                                                                                          \
    Type& Margin(UI::Margin m) { Layout.Margin = m; return *this; }                                                                        \
    Type& FlexGrow(u16 v) { Layout.FlexGrow = v; return *this; }                                                                           \
    Type& FlexShrink(u8 v) { Layout.FlexShrink = v; return *this; }                                                                        \
    Type& AlignSelf(UI::AlignSelf a) { Layout.AlignSelf = a; return *this; }                                                               \
    Type& Position(UI::Position p) { Layout.Position = p; return *this; }                                                                  \
    Type& Inset(UI::Inset o) { Layout.Inset = o; return *this; }                                                                           \
    Type& Layer(UI::Layer layer) { Style.Layer = layer; return *this; }

#define S_UI_NO_PLACE_BUILDERS                                                                                                             \
    void Margin(UI::Margin m) = delete;                                                                                                    \
    void FlexGrow(u16 v) = delete;                                                                                                         \
    void FlexShrink(u8 v) = delete;                                                                                                        \
    void AlignSelf(UI::AlignSelf a) = delete;                                                                                              \
    void Position(UI::Position p) = delete;                                                                                                \
    void Inset(UI::Inset o) = delete;                                                                                                      \
    void Layer(UI::Layer layer) = delete;

#define S_UI_SURFACE_BUILDERS(Type)                                                                                                        \
    Type& Padding(UI::Padding p) { Layout.Padding = p; return *this; }                                                                     \
    Type& Border(UI::Border b) { Layout.Border = b; return *this; }                                                                        \
    Type& BackgroundColor(Color c) { Style.BackgroundColor = c; return *this; }                                                                    \
    Type& BorderColor(Color c) { Style.BorderColor = c; return *this; }                                                                    \
    Type& BorderRadius(UI::BorderRadius r) { Style.BorderRadius = r; return *this; }                                                       \
    Type& BoxShadow(Renderer::ShadowStyle s) { Style.Shadow = s; return *this; }                                                           \
    Type& BoxShadow() { Style.Shadow = Renderer::ShadowStyle{}; return *this; }                                                            \
    Type& Material(UI::Material m) { Style.Material = m; return *this; }                                                                   \
    Type& Frost(bool v = true) { Style.Material = v ? UI::Material::Frost : UI::Material::Solid; return *this; }                           \
    Type& RenderBackground(UI::ElementRenderFn fn) { Style.RenderBackground = fn; return *this; }                                          \
    Type& RenderForeground(UI::ElementRenderFn fn) { Style.RenderForeground = fn; return *this; }

#define S_UI_DIRECTION_BUILDERS(Type)                                                                                                      \
    Type& FlexDirection(UI::FlexDirection d) { Layout.Direction = d; return *this; }                                                       \
    Type& Row() { Layout.Direction = UI::FlexDirection::Row; return *this; }                                                               \
    Type& Column() { Layout.Direction = UI::FlexDirection::Column; return *this; }

#define S_UI_ARRANGE_BUILDERS(Type)                                                                                                        \
    Type& Gap(u16 g) { Layout.RowGap = g; Layout.ColumnGap = g; return *this; }                                                            \
    Type& Gap(u16 row, u16 column) { Layout.RowGap = row; Layout.ColumnGap = column; return *this; }                                       \
    Type& RowGap(u16 g) { Layout.RowGap = g; return *this; }                                                                               \
    Type& ColumnGap(u16 g) { Layout.ColumnGap = g; return *this; }                                                                         \
    Type& JustifyContent(UI::JustifyContent j) { Layout.JustifyContent = j; return *this; }                                                \
    Type& AlignItems(UI::AlignItems a) { Layout.AlignItems = a; return *this; }                                                            \
    Type& AlignContent(UI::AlignContent a) { Layout.AlignContent = a; return *this; }                                                      \
    Type& Overflow(UI::Overflow o) { Layout.Overflow = o; return *this; }                                                                  \
    Type& FlexWrap(bool w = true) { Layout.Wrap = w; return *this; }                                                                       \
    Type& Reverse(bool r = true) { Layout.Reverse = r; return *this; }                                                                     \
    Type& HideScrollbar(bool v = true) { Behavior.HideScrollbar = v; return *this; }

#define S_UI_FLOW_BUILDERS(Type)                                                                                                           \
    S_UI_DIRECTION_BUILDERS(Type)                                                                                                          \
    S_UI_ARRANGE_BUILDERS(Type)

#define S_UI_GLYPH_BUILDERS(Type)                                                                                                          \
    Type& FontColor(Color c) { Text.FontColor = c; return *this; }                                                                         \
    Type& FontSize(u16 s) { Text.FontSize = s; return *this; }

#define S_UI_FACE_BUILDERS(Type)                                                                                                           \
    Type& FontFamily(const SChar* f) { Text.FontFamily = f; return *this; }                                                                \
    Type& TextStyleFlags(u16 flags) { Text.StyleFlags = flags; return *this; }                                                             \
    Type& Bold(bool v = true) { const u16 f = Text.StyleFlags.Or(Renderer::TextStyle_None); Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_Bold) : (u16)(f & (u16)~Renderer::TextStyle_Bold); return *this; }\
    Type& Italic(bool v = true) { const u16 f = Text.StyleFlags.Or(Renderer::TextStyle_None); Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_Italic) : (u16)(f & (u16)~Renderer::TextStyle_Italic); return *this; }\
    Type& Underline(bool v = true) { const u16 f = Text.StyleFlags.Or(Renderer::TextStyle_None); Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_Underline) : (u16)(f & (u16)~Renderer::TextStyle_Underline); return *this; }\
    Type& DoubleUnderline(bool v = true) { const u16 f = Text.StyleFlags.Or(Renderer::TextStyle_None); Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_DoubleUnderline) : (u16)(f & (u16)~Renderer::TextStyle_DoubleUnderline); return *this; }\
    Type& Strikethrough(bool v = true) { const u16 f = Text.StyleFlags.Or(Renderer::TextStyle_None); Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_Strikethrough) : (u16)(f & (u16)~Renderer::TextStyle_Strikethrough); return *this; }

#define S_UI_PARAGRAPH_BUILDERS(Type)                                                                                                      \
    Type& TextOverflow(Renderer::TextOverflow o) { Text.Overflow = o; return *this; }                                                      \
    Type& TextAlign(Renderer::TextAlign a) { Text.Alignment = a; return *this; }                                                           \
    Type& TextWrap(UI::TextWrap v) { Text.Wrapping = v; return *this; }

#define S_UI_INHERITED_TEXT_BUILDERS(Type)                                                                                                 \
    Type& FontColor(Color c) { Text.FontColor = c; return *this; }                                                                         \
    Type& FontSize(u16 s) { Text.FontSize = s; return *this; }                                                                             \
    Type& FontFamily(const SChar* f) { Text.FontFamily = f; return *this; }                                                                \
    Type& Bold(bool v = true) { const u16 f = Text.StyleFlags.Or(Renderer::TextStyle_None); Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_Bold) : (u16)(f & (u16)~Renderer::TextStyle_Bold); return *this; }\
    Type& Italic(bool v = true) { const u16 f = Text.StyleFlags.Or(Renderer::TextStyle_None); Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_Italic) : (u16)(f & (u16)~Renderer::TextStyle_Italic); return *this; }\
    Type& TextAlign(Renderer::TextAlign a) { Text.Alignment = a; return *this; }                                                           \
    Type& TextWrap(UI::TextWrap v) { Text.Wrapping = v; return *this; }

#define S_UI_NO_GLYPH_BUILDERS                                                                                                             \
    void FontColor(Color c) = delete;                                                                                                      \
    void FontSize(u16 s) = delete;

#define S_UI_NO_FACE_BUILDERS                                                                                                              \
    void FontFamily(const SChar* f) = delete;                                                                                              \
    void Bold(bool v = true) = delete;                                                                                                     \
    void Italic(bool v = true) = delete;

#define S_UI_NO_PARAGRAPH_BUILDERS                                                                                                         \
    void TextAlign(Renderer::TextAlign a) = delete;                                                                                        \
    void TextWrap(UI::TextWrap v) = delete;

#define S_UI_NO_TEXT_BUILDERS                                                                                                              \
    S_UI_NO_GLYPH_BUILDERS                                                                                                                 \
    S_UI_NO_FACE_BUILDERS                                                                                                                  \
    S_UI_NO_PARAGRAPH_BUILDERS

#define S_UI_TEXT_BUILDERS(Type)                                                                                                           \
    S_UI_GLYPH_BUILDERS(Type)                                                                                                              \
    S_UI_FACE_BUILDERS(Type)                                                                                                               \
    S_UI_PARAGRAPH_BUILDERS(Type)

#define S_UI_INTERACTION_BUILDERS(Type)                                                                                                    \
    Type& Hoverable(bool v = true) { Behavior.Hoverable = v; return *this; }                                                               \
    Type& Clickable(bool v = true) { Behavior.MouseClickable = v; return *this; }                                                          \
    Type& Draggable(bool v = true) { Behavior.Draggable = v; return *this; }                                                               \
    Type& Droppable(bool v = true) { Behavior.DropKinds = v ? ::Input::DropKind::All : 0u; return *this; }                                 \
    Type& Droppable(u32 kinds) { Behavior.DropKinds = kinds & ::Input::DropKind::All; return *this; }                                      \
    Type& KeyboardFocusable(bool v = true) { Behavior.KeyboardFocusable = v; return *this; }                                               \
    Type& KeyboardActivatable(bool v = true) { Behavior.KeyboardActivatable = v; if (v) Behavior.KeyboardFocusable = true; return *this; } \
    Type& KeyboardNavRootX(bool v = true) { Behavior.KeyboardNavRootX = v; return *this; }                                                 \
    Type& KeyboardNavRootY(bool v = true) { Behavior.KeyboardNavRootY = v; return *this; }                                                 \
    Type& KeyboardNavRoot(bool v = true) { Behavior.KeyboardNavRootX = v; Behavior.KeyboardNavRootY = v; return *this; }                   \
    Type& KeyboardNavRootTransparent(bool v = true) { Behavior.KeyboardNavRootTransparent = v; return *this; }                             \
    Type& SkipTabOrder(bool v = true) { Behavior.SkipTabOrder = v; return *this; }                                                         \
    Type& KeyboardCapture(UI::Input::KeyboardCapture m) { Behavior.KeyboardCapture = m; return *this; }                                    \
    Type& Selected(bool v = true) { Behavior.Selected = v; return *this; }                                                                 \
    Type& SuppressHoverOverlay(bool v = true) { Behavior.SuppressHoverOverlay = v; return *this; }                                         \
    Type& SuppressPressedOverlay(bool v = true) { Behavior.SuppressPressedOverlay = v; return *this; }                                     \
    Type& SuppressKeyboardFocusRing(bool v = true) { Behavior.SuppressKeyboardFocusRing = v; return *this; }                               \
    Type& SuppressInteractionOverlays(bool v = true) { Behavior.SuppressHoverOverlay = v; Behavior.SuppressPressedOverlay = v; Behavior.SuppressKeyboardFocusRing = v; return *this; }\
    Type& SetCursor(UI::Cursor c) { Style.Cursor = c; return *this; }

#define S_UI_SIZE_BUILDERS(Type)                                                                                                           \
    Type& Size(UI::ComponentSize s) { _Size = s; return *this; }                                                                           \
    Type& Small() { _Size = UI::ComponentSize::Small; return *this; }                                                                      \
    Type& Large() { _Size = UI::ComponentSize::Large; return *this; }

#define S_UI_NO_SURFACE_BUILDERS                                                                                                           \
    void Padding(UI::Padding p) = delete;                                                                                                  \
    void Border(UI::Border b) = delete;                                                                                                    \
    void BackgroundColor(Color c) = delete;                                                                                                        \
    void BorderColor(Color c) = delete;                                                                                                    \
    void BorderRadius(UI::BorderRadius r) = delete;                                                                                        \
    void BoxShadow(Renderer::ShadowStyle s) = delete;                                                                                      \
    void BoxShadow() = delete;                                                                                                             \
    void Material(UI::Material m) = delete;                                                                                                \
    void Frost(bool v = true) = delete;                                                                                                    \
    void RenderBackground(UI::ElementRenderFn fn) = delete;                                                                                \
    void RenderForeground(UI::ElementRenderFn fn) = delete;

#define S_UI_NO_DIRECTION_BUILDERS                                                                                                         \
    void FlexDirection(UI::FlexDirection d) = delete;                                                                                      \
    void Row() = delete;                                                                                                                   \
    void Column() = delete;

#define S_UI_NO_ARRANGE_BUILDERS                                                                                                           \
    void Gap(u16 g) = delete;                                                                                                              \
    void Gap(u16 row, u16 column) = delete;                                                                                                \
    void RowGap(u16 g) = delete;                                                                                                           \
    void ColumnGap(u16 g) = delete;                                                                                                        \
    void JustifyContent(UI::JustifyContent j) = delete;                                                                                    \
    void AlignItems(UI::AlignItems a) = delete;                                                                                            \
    void AlignContent(UI::AlignContent a) = delete;                                                                                        \
    void Overflow(UI::Overflow o) = delete;                                                                                                \
    void FlexWrap(bool w = true) = delete;                                                                                                 \
    void Reverse(bool r = true) = delete;                                                                                                  \
    void HideScrollbar(bool v = true) = delete;

#define S_UI_NO_FLOW_BUILDERS                                                                                                              \
    S_UI_NO_DIRECTION_BUILDERS                                                                                                             \
    S_UI_NO_ARRANGE_BUILDERS

#define S_UI_NO_INTERACTION_BUILDERS                                                                                                       \
    void Hoverable(bool v = true) = delete;                                                                                                \
    void Clickable(bool v = true) = delete;                                                                                                \
    void Draggable(bool v = true) = delete;                                                                                                \
    void Droppable(bool v = true) = delete;                                                                                                \
    void Droppable(u32 kinds) = delete;                                                                                                    \
    void KeyboardFocusable(bool v = true) = delete;                                                                                        \
    void KeyboardActivatable(bool v = true) = delete;                                                                                      \
    void KeyboardNavRootX(bool v = true) = delete;                                                                                         \
    void KeyboardNavRootY(bool v = true) = delete;                                                                                         \
    void KeyboardNavRoot(bool v = true) = delete;                                                                                          \
    void KeyboardNavRootTransparent(bool v = true) = delete;                                                                               \
    void SkipTabOrder(bool v = true) = delete;                                                                                             \
    void KeyboardCapture(UI::Input::KeyboardCapture m) = delete;                                                                           \
    void Selected(bool v = true) = delete;                                                                                                 \
    void SuppressHoverOverlay(bool v = true) = delete;                                                                                     \
    void SuppressPressedOverlay(bool v = true) = delete;                                                                                   \
    void SuppressKeyboardFocusRing(bool v = true) = delete;                                                                                \
    void SuppressInteractionOverlays(bool v = true) = delete;                                                                              \
    void SetCursor(UI::Cursor c) = delete;

#define S_UI_NO_SIZE_BUILDERS                                                                                                              \
    void Size(UI::ComponentSize s) = delete;                                                                                               \
    void Small() = delete;                                                                                                                 \
    void Large() = delete;

    struct ElementOptions
    {
        S_UI_BOX_BUILDERS(ElementOptions)
        S_UI_PLACE_BUILDERS(ElementOptions)
        S_UI_SURFACE_BUILDERS(ElementOptions)
        S_UI_FLOW_BUILDERS(ElementOptions)
        S_UI_INTERACTION_BUILDERS(ElementOptions)
        S_UI_SIZE_BUILDERS(ElementOptions)
        S_UI_INHERITED_TEXT_BUILDERS(ElementOptions)

        ElementLayout Layout = {};
        ElementText Text = {};
        ElementStyleOptions Style = {};
        ElementBehaviorOptions Behavior = {};
        Opt<ComponentSize> _Size = {};
    };

    struct TextOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(TextOptions)
        S_UI_PLACE_BUILDERS(TextOptions)
        S_UI_SURFACE_BUILDERS(TextOptions)
        S_UI_TEXT_BUILDERS(TextOptions)
        S_UI_INTERACTION_BUILDERS(TextOptions)
        S_UI_NO_FLOW_BUILDERS
        S_UI_NO_SIZE_BUILDERS

        TextOptions() = default;
        explicit TextOptions(const ElementOptions& options) { static_cast<ElementOptions&>(*this) = options; }
        static TextOptions Of(const ElementOptions& owner)
        {
            TextOptions options;
            options.Text = owner.Text;
            options.Text.Wrapping = owner.Text.Wrapping.Or(TextWrap::NoWrap);
            return options;
        }
        static TextOptions Of(const ElementOptions& owner, const ElementOptions& label)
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

    // Lifecycle. A runtime context owns its UI and drives these; apps never call them.
    namespace Internal
    {
        struct Context;
        Context* Create(SArena* permanentArena, SArena* frameArena, const Theme::AppCatalog& themes);
        void Destroy(Context* context);
        void Bind(Context* context);
        bool IsFrameRendering();
        void CheckBalanced(const SChar* builder);
        void CompleteRegistration();
        const Rect32* GetDragAreas(u32* outCount);
        struct DropAnswer
        {
            u32 AcceptedKinds = 0;
            u32 EventsRead = 0;
        };
        DropAnswer GetDropAnswer();
        void ShutdownProcess();
    }
    void BeginFrame(Size32 windowSize, f32 scale, u32 doubleClickTimeMs);
    void Build();
    void EndFrame();
    void EndFrameData();

    void DefaultRenderBackground(Element* element);
    void DefaultRenderForeground(Element* element);

    Element& MakeElement(const SChar* id, const ElementOptions& options = {},
        const ElementType& type = ElementTypeOf<ElementResult>);
    template <typename TResult>
    Element& MakeElement(const SChar* id, const ElementOptions& options = {})
    {
        return MakeElement(id, options, ElementTypeOf<TResult>);
    }
    Element& MakeElement(const SChar* prefix, u64 key, const ElementOptions& options = {},
        const ElementType& type = ElementTypeOf<ElementResult>);
    template <typename TResult>
    Element& MakeElement(const SChar* prefix, u64 key, const ElementOptions& options = {})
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
    ElementResult ResultFromElement(Element* element);

    const Element* GetRootElement();
    const Element* FindChild(const Element* parent, const SChar* id);
    void BeginParent(Element* element);
    void EndParent();
    Element* GetCurrentParent();

    void BeginFloatingLayer(Layer layer);
    void EndFloatingLayer();

    bool IsInActiveKeyboardNavRoot(const Element* element);
    i32 GetActiveKeyboardNavRootDistance(const Element* element);
    bool SetKeyboardFocus(ElementID ID, KeyboardFocusState state);
    KeyboardFocusInfo GetKeyboardFocus();

    void EnterKeyboardNavRoot(ElementID navRootID);
    void ExitKeyboardNavRoot(ElementID navRootID);

    bool IsKeyboardNavRootActive(ElementID navRootID);
    bool WasKeyboardNavRootCancelled(ElementID navRootID);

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

    void PushEvent(const Event& evt);

    void PushKeyboardCapture(ElementID elementId);
    void PopKeyboardCapture();

    bool NextEvent(Event** evt);
    void ConsumeEvent(Event* evt);
    bool CancelPressed();

    Input::NavigateInfo NavigateFromEvent(const Event& evt);

    Point32 GetMousePosition();
    Point32 GetMousePositionInScrollSpace(const Element* element);
    ElementID GetHotID();
    ElementID GetActiveID(MouseButton button = MouseButton::Left);

    bool IsMouseButtonDown(MouseButton button = MouseButton::Left);
    bool IsKeyboardModality();

    void ScrollTo(ElementID ID, Transform32 target);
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

    struct DragSample
    {
        Point32 Position = {};
        DragSample* Next = nullptr;
    };

    struct DragState
    {
        ElementID DragID = 0;
        f32 DragStartValue = 0.0f;
        ElementID SourceID = 0;
        Point32 PressPosition = {};
        Point32 Position = {};
        const DragSample* Samples = nullptr;
        u8 Started : 1 = false;
        u8 Released : 1 = false;
        u8 Cancelled : 1 = false;
    };
    DragState GetDragState(ElementID id = 0);
    void CancelDrag(ElementID id);
    void SetDragStartValue(ElementID id, f32 value);

    struct DropState
    {
        bool Active = false;
        Point32 Position = {};
        ::Input::DropSummary Summary = {};
        ElementID TargetID = 0;
    };
    DropState GetDropState();
    const ::Input::DropPayload* GetDropPayload(ElementID id);

    SArena* GetArena();
    SArena* GetPermanentArena();
    Size32 GetWindowSize();
    Layer GetCurrentFloatingLayer();
    Cursor GetFrameCursor();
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
