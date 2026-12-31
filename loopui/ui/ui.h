#pragma once

#include "loopui/renderer/types.h"
#include "loopui/platform/windowing/windowing.h"
#include "loopui/core/types/schar.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/frame.h"
#include "loopui/ui/layout.h"
#include "loopui/ui/materials.h"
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

    namespace Internal
    {
        template <typename TResult>
        constexpr ElementType MakeElementType()
        {
            using Data = typename TResult::Data;
            static_assert(__is_trivially_copyable(Data), "Element data must be trivially copyable");
            return { TResult::TypeName, __is_empty(Data) ? 0 : sizeof(Data), __is_empty(Data) ? 1 : alignof(Data),
                [](void* data)
                {
                    if constexpr (!__is_empty(Data))
                    {
                        const Data initial = {};
                        memcpy(data, &initial, sizeof(Data));
                    }
                },
                [](const void* data, SArena* arena)
                {
                    if constexpr (__is_empty(Data)) return TResult::CaptureData(Data{}, arena);
                    else return TResult::CaptureData(*static_cast<const Data*>(data), arena);
                } };
        }
    }

    template <typename TResult>
    inline constexpr ElementType ElementTypeOf = Internal::MakeElementType<TResult>();

    namespace Internal
    {
        template <PixelSpace Space> CornersIn<Space> InsetCorners(CornersIn<Space> radii, EdgesIn<Space> border)
        {
            const auto inner = [](u16 radius, u16 edgeA, u16 edgeB) -> u16
            {
                const u16 inset = LoopUI::Max(edgeA, edgeB);
                return radius > inset ? (u16)(radius - inset) : (u16)0;
            };
            return {
                inner(radii.TopLeft, border.Left, border.Top),
                inner(radii.TopRight, border.Right, border.Top),
                inner(radii.BottomRight, border.Right, border.Bottom),
                inner(radii.BottomLeft, border.Left, border.Bottom),
            };
        }
        void ValidateElementData(const Element& element, const ElementType& type);
        inline f32 SampleState(f32 value, bool settling)
        {
            if (settling) RequestNextFrame(FrameReason::Animation);
            return value;
        }
    }

    enum class KeyboardFocusState : u8
    {
        None = 0,
        Hot,
        Active
    };

    using BorderRadius = Logical::Corners;
    using Cursor = Windowing::Cursor;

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

    enum class DragMode : u8 { None, Immediate, Threshold };

    struct ElementBehavior
    {
        u32 Hoverable : 1 = false;
        u32 Draggable : 1 = false;
        u32 DragThreshold : 1 = false;
        u32 HideScrollbar : 1 = false;
        u32 ScrollChaining : 1 = true;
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
        u32 AcceptsText : 1 = false;
        u32 HandlesCancel : 1 = false;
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
        Color BackgroundColor = {};
        Color BorderColor = {};
        Physical::Corners BorderRadius = {};
        f32 Opacity = 1.0f;

        u8 HasShadow : 1 = false;
        u8 PixelSnapping : 2 = 0;
        Opt<GlassOptics> GlassShadow = {};
        u32 Backdrop = 0;
    };

    struct ElementState
    {
        ElementID FloatingRootID = {};

        u32 LastFrameUsed = 0;
        u32 PerfPlace = 0;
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

        inline f32 SampleHotT() const { return Internal::SampleState(HotT, HotSettling); }
        inline f32 SampleActiveT() const { return Internal::SampleState(ActiveT, ActiveSettling); }
        inline f32 SampleFocusT() const { return Internal::SampleState(FocusT, FocusSettling); }

        inline f32 EngagedT() const
        {
            const f32 t = HotT + ActiveT;
            return Internal::SampleState(t < 1.0f ? t : 1.0f, HotSettling || ActiveSettling);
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
        u8 MayHavePointerDescendants : 1 = true;
        u8 ChildLayerMask = 0;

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
    static_assert(sizeof(Element) == 448, "Element layout changed; audit hot-element padding");

    inline Element* AsElement(LayoutNode* node) { return static_cast<Element*>(node); }
    inline Element* FirstChildOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.First) : nullptr; }
    inline Element* LastChildOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.Last) : nullptr; }
    inline Element* NextSiblingOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.Next) : nullptr; }
    inline Element* PrevSiblingOf(const LayoutNode* n) { return n ? AsElement(n->Hierarchy.Prev) : nullptr; }
    inline Element* VisualParentOf(const LayoutNode* element) { return element ? AsElement(element->Hierarchy.Parent) : nullptr; }
    inline Element* LogicalParentOf(const Element* element) { return element ? element->LogicalParent : nullptr; }

    using EventKind = ::Input::EventKind;

    struct Event : ::Input::Event
    {
        Input::ActionHandle Action = {};
        bool SuppressClick = false;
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

    enum class KeyboardOpKind : u8
    {
        Text,
        Navigate,
        Edit,
        Submit,
        Cancel,
        Space,
        Tab,
    };

    struct KeyboardOp
    {
        KeyboardOpKind Kind = KeyboardOpKind::Text;
        i8 TabDirection = 0;
        u16 Modifiers = 0;
        union
        {
            SString Text;
            Input::NavigateInfo Navigate;
            Input::EditInfo Edit;
        };

        constexpr KeyboardOp() : Text{} {}
        bool DeletePressed() const { return Kind == KeyboardOpKind::Edit && Edit.Op == Input::EditOp::Delete; }
    };

    using KeyboardOps = Input::SpanView<KeyboardOp>;

    struct ElementResult
    {
        struct Data {};
        static constexpr const SChar* TypeName = LOOPUI_S("element");
        static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
        Element* Box = nullptr;
        u32 Flags = 0;
        u16 Modifiers = 0;
        Physical::Point PressPosition = {};
        f32 ScrollX = 0;
        f32 ScrollY = 0;
        KeyboardFocusState KeyboardFocus = KeyboardFocusState::None;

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
        bool TabCaptured = false;
        bool TabReleased = false;

        bool IsActive(ElementID id) const { return TargetID == id && State == KeyboardFocusState::Active; }
    };

    enum class FocusScopeMode : u8 { Independent, Transient };
    enum class FocusScopeNavigation : u8 { Trap, DismissOnTab, DismissAtBoundary, PassThrough };

    struct FocusScopeOptions
    {
        FocusScopeMode Mode = FocusScopeMode::Independent;
        FocusScopeNavigation Navigation = FocusScopeNavigation::Trap;
        bool HoldsCancel = false;
        ElementID Origin = {};
    };

    struct ElementBehaviorOptions
    {
        Opt<bool> Hoverable = {};
        Opt<bool> Draggable = {};
        bool DragThreshold = false;
        Opt<bool> HideScrollbar = {};
        Opt<bool> ScrollChaining = {};
        Opt<bool> MouseClickable = {};
        Opt<u32> DropKinds = {};
        Opt<bool> KeyboardFocusable = {};
        Opt<bool> KeyboardActivatable = {};
        Opt<bool> AcceptsText = {};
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
        Opt<bool> ClipChildren = {};
        Opt<Position> Position = {};
        Opt<u8> Wrap = {};
        Opt<u8> Reverse = {};
    };

    struct LineHeight
    {
        f32 Encoded = 0.0f;

        static constexpr LineHeight Auto() { return {}; }
        static constexpr LineHeight Multiplier(f32 factor) { return { factor > 0.0f ? -factor : 0.0f }; }
        static constexpr LineHeight Pixels(f32 px) { return { px > 0.0f ? px : 0.0f }; }

        bool IsSet() const { return Encoded != 0.0f; }
        f32 Resolve(f32 naturalHeight, u16 fontSize) const;
        bool operator==(const LineHeight& other) const = default;
    };
    static_assert(sizeof(LineHeight) == 4);

    struct ElementText
    {
        enum ExtFlag : u8
        {
            Ext_FontStyle           = 1 << 0,
            Ext_Decorations         = 1 << 1,
            Ext_DecorationColor     = 1 << 2,
            Ext_LetterSpacing       = 1 << 3,
            Ext_LineHeight          = 1 << 4,
            Ext_TabWidth            = 1 << 5,
            Ext_DecorationThickness = 1 << 6,
            Ext_MaxLines            = 1 << 7,
        };

        Font::Family FontFamily = {};
        Opt<Color> FontColor = {};
        Color DecorationColor = {};
        f32 DecorationThickness = 0.0f;
        f32 LetterSpacing = 0.0f;
        UI::LineHeight LineHeight = {};
        u32 MaxLines = 0;
        Opt<u16> FontSize = {};
        Renderer::FontWeight FontWeight = Renderer::FontWeight::Default;
        Opt<Renderer::TextAlign> Alignment = {};
        Opt<Renderer::TextOverflow> Overflow = {};
        Opt<TextWrap> Wrapping = {};
        u8 FontStyle = Renderer::FontStyle_None;
        u8 Decorations = Renderer::TextDecoration_None;
        u8 FontFeatures = Renderer::FontFeature_None;
        u8 FontFeaturesMask = 0;
        u8 TabWidth = 0;
        u8 ExtMask = 0;

        u8 ResolvedFontFeatures() const { return Renderer::SanitizeFontFeatures((u8)(FontFeatures & FontFeaturesMask)); }
        bool HasDecorationColor() const { return (ExtMask & Ext_DecorationColor) != 0; }
        Opt<Color> DecorationColorOpt() const { return HasDecorationColor() ? Opt<Color>{ DecorationColor } : Opt<Color>{}; }
        u8 ResolvedDecorations() const { return (ExtMask & Ext_Decorations) ? Decorations : Renderer::TextDecoration_None; }
        f32 ResolvedDecorationThickness() const
        {
            return (ExtMask & Ext_DecorationThickness) ? Renderer::SanitizeDecorationThickness(DecorationThickness) : 0.0f;
        }
        UI::LineHeight ResolvedLineHeight() const { return (ExtMask & Ext_LineHeight) ? LineHeight : UI::LineHeight::Auto(); }

        bool HasExtendedStyle() const
        {
            return FontFamily || FontWeight != Renderer::FontWeight::Default || FontFeaturesMask != 0 || ExtMask != 0;
        }

        bool IsEmpty() const
        {
            return !FontColor.Set && !FontSize.Set && !HasExtendedStyle() && !Alignment.Set && !Overflow.Set && !Wrapping.Set;
        }

        bool HasInherited(bool includeOverflow) const
        {
            constexpr u8 c_inheritedExtMask = Ext_FontStyle | Ext_LetterSpacing | Ext_LineHeight | Ext_TabWidth;
            return FontColor || FontSize || FontFamily || (ExtMask & c_inheritedExtMask) != 0
                   || FontWeight != Renderer::FontWeight::Default || FontFeaturesMask != 0
                   || Alignment || Wrapping || (includeOverflow && Overflow);
        }

        ElementText WithDefaults(const ElementText& defaults) const
        {
            if (defaults.IsEmpty()) return *this;
            if (IsEmpty()) return defaults;
            return {
                .FontFamily = FontFamily ? FontFamily : defaults.FontFamily,
                .FontColor = FontColor.Or(defaults.FontColor),
                .DecorationColor = (ExtMask & Ext_DecorationColor) ? DecorationColor : defaults.DecorationColor,
                .DecorationThickness = (ExtMask & Ext_DecorationThickness) ? DecorationThickness : defaults.DecorationThickness,
                .LetterSpacing = (ExtMask & Ext_LetterSpacing) ? LetterSpacing : defaults.LetterSpacing,
                .LineHeight = (ExtMask & Ext_LineHeight) ? LineHeight : defaults.LineHeight,
                .MaxLines = (ExtMask & Ext_MaxLines) ? MaxLines : defaults.MaxLines,
                .FontSize = FontSize.Or(defaults.FontSize),
                .FontWeight = FontWeight != Renderer::FontWeight::Default ? FontWeight : defaults.FontWeight,
                .Alignment = Alignment.Or(defaults.Alignment),
                .Overflow = Overflow.Or(defaults.Overflow),
                .Wrapping = Wrapping.Or(defaults.Wrapping),
                .FontStyle = (ExtMask & Ext_FontStyle) ? FontStyle : defaults.FontStyle,
                .Decorations = (ExtMask & Ext_Decorations) ? Decorations : defaults.Decorations,
                .FontFeatures = (u8)((FontFeatures & FontFeaturesMask) | (defaults.FontFeatures & (u8)~FontFeaturesMask)),
                .FontFeaturesMask = (u8)(FontFeaturesMask | defaults.FontFeaturesMask),
                .TabWidth = (ExtMask & Ext_TabWidth) ? TabWidth : defaults.TabWidth,
                .ExtMask = (u8)(ExtMask | defaults.ExtMask),
            };
        }

        Renderer::FontSpec ToFontSpec(u16 fallbackSize) const
        {
            const u16 size = FontSize.Or(fallbackSize);
            if (!FontFamily && FontWeight == Renderer::FontWeight::Default && FontFeaturesMask == 0
                && (ExtMask & (Ext_FontStyle | Ext_LetterSpacing | Ext_TabWidth)) == 0)
            {
                return Renderer::FontSpec{ nullptr, size };
            }
            return Renderer::FontSpec{
                FontFamily,
                size,
                (ExtMask & Ext_FontStyle) ? FontStyle : (u8)Renderer::FontStyle_None,
                FontWeight,
                ResolvedFontFeatures(),
                (ExtMask & Ext_TabWidth) ? TabWidth : (u8)0,
                (ExtMask & Ext_LetterSpacing) ? LetterSpacing : 0.0f,
            }.Sanitized();
        }
    };
    static_assert(sizeof(ElementText) == 52);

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
        Opt<GlassOptics> GlassSurface = {};
        Renderer::Shader Backdrop = {};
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

      protected:
        void ApplyMaterial(MaterialVariant variant);
        void ApplyMaterial(SurfaceMaterial material, MaterialVariant variant);
        void ApplyMaterial(const FrostStyle& frost);
        void ApplyMaterial(const GlassStyle& glass);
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
            LineHeight    = 1u << 11,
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

        Derived& Width(UI::Size w) requires ((Caps & OptionCap::Box) != 0) { this->Layout.Width = w; return static_cast<Derived&>(*this); }
        Derived& Height(UI::Size h) requires ((Caps & OptionCap::Box) != 0) { this->Layout.Height = h; return static_cast<Derived&>(*this); }
        Derived& MinWidth(UI::Size w) requires ((Caps & OptionCap::Box) != 0) { this->Layout.MinWidth = w; return static_cast<Derived&>(*this); }
        Derived& MinHeight(UI::Size h) requires ((Caps & OptionCap::Box) != 0) { this->Layout.MinHeight = h; return static_cast<Derived&>(*this); }
        Derived& MaxWidth(UI::Size w) requires ((Caps & OptionCap::Box) != 0) { this->Layout.MaxWidth = w; return static_cast<Derived&>(*this); }
        Derived& MaxHeight(UI::Size h) requires ((Caps & OptionCap::Box) != 0) { this->Layout.MaxHeight = h; return static_cast<Derived&>(*this); }
        Derived& Opacity(f32 o) requires ((Caps & OptionCap::Box) != 0) { this->Style.Opacity = o; return static_cast<Derived&>(*this); }
        Derived& PixelSnapping(bool v) requires ((Caps & OptionCap::Box) != 0) { this->Style.PixelSnapping = v; return static_cast<Derived&>(*this); }
        Derived& Disabled(bool v = true) requires ((Caps & OptionCap::Box) != 0) { this->Behavior.Disabled = v; return static_cast<Derived&>(*this); }

        Derived& Margin(UI::Margin m) requires ((Caps & OptionCap::Place) != 0) { this->Layout.Margin = m; return static_cast<Derived&>(*this); }
        Derived& FlexGrow(u16 v) requires ((Caps & OptionCap::Place) != 0) { this->Layout.FlexGrow = v; return static_cast<Derived&>(*this); }
        Derived& FlexShrink(u8 v) requires ((Caps & OptionCap::Place) != 0) { this->Layout.FlexShrink = v; return static_cast<Derived&>(*this); }
        Derived& AlignSelf(UI::AlignSelf a) requires ((Caps & OptionCap::Place) != 0) { this->Layout.AlignSelf = a; return static_cast<Derived&>(*this); }
        Derived& Position(UI::Position p) requires ((Caps & OptionCap::Place) != 0) { this->Layout.Position = p; return static_cast<Derived&>(*this); }
        Derived& Inset(UI::Inset o) requires ((Caps & OptionCap::Place) != 0) { this->Layout.Inset = o; return static_cast<Derived&>(*this); }
        Derived& Layer(UI::Layer layer) requires ((Caps & OptionCap::Place) != 0) { this->Style.Layer = layer; return static_cast<Derived&>(*this); }

        Derived& Padding(UI::Padding p) requires ((Caps & OptionCap::Surface) != 0) { this->Layout.Padding = p; return static_cast<Derived&>(*this); }
        Derived& Border(UI::Border b) requires ((Caps & OptionCap::Surface) != 0) { this->Layout.Border = b; return static_cast<Derived&>(*this); }
        Derived& BackgroundColor(Color c) requires ((Caps & OptionCap::Surface) != 0) { this->Style.BackgroundColor = c; return static_cast<Derived&>(*this); }
        Derived& Material(MaterialVariant variant = MaterialVariant::Default) requires ((Caps & OptionCap::Surface) != 0)
        {
            this->ApplyMaterial(variant);
            return static_cast<Derived&>(*this);
        }
        Derived& Material(SurfaceMaterial material, MaterialVariant variant = MaterialVariant::Default) requires ((Caps & OptionCap::Surface) != 0)
        {
            this->ApplyMaterial(material, variant);
            return static_cast<Derived&>(*this);
        }
        Derived& Material(const FrostStyle& frost) requires ((Caps & OptionCap::Surface) != 0)
        {
            this->ApplyMaterial(frost);
            return static_cast<Derived&>(*this);
        }
        Derived& Material(const GlassStyle& glass) requires ((Caps & OptionCap::Surface) != 0)
        {
            this->ApplyMaterial(glass);
            return static_cast<Derived&>(*this);
        }
        Derived& BorderColor(Color c) requires ((Caps & OptionCap::Surface) != 0) { this->Style.BorderColor = c; return static_cast<Derived&>(*this); }
        Derived& BorderRadius(UI::BorderRadius r) requires ((Caps & OptionCap::Surface) != 0) { this->Style.BorderRadius = r; return static_cast<Derived&>(*this); }
        Derived& ClipChildren(bool v = true) requires ((Caps & OptionCap::Surface) != 0) { this->Layout.ClipChildren = v; return static_cast<Derived&>(*this); }
        Derived& BoxShadow(Theme::ElevationShadow s) requires ((Caps & OptionCap::Surface) != 0) { this->Style.Shadow = s; return static_cast<Derived&>(*this); }
        Derived& BoxShadow(Renderer::ShadowStyle s) requires ((Caps & OptionCap::Surface) != 0)
        {
            this->Style.Shadow = Theme::ElevationShadow{ s };
            return static_cast<Derived&>(*this);
        }
        Derived& BoxShadow() requires ((Caps & OptionCap::Surface) != 0)
        {
            this->Style.Shadow = Theme::ElevationShadow{};
            return static_cast<Derived&>(*this);
        }
        Derived& BackdropShader(Renderer::Shader shader) requires ((Caps & OptionCap::Surface) != 0)
        {
            this->Style.Backdrop = shader;
            this->Style.GlassSurface = {};
            return static_cast<Derived&>(*this);
        }
        Derived& RenderBackground(UI::ElementRenderFn fn) requires ((Caps & OptionCap::Surface) != 0) { this->Style.RenderBackground = fn; return static_cast<Derived&>(*this); }
        Derived& RenderForeground(UI::ElementRenderFn fn) requires ((Caps & OptionCap::Surface) != 0) { this->Style.RenderForeground = fn; return static_cast<Derived&>(*this); }

        Derived& FlexDirection(UI::FlexDirection d) requires ((Caps & OptionCap::Direction) != 0) { this->Layout.Direction = d; return static_cast<Derived&>(*this); }
        Derived& Row() requires ((Caps & OptionCap::Direction) != 0) { this->Layout.Direction = UI::FlexDirection::Row; return static_cast<Derived&>(*this); }
        Derived& Column() requires ((Caps & OptionCap::Direction) != 0) { this->Layout.Direction = UI::FlexDirection::Column; return static_cast<Derived&>(*this); }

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
        Derived& ScrollChaining(bool v) requires ((Caps & OptionCap::Arrange) != 0) { this->Behavior.ScrollChaining = v; return static_cast<Derived&>(*this); }

        Derived& FontColor(Color c) requires ((Caps & (OptionCap::Glyph | OptionCap::InheritedText)) != 0) { this->Text.FontColor = c; return static_cast<Derived&>(*this); }
        Derived& FontSize(u16 s) requires ((Caps & (OptionCap::Glyph | OptionCap::InheritedText)) != 0) { this->Text.FontSize = s; return static_cast<Derived&>(*this); }
        Derived& FontFamily(Font::Family f) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { this->Text.FontFamily = f; return static_cast<Derived&>(*this); }
        Derived& FontWeight(Renderer::FontWeight w) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { this->Text.FontWeight = Renderer::SanitizeFontWeight(w); return static_cast<Derived&>(*this); }
        Derived& FontWeight(u16 w) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { this->Text.FontWeight = Renderer::SanitizeFontWeight((Renderer::FontWeight)w); return static_cast<Derived&>(*this); }
        Derived& FontStyle(u8 flags) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0)
        {
            if (flags & Renderer::FontStyle_Bold) this->Text.FontWeight = Renderer::FontWeight::Bold;
            if (flags == Renderer::FontStyle_None)
            {
                this->Text.FontStyle = Renderer::FontStyle_None;
                this->Text.ExtMask |= ElementText::Ext_FontStyle;
                if (this->Text.FontWeight == Renderer::FontWeight::Default) this->Text.FontWeight = Renderer::FontWeight::Regular;
            }
            else if (flags & Renderer::FontStyle_Italic)
            {
                this->Text.FontStyle = Renderer::FontStyle_Italic;
                this->Text.ExtMask |= ElementText::Ext_FontStyle;
            }
            return static_cast<Derived&>(*this);
        }
        Derived& TextDecorations(u8 flags) requires ((Caps & OptionCap::Face) != 0)
        {
            this->Text.Decorations = flags;
            this->Text.ExtMask |= ElementText::Ext_Decorations;
            return static_cast<Derived&>(*this);
        }
        Derived& Bold(bool v = true) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { this->Text.FontWeight = v ? Renderer::FontWeight::Bold : Renderer::FontWeight::Regular; return static_cast<Derived&>(*this); }
        Derived& Italic(bool v = true) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { return SetMaskFlag(this->Text.FontStyle, ElementText::Ext_FontStyle, Renderer::FontStyle_Italic, v); }
        Derived& Underline(bool v = true) requires ((Caps & OptionCap::Face) != 0) { return SetMaskFlag(this->Text.Decorations, ElementText::Ext_Decorations, Renderer::TextDecoration_Underline, v); }
        Derived& DoubleUnderline(bool v = true) requires ((Caps & OptionCap::Face) != 0) { return SetMaskFlag(this->Text.Decorations, ElementText::Ext_Decorations, Renderer::TextDecoration_DoubleUnderline, v); }
        Derived& WavyUnderline(bool v = true) requires ((Caps & OptionCap::Face) != 0) { return SetMaskFlag(this->Text.Decorations, ElementText::Ext_Decorations, Renderer::TextDecoration_WavyUnderline, v); }
        Derived& DashedUnderline(bool v = true) requires ((Caps & OptionCap::Face) != 0) { return SetMaskFlag(this->Text.Decorations, ElementText::Ext_Decorations, Renderer::TextDecoration_DashedUnderline, v); }
        Derived& Strikethrough(bool v = true) requires ((Caps & OptionCap::Face) != 0) { return SetMaskFlag(this->Text.Decorations, ElementText::Ext_Decorations, Renderer::TextDecoration_Strikethrough, v); }
        Derived& DecorationColor(Color c) requires ((Caps & OptionCap::Face) != 0) { this->Text.DecorationColor = c; this->Text.ExtMask |= ElementText::Ext_DecorationColor; return static_cast<Derived&>(*this); }
        Derived& DecorationThickness(f32 px) requires ((Caps & OptionCap::Face) != 0)
        {
            const f32 sanitized = Renderer::SanitizeDecorationThickness(px);
            this->Text.DecorationThickness = sanitized;
            if (sanitized > 0.0f) this->Text.ExtMask |= ElementText::Ext_DecorationThickness;
            else this->Text.ExtMask &= (u8)~ElementText::Ext_DecorationThickness;
            return static_cast<Derived&>(*this);
        }
        Derived& LetterSpacing(f32 px) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { this->Text.LetterSpacing = Renderer::SanitizeLetterSpacing(px); this->Text.ExtMask |= ElementText::Ext_LetterSpacing; return static_cast<Derived&>(*this); }
        Derived& FontFeatures(u8 flags) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { this->Text.FontFeatures = Renderer::SanitizeFontFeatures(flags); this->Text.FontFeaturesMask = 0xFF; return static_cast<Derived&>(*this); }
        Derived& TabularNums(bool v = true) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { return SetFeature(Renderer::FontFeature_TabularNums, v); }
        Derived& OldstyleNums(bool v = true) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { return SetFeature(Renderer::FontFeature_OldstyleNums, v); }
        Derived& SmallCaps(bool v = true) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { return SetFeature(Renderer::FontFeature_SmallCaps, v); }
        Derived& Ligatures(bool v = true) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { return SetFeature(Renderer::FontFeature_DisableLigatures, !v); }
        Derived& DiscretionaryLigatures(bool v = true) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { return SetFeature(Renderer::FontFeature_DiscretionaryLigatures, v); }
        Derived& SlashedZero(bool v = true) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { return SetFeature(Renderer::FontFeature_SlashedZero, v); }
        Derived& TabWidth(u8 spaces) requires ((Caps & (OptionCap::Face | OptionCap::InheritedText)) != 0) { this->Text.TabWidth = Renderer::SanitizeTabSpaces(spaces); this->Text.ExtMask |= ElementText::Ext_TabWidth; return static_cast<Derived&>(*this); }
        Derived& TextOverflow(Renderer::TextOverflow o) requires ((Caps & OptionCap::Paragraph) != 0) { this->Text.Overflow = o; return static_cast<Derived&>(*this); }
        Derived& TextAlign(Renderer::TextAlign a) requires ((Caps & (OptionCap::Paragraph | OptionCap::InheritedText)) != 0) { this->Text.Alignment = a; return static_cast<Derived&>(*this); }
        Derived& TextWrap(UI::TextWrap v) requires ((Caps & (OptionCap::Paragraph | OptionCap::InheritedText)) != 0) { this->Text.Wrapping = v; return static_cast<Derived&>(*this); }
        Derived& MaxLines(u32 lines) requires ((Caps & OptionCap::Paragraph) != 0)
        {
            this->Text.MaxLines = lines;
            if (lines > 0) this->Text.ExtMask |= ElementText::Ext_MaxLines;
            else this->Text.ExtMask &= (u8)~ElementText::Ext_MaxLines;
            return static_cast<Derived&>(*this);
        }
        Derived& LineHeight(f32 multiplier) requires ((Caps & (OptionCap::Paragraph | OptionCap::InheritedText | OptionCap::LineHeight)) != 0) { this->Text.LineHeight = UI::LineHeight::Multiplier(multiplier); this->Text.ExtMask |= ElementText::Ext_LineHeight; return static_cast<Derived&>(*this); }
        Derived& LineHeightPixels(f32 px) requires ((Caps & (OptionCap::Paragraph | OptionCap::InheritedText | OptionCap::LineHeight)) != 0) { this->Text.LineHeight = UI::LineHeight::Pixels(px); this->Text.ExtMask |= ElementText::Ext_LineHeight; return static_cast<Derived&>(*this); }
        Derived& LineHeight(UI::LineHeight lh) requires ((Caps & (OptionCap::Paragraph | OptionCap::InheritedText | OptionCap::LineHeight)) != 0) { this->Text.LineHeight = lh; this->Text.ExtMask |= ElementText::Ext_LineHeight; return static_cast<Derived&>(*this); }

        Derived& Hoverable(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.Hoverable = v; return static_cast<Derived&>(*this); }
        Derived& Clickable(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.MouseClickable = v; return static_cast<Derived&>(*this); }
        Derived& Draggable(DragMode mode) requires ((Caps & OptionCap::Interaction) != 0)
        {
            this->Behavior.Draggable = mode != DragMode::None;
            this->Behavior.DragThreshold = mode == DragMode::Threshold;
            return static_cast<Derived&>(*this);
        }
        Derived& Draggable(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { return Draggable(v ? DragMode::Immediate : DragMode::None); }
        Derived& Droppable(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.DropKinds = v ? ::Input::DropKind::All : 0u; return static_cast<Derived&>(*this); }
        Derived& Droppable(u32 kinds) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.DropKinds = kinds & ::Input::DropKind::All; return static_cast<Derived&>(*this); }
        Derived& KeyboardFocusable(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.KeyboardFocusable = v; return static_cast<Derived&>(*this); }
        Derived& KeyboardActivatable(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.KeyboardActivatable = v; if (v) this->Behavior.KeyboardFocusable = true; return static_cast<Derived&>(*this); }
        Derived& AcceptsText(bool v = true) requires ((Caps & OptionCap::Interaction) != 0) { this->Behavior.AcceptsText = v; return static_cast<Derived&>(*this); }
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

        Derived& Size(UI::ComponentSize s) requires ((Caps & OptionCap::Size) != 0) { this->_Size = s; return static_cast<Derived&>(*this); }
        Derived& Small() requires ((Caps & OptionCap::Size) != 0) { this->_Size = UI::ComponentSize::Small; return static_cast<Derived&>(*this); }
        Derived& Large() requires ((Caps & OptionCap::Size) != 0) { this->_Size = UI::ComponentSize::Large; return static_cast<Derived&>(*this); }

      private:
        Derived& SetMaskFlag(u8& field, u8 extBit, u8 bit, bool on)
        {
            const u8 f = (this->Text.ExtMask & extBit) ? field : (u8)0;
            field = on ? (u8)(f | bit) : (u8)(f & (u8)~bit);
            this->Text.ExtMask |= extBit;
            return static_cast<Derived&>(*this);
        }
        Derived& SetFeature(u8 bit, bool on)
        {
            this->Text.FontFeaturesMask |= bit;
            this->Text.FontFeatures = on ? (u8)(this->Text.FontFeatures | bit) : (u8)(this->Text.FontFeatures & (u8)~bit);
            return static_cast<Derived&>(*this);
        }
    };

    struct ElementOptions : OptionsBase<ElementOptions, OptionCap::Element>
    {
        ElementOptions() = default;
        ElementOptions(const ElementOptionsData& data) : OptionsBase(data) {}
    };
    static_assert(sizeof(ElementOptions) == sizeof(ElementOptionsData), "OptionsBase must add zero size overhead");

    struct TextOptions : OptionsBase<TextOptions, OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Text | OptionCap::Interaction>
    {
        u8 _Selectable : 1 = false;

        TextOptions() = default;
        explicit TextOptions(const ElementOptionsData& options) : OptionsBase(options) {}
        TextOptions& Selectable(bool v = true)
        {
            _Selectable = v;
            return *this;
        }
        static TextOptions Of(const ElementOptionsData& owner)
        {
            TextOptions options;
            options.Text = owner.Text;
            options.Text.Wrapping = owner.Text.Wrapping.Or(TextWrap::NoWrap);
            return options;
        }
    };

    void DefaultRenderBackground(Element* element);
    void DefaultRenderForeground(Element* element);
    void DrawFocusRing(Physical::Rect rect, Physical::Corners radius, f32 t, i32 offset = 0);
    Physical::Corners InnerClipRadii(const Element* element);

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
    Json::Value CaptureLength(f64 pixels);
    Json::Value CaptureColor(SArena* arena, Color color);
    Json::Value CaptureIcon(SArena* arena, const Icons::Icon& icon);
    struct FrameSnapshot
    {
        u32 Frame = 0;
        Json::Value Root = {};
        Json::Value ElementDefaults = {};
        Json::Value DataDefaults = {};
    };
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

    const Element* GetRootElement();
    const Element* FindChild(const Element* parent, const SChar* id);
    void BeginParent(Element* element);
    void EndParent();
    Element* GetCurrentParent();

    void BeginFloatingLayer(Layer layer);
    void EndFloatingLayer();

    bool SetKeyboardFocus(ElementID id);
    void ClearKeyboardFocus();
    KeyboardFocusInfo GetKeyboardFocus();
    KeyboardFocusInfo GetLogicalFocus();

    void PushFocusScope(ElementID scopeID, FocusScopeOptions options = {});
    void PopFocusScope(ElementID scopeID);
    bool IsFocusScopeActive(ElementID scopeID);
    bool WasFocusScopeCancelled(ElementID scopeID);
    bool IsInActiveFocusScope(const Element* element);

    struct InheritedStyle
    {
        Opt<ComponentSize> Size;
        ElementText Text;
        bool HasText = false;
    };
    inline bool IsComponentPart(const SChar* id) { return id && id[0] == u'_' && id[1] == u'_'; }
    void PushInheritedStyle(const InheritedStyle& style);
    void PopInheritedStyle();
    const InheritedStyle& GetInheritedStyle();

    bool NextEvent(Event** evt);
    void ConsumeEvent(Event* evt);
    bool CancelPressed();

    Physical::Point GetMousePosition();
    Physical::Point GetMousePositionInScrollSpace(const Element* element);
    ElementID GetHotID();
    ElementID GetActiveID(::Input::PointerButton button = ::Input::PointerButton::Left);

    bool IsMouseButtonDown(::Input::PointerButton button = ::Input::PointerButton::Left);
    bool IsKeyboardModality();

    enum class ScrollAlignment : u8 { Nearest, Start, Center, End };

    void ScrollTo(ElementID ID, Physical::Offset target);
    bool ScrollIntoView(ElementID ID, ElementID outermost = {});
    void ReportScrollEnds(Element* element, bool atTop, bool atBottom, bool atLeft, bool atRight);
    f32 ScrollPixelsFromDelta(f32 delta, ::Input::ScrollUnit unit);

    namespace Internal
    {
        struct KeyReader
        {
            const Element* Target = nullptr;
            Event* First = nullptr;
            Event* Last = nullptr;
            Event* DeclinedSpace = nullptr;
            bool Hot = false;
            bool AcceptsText = false;
            bool TabCaptured = false;
        };

        KeyReader ReadKeys(const Element* element);
        bool NextKey(KeyReader* reader, KeyboardOp* op);
        void TakeKey(KeyReader* reader, const KeyboardOp& op);
        Element* FocusedElement(const ElementResult& result);
    }

    template <typename Fn>
    inline bool ConsumeKeys(const Element* element, Fn&& onKey)
    {
        bool consumed = false;
        KeyboardOp op = {};
        for (Internal::KeyReader reader = Internal::ReadKeys(element); Internal::NextKey(&reader, &op);)
        {
            if (!onKey(op)) continue;
            Internal::TakeKey(&reader, op);
            consumed = true;
        }
        return consumed;
    }

    template <typename Fn>
    inline bool ConsumeKeys(const ElementResult& result, Fn&& onKey)
    {
        return ConsumeKeys(Internal::FocusedElement(result), onKey);
    }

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
        Physical::Point Position = {};
        DragSample* Next = nullptr;
    };

    struct DragState
    {
        ElementID DragID = {};
        f32 DragStartValue = 0.0f;
        ElementID SourceID = {};
        Physical::Point PressPosition = {};
        Physical::Point Position = {};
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
        Physical::Point Position = {};
        ::Input::DropSummary Summary = {};
        ElementID TargetID = {};
    };
    DropState GetDropState();
    const ::Input::DropPayload* GetDropPayload(ElementID id);

    struct TextSpan
    {
        u32 Start = 0;
        u32 Length = 0;
        Opt<Color> TextColor = {};
        Opt<Color> BackgroundColor = {};
        Opt<Color> DecorationColor = {};
        f32 DecorationThickness = 0.0f;
        Opt<u8> FontStyle = {};
        Opt<Renderer::FontWeight> FontWeight = {};
        Opt<u8> FontFeatures = {};
        Opt<f32> LetterSpacing = {};
        Opt<u8> Decorations = {};
        Font::Family FontFamily = {};
        u16 FontSize = 0;
        u16 CornerRadius = 0;
        u16 HorizontalPadding = 0;
        Opt<u32> LinkId = {};
    };

    enum class TextWhitespaceMode : u8
    {
        None,
        Selection,
        Boundary,
        Trailing,
        All,
    };

    struct TextLineGap
    {
        u32 BeforeLine = 0;
        u32 Rows = 0;
        Opt<Color> Fill = {};
    };

    struct TextHighlight
    {
        u32 Start = 0;
        u32 Length = 0;
        Opt<Color> TextColor = {};
        Opt<Color> BackgroundColor = {};
        Opt<u8> Decorations = {};
        Opt<Color> DecorationColor = {};
        f32 DecorationThickness = 0.0f;
        u16 CornerRadius = 0;
        u16 HorizontalPadding = 0;
    };

    struct TextEditDelta
    {
        u64 Revision = 0;
        u32 StartOffset = 0;
        u32 OldLength = 0;
        u32 NewLength = 0;
        u32 StartLine = 0;
        u32 OldLineCount = 0;
        u32 NewLineCount = 0;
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
    Logical::Size GetWindowSize();
    Physical::Size GetWindowPixels();
    f32 GetScale();
    template <typename T> auto ToPhysical(T logical) { return ToPhysical(logical, GetScale()); }
    template <typename T> auto ToLogical(T physical) { return ToLogical(physical, GetScale()); }
    Layer GetCurrentFloatingLayer();
    u32 GetCurrentFrame();

    f32 GetAnimationRate();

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
