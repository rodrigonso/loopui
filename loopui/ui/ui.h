#pragma once

#include "loopui/platform/renderer/types.h"
#include "loopui/platform/windowing/windowing.h"
#include "loopui/core/types/schar.h"
#include "loopui/ui/layout.h"
#include "loopui/ui/theme.h"
#include "loopui/core/types/sstring.h"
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
    inline const ElementType ElementTypeOf = { TResult::TypeName, sizeof(typename TResult::Data), alignof(typename TResult::Data),
        [](void* data)
        {
            using Data = typename TResult::Data;
            static_assert(__is_trivially_copyable(Data), "Element data must be trivially copyable");
            const Data initial = {};
            memcpy(data, &initial, sizeof(Data));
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
            return TResult::CaptureData(*static_cast<const typename TResult::Data*>(data), arena);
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

    // Frost is a floating layer's fill when UI::Settings asks for frosted layers, and its
    // background colour otherwise.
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
        u32 KeyboardFocusable : 1 = false;
        u32 KeyboardActivatable : 1 = false;
        u32 KeyboardNavRootX : 1 = false;
        u32 KeyboardNavRootY : 1 = false;
        u32 KeyboardNavRootTransparent : 1 = false;
        u32 Disabled : 1 = false;
        u32 Selected : 1 = false;
        u32 SuppressHoverOverlay : 1 = false;
        u32 SuppressPressedOverlay : 1 = false;
        u32 SuppressKeyboardFocusRing : 1 = false;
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

    struct ElementState
    {
        // Per-keyboard-nav-root focus memory
        ElementID KeyboardFocusTargetID = 0;
        ElementID SuspendedKeyboardFocusTargetID = 0;
        ElementID FloatingRootID = 0;
        ElementID ParentKeyboardNavRootID = 0;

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

        inline bool IsKeyboardHot() const { return KeyboardFocus == KeyboardFocusState::Hot; }
        inline bool IsKeyboardActive() const { return KeyboardFocus == KeyboardFocusState::Active; }

        // The blend for a look hover and press share, such as something a row reveals on hover.
        // HotT and ActiveT ease toward exclusive targets at one rate, so a press takes one down as
        // the other comes up and a release the reverse; their sum holds through either handoff,
        // where the larger of the two would dip to about a half.
        inline f32 EngagedT() const
        {
            const f32 t = HotT + ActiveT;
            return t < 1.0f ? t : 1.0f;
        }
    };
    static_assert(__is_trivially_copyable(ElementState));
    static_assert(sizeof(ElementState) == 88, "ElementState layout changed; audit hot-state padding");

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
        u8 HasScrollExemptChild : 1 = false; // any child with Layout.IgnoresParentScroll
        u8 ChildLayerMask = 0; // bit per Layer present among children
        u32 PerfPlace = 0; // the element's place in the perf counters' table, set as it is built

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
    static_assert(sizeof(Element) <= 544, "Element layout grew; audit hot-element padding");

    // Every node in the UI tree is an Element, so walking the layout links back down to
    // Element is always sound. Layout itself never does this - it only sees LayoutNode.
    inline Element* AsElement(LayoutNode* node) { return static_cast<Element*>(node); }
    inline Element* FirstChildOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.First) : nullptr; }
    inline Element* LastChildOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.Last) : nullptr; }
    inline Element* NextSiblingOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.Next) : nullptr; }
    inline Element* PrevSiblingOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.Prev) : nullptr; }
    inline Element* VisualParentOf(const LayoutNode* element) { return element ? AsElement(element->Hierarchy.Parent) : nullptr; }
    inline Element* LogicalParentOf(const Element* element) { return element ? element->LogicalParent : nullptr; }

    // Element options, results and the frame API ------------------------------------------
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

    // A field's frame: a fill inside a control edge, or none, for a field set into a surface that
    // already frames it.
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
    };

    struct Event
    {
        EventKind Kind = EventKind::None;
        u16 Modifiers = 0;
        u16 ConsumedModifiers = 0;
        ::Input::Key Key = {};
        u8 IsText : 1 = false;
        u8 IsGlobalChord : 1 = false;

        // EventKind::Action only.
        Input::ActionHandle Action = {};
        Input::ActionScope ActionScope = Input::ActionScope::Global;
        Input::ActionSemantics Semantics = {};
        ::Input::KeyPhase KeyPhase = ::Input::KeyPhase::Press;

        ::Input::PointerButton PointerButton = ::Input::PointerButton::None;
        Point32 Position = {};
        f32 ScrollDeltaX = 0;
        f32 ScrollDeltaY = 0;
        ::Input::ScrollUnit ScrollUnit = ::Input::ScrollUnit::Line;
        u32 CodePoint = 0; // EventKind::Text: the scalar value to insert
        u64 TimestampUs = 0;
        ElementID TargetID = 0; // routed pointer/scroll target from the previous frame tree

        Event* Next = nullptr;
        Event* Prev = nullptr;
    };

    enum ElementResultFlag : u32
    {
        // Mouse press
        LeftPressed = (1 << 0),
        MiddlePressed = (1 << 1),
        RightPressed = (1 << 2),

        // Dragging
        LeftDragging = (1 << 3),
        MiddleDragging = (1 << 4),
        RightDragging = (1 << 5),

        // Double-dragging
        LeftDoubleDragging = (1 << 6),
        MiddleDoubleDragging = (1 << 7),
        RightDoubleDragging = (1 << 8),

        // Triple-dragging
        LeftTripleDragging = (1 << 9),
        MiddleTripleDragging = (1 << 10),
        RightTripleDragging = (1 << 11),

        // Released
        LeftReleased = (1 << 12),
        MiddleReleased = (1 << 13),
        RightReleased = (1 << 14),

        // Clicked
        LeftClicked = (1 << 15),
        MiddleClicked = (1 << 16),
        RightClicked = (1 << 17),

        // Double-clicked
        LeftDoubleClicked = (1 << 18),
        MiddleDoubleClicked = (1 << 19),
        RightDoubleClicked = (1 << 20),

        // Triple-clicked
        LeftTripleClicked = (1 << 21),
        MiddleTripleClicked = (1 << 22),
        RightTripleClicked = (1 << 23),

        // Keyboard activation
        KeyboardPressed = (1 << 24),

        // Passive mouse info
        Hovering = (1 << 25),  // genuinely hot (no competing active)
        MouseOver = (1 << 26), // geometry overlap, may be occluded

        DragStarted = (1 << 27),
        DragEnded = (1 << 28),

        Activating = LeftPressed | KeyboardPressed,
        Activated = LeftClicked | KeyboardPressed,
    };

    struct ElementResult
    {
        struct Data {};
        static constexpr const SChar* TypeName = S("element");
        static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
        Element* Box = nullptr;
        u32 Flags = 0;
        u16 Modifiers = 0;
        Point32 PressPosition = {}; // Last pointer press in the element's scroll space.
        f32 ScrollX = 0;
        f32 ScrollY = 0;
        KeyboardFocusState KeyboardFocus = KeyboardFocusState::None;

        Input::NavigateInfo Navigate = {};
        Input::EditInfo Edit = {};
        SString Text = {};        // text to insert: every Text event routed here this frame, concatenated
        u8 Submitted : 1 = false; // Enter/Return while focus-active (editing mode)
        u8 Cancelled : 1 = false; // Escape

        // Primary action: left button, or Space/Enter on a focused element.
        inline bool Activated() const { return !!(Flags & ElementResultFlag::Activated); }
        inline bool Activating() const { return !!(Flags & ElementResultFlag::Activating); }

        // Left/Middle/Right are consecutive bits in every family (asserted in ui.cpp).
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
        Opt<bool> Droppable = {};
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
        // Between rows and between columns, as CSS's row-gap and column-gap: which is the gap
        // along the flow and which the one between wrapped lines follows the direction.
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

// The builders an options type offers, in the groups a component takes or leaves. A component
// offers an option only when it has something for it to act on, so that a call which compiles
// does something: tests/options_tests.cpp holds every component to that.
//
//   Box          how large the element is, how opaque, and whether it is disabled. Every component
//                takes it.
//   Place        where the element sits among its siblings: its margin, its share of free space,
//                its alignment and position. For a component a caller places in a parent, which
//                is every one but those that float over the window or are a part of another.
//   Surface      what the element's own box is painted with, and its padding and border.
//   Flow         how the element lays out the children a caller builds into it: Direction, the
//                axis they run along, and Arrange, the rest. A component that lays out its own
//                parts takes Direction alone when it can run either way.
//   Glyph        the colour and size of what the component draws from a font.
//   Face         the font family and the bold, italic and line styles.
//   Paragraph    how a run of text wraps, aligns and overflows its box.
//   Text         Glyph, Face and Paragraph together: for a component with exactly one text. A
//                single-line field takes Glyph and Face; a component with several texts takes none,
//                and a TextOptions for each of them by name instead.
//   Interaction  what the pointer and keyboard can do to the element.
//   Size         the component size, for a component whose metrics follow it, or which passes it
//                on to what is built inside it.
//
// ElementOptions, which every options type derives from, offers all but the text groups. A type
// that leaves one of the others out says so with S_UI_NO_*_BUILDERS, which makes a call to one
// of its builders an error rather than a call that reaches the base and is ignored.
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

// The text style a container passes down to the texts and icons inside it, as CSS inherits
// color, font, text-align and white-space. See InheritedStyle.
#define S_UI_INHERITED_TEXT_BUILDERS(Type)                                                                                                 \
    Type& FontColor(Color c) { Text.FontColor = c; return *this; }                                                                         \
    Type& FontSize(u16 s) { Text.FontSize = s; return *this; }                                                                             \
    Type& FontFamily(const SChar* f) { Text.FontFamily = f; return *this; }                                                                \
    Type& Bold(bool v = true) { const u16 f = Text.StyleFlags.Or(Renderer::TextStyle_None); Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_Bold) : (u16)(f & (u16)~Renderer::TextStyle_Bold); return *this; }\
    Type& Italic(bool v = true) { const u16 f = Text.StyleFlags.Or(Renderer::TextStyle_None); Text.StyleFlags = v ? (u16)(f | Renderer::TextStyle_Italic) : (u16)(f & (u16)~Renderer::TextStyle_Italic); return *this; }\
    Type& TextAlign(Renderer::TextAlign a) { Text.Alignment = a; return *this; }                                                           \
    Type& TextWrap(UI::TextWrap v) { Text.Wrapping = v; return *this; }

// For a component with no text of its own and nothing of the caller's inside it to pass a style to.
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
    Type& Droppable(bool v = true) { Behavior.Droppable = v; return *this; }                                                               \
    Type& KeyboardFocusable(bool v = true) { Behavior.KeyboardFocusable = v; return *this; }                                               \
    Type& KeyboardActivatable(bool v = true) { Behavior.KeyboardActivatable = v; if (v) Behavior.KeyboardFocusable = true; return *this; } \
    Type& KeyboardNavRootX(bool v = true) { Behavior.KeyboardNavRootX = v; return *this; }                                                 \
    Type& KeyboardNavRootY(bool v = true) { Behavior.KeyboardNavRootY = v; return *this; }                                                 \
    Type& KeyboardNavRoot(bool v = true) { Behavior.KeyboardNavRootX = v; Behavior.KeyboardNavRootY = v; return *this; }                   \
    Type& KeyboardNavRootTransparent(bool v = true) { Behavior.KeyboardNavRootTransparent = v; return *this; }                             \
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
    void KeyboardFocusable(bool v = true) = delete;                                                                                        \
    void KeyboardActivatable(bool v = true) = delete;                                                                                      \
    void KeyboardNavRootX(bool v = true) = delete;                                                                                         \
    void KeyboardNavRootY(bool v = true) = delete;                                                                                         \
    void KeyboardNavRoot(bool v = true) = delete;                                                                                          \
    void KeyboardNavRootTransparent(bool v = true) = delete;                                                                               \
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

    // A run of text: UI::Text, and the one label of a component that has one.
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
        // Every option another type holds, for a component that builds its text from its own.
        explicit TextOptions(const ElementOptions& options) { static_cast<ElementOptions&>(*this) = options; }
        // The text a component was asked to draw its label with: what its own options hold of
        // the Text group, and nothing of the box they describe. A label is one line unless they
        // say .TextWrap(TextWrap::Wrap), as a button's is with `white-space: nowrap` on the web.
        static TextOptions Of(const ElementOptions& owner)
        {
            TextOptions options;
            options.Text = owner.Text;
            options.Text.Wrapping = owner.Text.Wrapping.Or(TextWrap::NoWrap);
            return options;
        }
        // The same for a component that also takes its label's options whole, as a button does with
        // .Label(...): those come first, and say where the label sits as well.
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
        // Everything the UI layer keeps for one context: the element tree and focus, the theme,
        // appearance settings, the action catalog and the debug overlay. Create needs the
        // context's Runtime::Settings bound, because it loads appearance settings and hotkeys;
        // it binds what it creates.
        struct Context;
        Context* Create(SArena* permanentArena, SArena* frameArena, const Theme::AppCatalog& themes);
        void Destroy(Context* context);
        // Null unbinds.
        void Bind(Context* context);
        // Whether a frame has begun and isn't drawn yet: what is built in it may still be read.
        bool IsFrameRendering();
        // Fails unless every element and floating layer begun since UI::Build has been ended,
        // naming the ones left open. builder is who was building, such as "App::Build".
        void CheckBalanced(const SChar* builder);
        // Closes the action catalog once the app has registered its actions.
        void CompleteRegistration();
        // The app bar's drag regions from the last frame built, in logical pixels.
        const Rect32* GetDragAreas(u32* outCount);
        // Once per process, after its last context is destroyed and before the renderer shuts
        // down: releases what contexts share, which is the label text cache.
        void ShutdownProcess();
    }
    void BeginFrame(Size32 windowSize, f32 scale, u32 doubleClickTimeMs);
    void Build();
    void EndFrame();
    // Close live payload access before resetting the frame arena.
    void EndFrameData();

    // Elements
    void DefaultRenderBackground(Element* element);
    void DefaultRenderForeground(Element* element);

    Element& MakeElement(const SChar* id, const ElementOptions& options = {},
        const ElementType& type = ElementTypeOf<ElementResult>);
    template <typename TResult>
    Element& MakeElement(const SChar* id, const ElementOptions& options = {})
    {
        return MakeElement(id, options, ElementTypeOf<TResult>);
    }
    const SChar* KeyedID(const SChar* prefix, u64 key);
    SString CopyFrameString(SString value);

    // Element capture: component CaptureData builds its object from these. It writes every field
    // on every call, with null for a value that is absent; CaptureFrame leaves out each field that
    // equals what the type's Data{} captures, and fails fast on a field Data{} does not capture.
    Json::Value CaptureString(SArena* arena, SString value);
    Json::Value CaptureColor(SArena* arena, Color color); // "#RRGGBBAA"
    // The Id name, "catalog:<n>:<hex value>" for an app catalog, "image", or null for no icon.
    Json::Value CaptureIcon(SArena* arena, const Icons::Icon& icon);
    struct FrameSnapshot
    {
        u32 Frame = 0;
        Json::Value Root = {};
        // Elements leave out fields that hold their default. These hold every field with its
        // default: ElementDefaults the element's own, and DataDefaults each captured type's data,
        // keyed by type name.
        Json::Value ElementDefaults = {};
        Json::Value DataDefaults = {};
    };
    // Completed frame only, on the UI thread. Output owns its data in a separate caller arena.
    FrameSnapshot CaptureFrame(SArena* destination);
    struct PropertyLookup
    {
        // The property's value, its default when the element leaves it out; null when no element
        // of that type has the property.
        const Json::Value* Value = nullptr;
        // Where lookup stopped: the defaults of the object the name at path[Depth] was not found in.
        const Json::Value* Known = nullptr;
        u32 Depth = 0;
    };
    // Reads an element of a snapshot at a path of field names, such as ["style", "opacity"].
    PropertyLookup FindProperty(const FrameSnapshot& snapshot, const Json::Value* element, const Json::Value* path);
    Element* GetElement(ElementID ID);
    ElementResult ResultFromElement(Element* element);

    // Tree
    const Element* GetRootElement();
    const Element* FindChild(const Element* parent, const SChar* id);
    // Children made until the matching EndParent go inside element. Every Begin a component
    // offers comes down to this, and every End to EndParent, which fails when nothing is open:
    // an End without its Begin.
    void BeginParent(Element* element);
    void EndParent();
    Element* GetCurrentParent();

    // Floating layers
    void BeginFloatingLayer(Layer layer);
    void EndFloatingLayer();

    // Keyboard navigation focus
    // Returns true when the element's owning root is in the active keyboard
    // scope: the active leaf, a transparent ancestor, or the nearest opaque root.
    bool IsInActiveKeyboardNavRoot(const Element* element);
    // The same test as hops from the active leaf outwards, or -1 when out of scope. Callers
    // ordering competing claims — a modal against the page behind it — take the smallest.
    i32 GetActiveKeyboardNavRootDistance(const Element* element);
    // The keyboard nav root enclosing the current build position. Zero outside Build.
    ElementID GetCurrentKeyboardNavRootID();
    bool SetKeyboardFocus(ElementID ID, KeyboardFocusState state);
    KeyboardFocusInfo GetKeyboardFocus();

    // Opaque roots suspend the immediate parent's focus while active.
    // Repeated entry is safe and does not overwrite the suspended focus.
    void EnterKeyboardNavRoot(ElementID navRootID);
    // Releases an opaque root and restores its suspended parent focus.
    void ExitKeyboardNavRoot(ElementID navRootID);

    // Returns true if the given nav root's parent still has it as the committed
    // active child. Returns false after Escape unwinds it or the element is pruned.
    bool IsKeyboardNavRootActive(ElementID navRootID);

    // Inherited style: what a container passes down to everything built inside it, as CSS's
    // inherited properties do. A container with any of these set pushes them over what it was
    // given, and its End pops them.
    //
    // The component size reaches into components: .Small() on a container makes the buttons in
    // it small. The text style reaches UI::Text and UI::Icon, but not a component's own parts
    // (ids starting "__", such as a button's label): a component styles its own text, as a
    // browser's form controls do.
    struct InheritedStyle
    {
        Opt<ComponentSize> Size;

        // As CSS's color, font-family, font-size, font-weight and font-style, text-align and
        // white-space. Of the style flags only Bold and Italic inherit: a line through or under
        // text is drawn on the text it was set on.
        Opt<Color> FontColor;
        const SChar* FontFamily = nullptr;
        Opt<u16> FontSize;
        Opt<u16> StyleFlags;
        Opt<Renderer::TextAlign> TextAlign;
        Opt<TextWrap> Wrapping;
    };
    // The style flags that inherit.
    inline constexpr u16 InheritedStyleFlags = Renderer::TextStyle_Bold | Renderer::TextStyle_Italic;
    // Whether an id names a component's own part, which takes no inherited text style.
    inline bool IsComponentPart(const SChar* id) { return id && id[0] == u'_' && id[1] == u'_'; }
    void PushInheritedStyle(const InheritedStyle& style);
    void PopInheritedStyle();
    const InheritedStyle& GetInheritedStyle();

    // Events
    void PushEvent(const Event& evt);

    // Restricts NextEvent to what the element may claim: it skips, without consuming, whatever
    // must survive a capture surface -- nav-root actions it did not capture, the capture release,
    // and any chord bound at Global scope, which dispatches only in EndFrame and would otherwise
    // be eaten mid-build. Ambient rather than a parameter, so it covers code the surface calls
    // and leaves no second iterator to reach for by mistake. Depth 0 is unrestricted.
    void PushKeyboardCapture(ElementID elementId);
    void PopKeyboardCapture();

    bool NextEvent(Event** evt);
    void ConsumeEvent(Event* evt);
    // Whether Escape (the Cancel action) was pressed this frame, even when focus handling or a
    // control has already taken it. For hints, such as tooltips, that hide on Escape without
    // claiming it.
    bool CancelPressed();

    Input::NavigateInfo NavigateFromEvent(const Event& evt);

    // Pointer and focus queries
    Point32 GetMousePosition();
    Point32 GetMousePositionInScrollSpace(const Element* element);
    ElementID GetHotID();
    ElementID GetActiveID(MouseButton button = MouseButton::Left);

    bool IsMouseButtonDown(MouseButton button = MouseButton::Left);

    // Scroll
    void ScrollTo(ElementID ID, Transform32 target);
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

    // Drag
    struct DragSample
    {
        Point32 Position = {};
        DragSample* Next = nullptr;
    };

    // Engine-owned left drag; adapters own the movement threshold.
    struct DragState
    {
        ElementID DragID = 0;
        f32 DragStartValue = 0.0f;
        ElementID SourceID = 0; // Survives the release/cancellation frame.
        Point32 PressPosition = {};
        Point32 Position = {};
        const DragSample* Samples = nullptr;
        u8 Started : 1 = false;
        u8 Released : 1 = false;
        u8 Cancelled : 1 = false;
    };
    DragState GetDragState(ElementID id = 0); // Empty when id is not the source.
    void CancelDrag(ElementID id);
    void SetDragStartValue(ElementID id, f32 value);

    // Frame context
    SArena* GetArena();
    SArena* GetPermanentArena();
    Size32 GetWindowSize();
    Layer GetCurrentFloatingLayer();
    Cursor GetFrameCursor();
    u32 GetCurrentFrame();

    f32 GetAnimationRate();

    // Whether Frost surfaces draw frosted this frame.
    bool IsFrostEnabled();

    // Debug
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
