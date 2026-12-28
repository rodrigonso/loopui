#include "loopui/pch.h"
#include "loopui/ui/ui_internal.h"
#include <initializer_list>

namespace UI
{
    namespace
    {
        using Internal::g_Context;
        using Internal::HitRect;
        using Internal::WindowRect;

        f64 LogicalUnits(f64 pixels)
        {
            return round(pixels / GetScale() * 1000.0) / 1000.0;
        }

        struct CaptureCtx
        {
            SArena* Arena;
            bool Defaults = false;

            void Set(Json::Value* o, const SChar* k, Json::Value v) const { Json::ObjectSet(Arena, o, k, v); }

            Json::Value ID(ElementID id) const
            {
                if (!id.IsValid()) return Json::MakeNull();
                SChar text[19];
                SStr_Format(text, S("0x%016llx"), (unsigned long long)id.Value);
                return Json::MakeString(Arena, text);
            }

            Json::Value Rect(Physical::Rect r) const
            {
                Json::Value o = Json::MakeObject(Arena, 4);
                Set(&o, S("x"), CaptureLength(r.Left));
                Set(&o, S("y"), CaptureLength(r.Top));
                Set(&o, S("width"), CaptureLength(r.Right - r.Left));
                Set(&o, S("height"), CaptureLength(r.Bottom - r.Top));
                return o;
            }

            template <u32 N> void Name(Json::Value* o, const SChar* k, const SChar* const (&names)[N], u32 v) const
            {
                if (Defaults) v = 0;
                else if (!v) return;
                Set(o, k, Json::MakeString(Arena, v < N ? names[v] : S("unknown")));
            }

            void Flag(Json::Value* o, const SChar* k, bool v, bool fb = false) const
            {
                if (Defaults) v = fb;
                else if (v == fb) return;
                Set(o, k, Json::MakeBool(v));
            }

            void Num(Json::Value* o, const SChar* k, f64 v, f64 fb = 0) const
            {
                if (Defaults) v = fb;
                else if (v == fb) return;
                Set(o, k, Json::MakeNumber(v));
            }

            void Col(Json::Value* o, const SChar* k, Color c) const
            {
                if (Defaults) c = {};
                else if (!c.A) return;
                Set(o, k, CaptureColor(Arena, c));
            }

            void SizeField(Json::Value* o, const SChar* k, Size s, bool autoDefault = false) const
            {
                if (Defaults) { Set(o, k, autoDefault ? Json::MakeString(Arena, S("fit")) : Json::MakeNumber(0)); return; }
                Json::Value v;
                if (s.Kind == SizeKind::Fit) { if (autoDefault) return; v = Json::MakeString(Arena, S("fit")); }
                else if (s.Kind == SizeKind::Fill) v = Json::MakeString(Arena, S("fill"));
                else if (s.Kind == SizeKind::Percent) { SChar t[8]; SStr_Format(t, S("%u%%"), (u32)s.Value); v = Json::MakeString(Arena, t); }
                else { if (!autoDefault && !s.Value) return; v = CaptureLength(s.Value); }
                Set(o, k, v);
            }

            template <typename T> void FourSides(Json::Value* o, const SChar* k, const T (&vals)[4], T autoVal, T zeroVal) const
            {
                auto encode = [&](T v) { return v == autoVal ? Json::MakeString(Arena, S("auto")) : CaptureLength(v); };
                if (Defaults) { Set(o, k, encode(zeroVal)); return; }
                if (vals[0] == zeroVal && vals[1] == zeroVal && vals[2] == zeroVal && vals[3] == zeroVal) return;
                if (vals[0] == vals[1] && vals[1] == vals[2] && vals[2] == vals[3]) { Set(o, k, encode(vals[0])); return; }
                Json::Value sides = Json::MakeArray(Arena, 4);
                for (T s : vals) Json::ArrayPush(Arena, &sides, encode(s));
                Set(o, k, sides);
            }

            Json::Value Transform(Physical::Transform t) const
            {
                Json::Value r = Json::MakeObject(Arena, 4);
                Num(&r, S("translateX"), LogicalUnits(t.TranslateX)); Num(&r, S("translateY"), LogicalUnits(t.TranslateY));
                Num(&r, S("scaleX"), t.ScaleX, 1);      Num(&r, S("scaleY"), t.ScaleY, 1);
                return r;
            }

            Json::Value Layout(const LayoutSpec& s) const
            {
                Json::Value l = Json::MakeObject(Arena, 8);
                struct SizeEntry { const SChar* K; Size V; bool AutoDefault; };
                for (const SizeEntry& e : { SizeEntry{ S("width"), s.Width, false }, { S("height"), s.Height, false },
                         { S("minWidth"), s.MinWidth, true }, { S("maxWidth"), s.MaxWidth, false }, { S("minHeight"), s.MinHeight, true }, { S("maxHeight"), s.MaxHeight, false } })
                    SizeField(&l, e.K, e.V, e.AutoDefault);
                struct EdgeEntry { const SChar* K; Physical::Edges V; };
                for (const EdgeEntry& e : { EdgeEntry{ S("margin"), s.Margin }, { S("padding"), s.Padding }, { S("border"), s.Border } })
                {
                    const u16 v[4] = { e.V.Top, e.V.Right, e.V.Bottom, e.V.Left };
                    FourSides<u16>(&l, e.K, v, EdgeAuto, 0);
                }
                const i32 iv[4] = { s.Inset.Top, s.Inset.Right, s.Inset.Bottom, s.Inset.Left };
                FourSides<i32>(&l, S("inset"), iv, InsetAuto, InsetAuto);
                const bool row = s.Direction == FlexDirection::Row;
                Num(&l, S("rowGap"), LogicalUnits(row ? s.CrossGap : s.Gap));
                Num(&l, S("columnGap"), LogicalUnits(row ? s.Gap : s.CrossGap));
                Num(&l, S("flexGrow"), s.FlexGrow);
                Num(&l, S("flexShrink"), s.FlexShrink, 1);
                constexpr const SChar* dirs[] = { S("column"), S("row"), S("columnReverse"), S("rowReverse") };
                constexpr const SChar* just[] = { S("start"), S("end"), S("center"), S("spaceBetween"), S("spaceAround"), S("spaceEvenly") };
                constexpr const SChar* items[] = { S("start"), S("end"), S("center"), S("stretch"), S("baseline") };
                constexpr const SChar* self[] = { S("auto"), S("start"), S("end"), S("center"), S("stretch"), S("baseline") };
                constexpr const SChar* content[] = { S("stretch"), S("start"), S("end"), S("center"), S("spaceBetween"), S("spaceAround"), S("spaceEvenly") };
                constexpr const SChar* ovf[] = { S("visible"), S("auto"), S("hidden"), S("scroll") };
                constexpr const SChar* pos[] = { S("relative"), S("absolute") };
                constexpr const SChar* wraps[] = { S("nowrap"), S("wrap") };
                Name(&l, S("flexDirection"), dirs, (u32)s.Direction + (s.Reverse ? 2u : 0u));
                Name(&l, S("justifyContent"), just, (u32)s.JustifyContent);
                Name(&l, S("alignItems"), items, (u32)s.AlignItems);
                Name(&l, S("alignSelf"), self, (u32)s.AlignSelf);
                Name(&l, S("alignContent"), content, (u32)s.AlignContent);
                Name(&l, S("overflow"), ovf, (u32)s.Overflow);
                Name(&l, S("position"), pos, (u32)s.Position);
                Name(&l, S("flexWrap"), wraps, s.Wrap ? 1u : 0u);
                Flag(&l, S("ignoresParentScroll"), s.IgnoresParentScroll);
                Flag(&l, S("clipChildren"), s.ClipChildren);
                return l;
            }

            Json::Value Style(const ElementStyle& s, Physical::Rect rect) const
            {
                Json::Value r = Json::MakeObject(Arena, 6);
                Col(&r, S("backgroundColor"), s.BackgroundColor);
                Col(&r, S("borderColor"), s.BorderColor);
                const Physical::Corners& rad = s.BorderRadius;
                if (Defaults || (rad.TopLeft == rad.TopRight && rad.TopRight == rad.BottomRight && rad.BottomRight == rad.BottomLeft))
                    Num(&r, S("borderRadius"), LogicalUnits(rad.TopLeft));
                else
                {
                    Json::Value c = Json::MakeArray(Arena, 4);
                    for (u16 v : { rad.TopLeft, rad.TopRight, rad.BottomRight, rad.BottomLeft }) Json::ArrayPush(Arena, &c, CaptureLength(v));
                    Set(&r, S("borderRadius"), c);
                }
                Num(&r, S("opacity"), s.Opacity, 1);
                constexpr const SChar* layers[] = { S("normal"), S("raised"), S("overlay"), S("drag"), S("chrome"), S("popup"), S("modal"), S("debug") };
                constexpr const SChar* cursors[] = { S("arrow"), S("iBeam"), S("hand"), S("sizeNS"), S("sizeWE"), S("sizeNWSE"), S("sizeNESW"), S("sizeAll"), S("wait"), S("notAllowed") };
                static_assert(LoopUI::ArrayCount(layers) == (u32)Layer::Count && LoopUI::ArrayCount(cursors) == (u32)Cursor::Count);
                Name(&r, S("layer"), layers, (u32)s.Layer);
                Name(&r, S("cursor"), cursors, (u32)s.Cursor);
                Flag(&r, S("backdropShader"), s.Backdrop != 0);
                if (s.HasShadow || Defaults)
                {
                    const auto encodeShadow = [&](const Renderer::ShadowStyle& layer)
                    {
                        Json::Value sh = Json::MakeObject(Arena, 6);
                        Set(&sh, S("color"), CaptureColor(Arena, Defaults ? Color{} : layer.ShadowColor));
                        Num(&sh, S("blurRadius"), layer.BlurRadius);
                        Num(&sh, S("offsetX"), layer.OffsetX);
                        Num(&sh, S("offsetY"), layer.OffsetY);
                        Num(&sh, S("spread"), layer.Spread);
                        return sh;
                    };
                    const auto shadow = Internal::EffectiveShadow(s, rect);
                    Json::Value sh = encodeShadow(shadow.Key);
                    if (!Defaults && shadow.Ambient.ShadowColor.A > 0) Set(&sh, S("ambient"), encodeShadow(shadow.Ambient));
                    Set(&r, S("boxShadow"), sh);
                }
                return r;
            }

            Json::Value Behavior(const ElementBehavior& b) const
            {
                Json::Value f = Json::MakeObject(Arena, 4);
                struct FlagEntry { const SChar* K; u32 V; };
                for (const FlagEntry& e : { FlagEntry{ S("disabled"), b.Disabled }, { S("selected"), b.Selected },
                         { S("clickable"), b.MouseClickable }, { S("hoverable"), b.Hoverable }, { S("draggable"), b.Draggable },
                         { S("droppable"), b.Droppable }, { S("keyboardFocusable"), b.KeyboardFocusable },
                         { S("keyboardActivatable"), b.KeyboardActivatable }, { S("skipTabOrder"), b.SkipTabOrder },
                         { S("hideScrollbar"), b.HideScrollbar } })
                    Flag(&f, e.K, e.V != 0);
                Flag(&f, S("scrollChaining"), b.ScrollChaining, true);
                return f;
            }

            Json::Value State(const ElementState& st) const
            {
                constexpr const SChar* focusNames[] = { S("none"), S("hot"), S("active") };
                Json::Value r = Json::MakeObject(Arena, 3);
                Flag(&r, S("hot"), st.IsHot);
                Flag(&r, S("active"), st.IsActive);
                Flag(&r, S("dropTarget"), st.IsDropTarget);
                Name(&r, S("keyboardFocus"), focusNames, (u32)st.KeyboardFocus);
                return r;
            }

            Json::Value Scroll(const LayoutScroll& scroll, Physical::Size overflow) const
            {
                Json::Value sc = Json::MakeObject(Arena, 6);
                Set(&sc, S("x"), CaptureLength(scroll.PositionX));
                Set(&sc, S("y"), CaptureLength(scroll.PositionY));
                Set(&sc, S("overflowWidth"), CaptureLength(overflow.Width));
                Set(&sc, S("overflowHeight"), CaptureLength(overflow.Height));
                Num(&sc, S("targetX"), LogicalUnits(scroll.TargetX), LogicalUnits(scroll.PositionX));
                Num(&sc, S("targetY"), LogicalUnits(scroll.TargetY), LogicalUnits(scroll.PositionY));
                return sc;
            }
        };

        bool SameRect(Physical::Rect a, Physical::Rect b) { return a.Left == b.Left && a.Top == b.Top && a.Right == b.Right && a.Bottom == b.Bottom; }

        void StripDefaults(Json::Value* data, const Json::Value* defaults, const SChar* type)
        {
            if (!Json::IsObject(data)) return;
            u32 kept = 0;
            for (u32 i = 0; i < data->ObjectValue.Count; ++i)
            {
                Json::Member& m = data->ObjectValue.Members[i];
                const Json::Value* fb = Json::Get(defaults, m.Key);
                if (!fb)
                {
                    SChar msg[256];
                    SStr_Format(msg, S("%s data has a field, %s, that its default data lacks: CaptureData must write every field"), type, m.Key);
                    S_FAIL(msg);
                }
                if (Json::IsObject(&m.Value) && Json::IsObject(fb)) { StripDefaults(&m.Value, fb, type); if (!m.Value.ObjectValue.Count) continue; }
                else if (Json::Equal(&m.Value, fb)) continue;
                data->ObjectValue.Members[kept++] = m;
            }
            data->ObjectValue.Count = kept;
        }

        bool ClippedOnlyByScroll(const Element& el, Physical::Rect border, Physical::Rect viewport)
        {
            Physical::Rect visible = border;
            bool scrollClipped = false;
            for (const Element* cur = &el, *anc = VisualParentOf(&el); anc; cur = anc, anc = VisualParentOf(anc))
            {
                if (!anc->Internal.ClipChildren) continue;
                const Physical::Rect ap = WindowRect(anc, anc->Geometry.PaddingRect);
                const bool clipsX = visible.Left < ap.Left || visible.Right > ap.Right;
                const bool clipsY = visible.Top < ap.Top || visible.Bottom > ap.Bottom;
                if (!clipsX && !clipsY) continue;
                const bool canScroll = anc->Internal.Scrollable && !cur->Layout.IgnoresParentScroll;
                if (clipsX && !(canScroll && anc->Geometry.OverflowSize.Width > 0)) return false;
                if (clipsY && !(canScroll && anc->Geometry.OverflowSize.Height > 0)) return false;
                scrollClipped = true;
                visible = RectIntersection(visible, ap);
                if (visible.Right <= visible.Left || visible.Bottom <= visible.Top) return true;
            }
            return scrollClipped
                && visible.Left >= viewport.Left && visible.Right <= viewport.Right
                && visible.Top >= viewport.Top && visible.Bottom <= viewport.Bottom;
        }

        bool HasUnexpectedClip(const Element& el, Physical::Rect border, Physical::Rect hit, Physical::Rect viewport)
        {
            return !SameRect(hit, border) && !ClippedOnlyByScroll(el, border, viewport);
        }

        bool ChildrenOverflow(const Element& el)
        {
            const Physical::Rect box = el.Geometry.PaddingRect;
            for (const Element* c = FirstChildOf(&el); c; c = NextSiblingOf(c))
            {
                if (c->Layout.Position == Position::Absolute) continue;
                const Physical::Rect r = c->Geometry.BorderRect;
                if (r.Left < box.Left || r.Top < box.Top || r.Right > box.Right || r.Bottom > box.Bottom) return true;
            }
            return false;
        }

        struct CapturedElement { const Element* Source; u16 Depth; Json::Value Data; const Json::Value* Defaults; };

        const Json::Value* OwnName(const Json::Value& data)
        {
            for (const SChar* key : { S("label"), S("title"), S("text") })
                if (const Json::Value* v = Json::Get(&data, key); v && Json::IsString(v) && v->StringValue.Length) return v;
            return nullptr;
        }

        const Json::Value* OwnIcon(const Json::Value& data)
        {
            const Json::Value* v = Json::Get(&data, S("icon"));
            return v && Json::IsString(v) ? v : nullptr;
        }

        Json::Value AccessibleName(SArena* arena, const CapturedElement* cap, u32 count, u32 index)
        {
            const Element& el = *cap[index].Source;
            if (!el.Behavior.MouseClickable && !el.Behavior.KeyboardFocusable) return Json::MakeNull();
            if (const Json::Value* own = OwnName(cap[index].Data)) return *own;

            constexpr u32 c_maxName = 160;
            SChar* text = SArena_PushArrayRaw<SChar>(arena, c_maxName + 1);
            u32 len = 0;
            const Json::Value* icon = OwnIcon(cap[index].Data);
            for (u32 i = index + 1; i < count && cap[i].Depth > cap[index].Depth && len < c_maxName;)
            {
                const Element& child = *cap[i].Source;
                if (child.Behavior.MouseClickable || child.Behavior.KeyboardFocusable)
                {
                    const u16 depth = cap[i].Depth;
                    for (++i; i < count && cap[i].Depth > depth; ++i) {}
                    continue;
                }
                const Json::Value* part = OwnName(cap[i].Data);
                if (!part) { if (!icon) icon = OwnIcon(cap[i].Data); ++i; continue; }
                if (len) text[len++] = u' ';
                const u32 take = min(part->StringValue.Length, c_maxName - min(len, c_maxName));
                memcpy(text + len, part->StringValue.Chars, take * sizeof(SChar));
                len += take;
                const u16 depth = cap[i].Depth;
                for (++i; i < count && cap[i].Depth > depth; ++i) {}
            }
            if (!len) return icon ? *icon : Json::MakeNull();
            text[len] = 0;
            Json::Value r = {};
            r.Type = Json::Type::String;
            r.StringValue = { text, len };
            return r;
        }

        Json::Value CaptureElement(const CaptureCtx& w, const Element& el, Physical::Rect viewport, Json::Value data, Json::Value name,
            const Json::Value* dataDefaults)
        {
            SArena* arena = w.Arena;
            Json::Value r = Json::MakeObject(arena, 14);
            auto field = [&](const SChar* key, Json::Value v)
            {
                if (!Json::IsObject(&v) || v.ObjectValue.Count) Json::ObjectSet(arena, &r, key, v);
            };
            field(S("id"), Json::MakeString(arena, el.IDText));
            field(S("elementId"), w.ID(el.ID));
            field(S("type"), Json::MakeString(arena, el.Type->Name));
            if (Json::IsString(&name)) field(S("name"), name);
            const Element* parent = LogicalParentOf(&el);
            const Element* vp = VisualParentOf(&el);
            if (parent) field(S("parent"), w.ID(parent->ID));
            if (vp && vp != parent) field(S("visualParent"), w.ID(vp->ID));

            const Physical::Rect border = WindowRect(&el, el.Geometry.BorderRect);
            const Physical::Rect content = WindowRect(&el, el.Geometry.ContentRect);
            const Physical::Rect hit = RectIntersection(HitRect(&el), viewport);
            Json::Value geo = Json::MakeObject(arena, 4);
            Json::ObjectSet(arena, &geo, S("border"), w.Rect(border));
            if (!SameRect(content, border)) Json::ObjectSet(arena, &geo, S("content"), w.Rect(content));
            if (!SameRect(hit, border)) Json::ObjectSet(arena, &geo, S("hit"), w.Rect(hit));
            if (!el.VisualTransform.IsIdentity()) Json::ObjectSet(arena, &geo, S("transform"), w.Transform(el.VisualTransform));
            field(S("geometry"), geo);
            field(S("layout"), w.Layout(el.Layout));
            field(S("style"), w.Style(el.Style, el.Geometry.BorderRect));
            field(S("behavior"), w.Behavior(el.Behavior));
            field(S("state"), w.State(el.State));
            if (el.Internal.Scrollable)
                field(S("scroll"), w.Scroll(el.Scroll, el.Geometry.OverflowSize));

            Json::Value diag = Json::MakeArray(arena, 2);
            auto diagnose = [&](const SChar* code) { Json::ArrayPush(arena, &diag, Json::MakeString(arena, code)); };
            const bool emptyW = border.Right <= border.Left, emptyH = border.Bottom <= border.Top;
            const bool empty = emptyW || emptyH;
            const bool zeroW = el.Layout.Width.Kind == SizeKind::PhysicalPixels && el.Layout.Width.Value == 0 && el.Layout.FlexGrow == 0;
            const bool zeroH = el.Layout.Height.Kind == SizeKind::PhysicalPixels && el.Layout.Height.Value == 0 && el.Layout.FlexGrow == 0;
            const bool hasBorder = el.Layout.Border.Any();
            const bool spacer = el.Layout.FlexGrow > 0 && !el.Hierarchy.First && !el.Measure
                                && el.Style.RenderBackground == DefaultRenderBackground
                                && el.Style.RenderForeground == DefaultRenderForeground
                                && el.Style.BackgroundColor.A == 0
                                && !hasBorder && !el.Style.HasShadow && !el.Style.Backdrop
                                && !el.Behavior.MouseClickable && !el.Behavior.KeyboardFocusable;
            bool inherited = false;
            if (vp)
            {
                const Physical::Rect pb = WindowRect(vp, vp->Geometry.BorderRect);
                inherited = pb.Right <= pb.Left || pb.Bottom <= pb.Top
                    || HasUnexpectedClip(*vp, pb, RectIntersection(HitRect(vp), viewport), viewport);
            }
            if (!inherited)
            {
                if (empty && !spacer && !((!emptyW || zeroW) && (!emptyH || zeroH))) diagnose(S("zeroSize"));
                else if (!empty && HasUnexpectedClip(el, border, hit, viewport))
                    diagnose(hit.Right <= hit.Left ? S("clipped") : S("partiallyClipped"));
            }
            if (!empty && !el.Internal.Scrollable && ChildrenOverflow(el)) diagnose(S("overflow"));
            if (const Json::Value* trunc = Json::Get(&data, S("truncated")); trunc && Json::AsBool(trunc)) diagnose(S("truncated"));
            if (diag.ArrayValue.Count) field(S("diagnostics"), diag);

            StripDefaults(&data, dataDefaults, el.Type->Name);
            field(S("data"), data);
            return r;
        }
    }

    Json::Value CaptureString(SArena* arena, SString value)
    {
        const u32 len = value.Data ? SString_Length(value) : 0;
        SChar* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)len + 1);
        if (len) memcpy(copy, SString_Cstr(value), len * sizeof(SChar));
        copy[len] = 0;
        Json::Value r = {};
        r.Type = Json::Type::String;
        r.StringValue = { copy, len };
        return r;
    }

    Json::Value CaptureLength(f64 pixels)
    {
        return Json::MakeNumber(LogicalUnits(pixels));
    }

    Json::Value CaptureColor(SArena* arena, Color c)
    {
        SChar text[10];
        SStr_Format(text, S("#%02x%02x%02x%02x"), c.R, c.G, c.B, c.A);
        return Json::MakeString(arena, text);
    }

    Json::Value CaptureIcon(SArena* arena, const Icons::Icon& icon)
    {
        if (!icon) return Json::MakeNull();
        if (icon.Type == Icons::Icon::Kind::Image) return Json::MakeString(arena, S("image"));
        if (icon.Type == Icons::Icon::Kind::Glyph)
        {
            SChar code[16];
            SStr_Format(code, S("glyph:0x%x"), icon.Glyph.Codepoint);
            return Json::MakeString(arena, code);
        }
        const auto [catalog, value] = icon.Ref;
        if (catalog == Icons::SemanticCatalog)
            if (const SChar* name = Icons::GetName((Icons::Id)value)) return Json::MakeString(arena, name);
        SChar text[32];
        SStr_Format(text, S("catalog:%u:0x%x"), catalog, value);
        return Json::MakeString(arena, text);
    }

    FrameSnapshot CaptureFrame(SArena* destination)
    {
        S_FAIL_IF(!g_Context || !destination || destination == g_Context->FrameContext->Arena,
            S("Frame capture requires a separate destination arena"));
        S_FAIL_IF(SCurrentThreadId() != g_Context->OwnerThread || !g_Context->FrameDataActive || !g_Context->FrameComplete,
            S("Frame capture requires a completed UI frame, on the context's thread"));

        const CaptureCtx w = { destination, false };
        constexpr const SChar* c_focusNames[] = { S("none"), S("hot"), S("active") };
        FrameSnapshot snap = { g_Context->CurrentFrame, Json::MakeObject(destination, 12) };
        Json::ObjectSet(destination, &snap.Root, S("schemaVersion"), Json::MakeNumber(2));
        Json::ObjectSet(destination, &snap.Root, S("frame"), Json::MakeNumber(snap.Frame));
        Json::ObjectSet(destination, &snap.Root, S("width"), Json::MakeNumber(GetWindowSize().Width));
        Json::ObjectSet(destination, &snap.Root, S("height"), Json::MakeNumber(GetWindowSize().Height));
        Json::ObjectSet(destination, &snap.Root, S("scale"), Json::MakeNumber(GetScale()));
        Json::ObjectSet(destination, &snap.Root, S("coordinateSpace"), Json::MakeString(destination, S("logical")));
        Json::ObjectSet(destination, &snap.Root, S("hot"), w.ID(GetHotID()));
        Json::ObjectSet(destination, &snap.Root, S("active"), w.ID(GetActiveID(::Input::PointerButton::Left)));
        const KeyboardFocusInfo focus = GetKeyboardFocus();
        Json::ObjectSet(destination, &snap.Root, S("focus"), w.ID(focus.TargetID));
        Json::ObjectSet(destination, &snap.Root, S("focusState"), Json::MakeString(destination, c_focusNames[(u32)focus.State < 3 ? (u32)focus.State : 0]));

        Json::Value pointer = Json::MakeObject(destination, 6);
        Json::ObjectSet(destination, &pointer, S("x"), CaptureLength(g_Context->Input.Position.X));
        Json::ObjectSet(destination, &pointer, S("y"), CaptureLength(g_Context->Input.Position.Y));
        Json::Value buttons = Json::MakeObject(destination, 3);
        Json::ObjectSet(destination, &buttons, S("left"), Json::MakeBool(IsMouseButtonDown(::Input::PointerButton::Left)));
        Json::ObjectSet(destination, &buttons, S("middle"), Json::MakeBool(IsMouseButtonDown(::Input::PointerButton::Middle)));
        Json::ObjectSet(destination, &buttons, S("right"), Json::MakeBool(IsMouseButtonDown(::Input::PointerButton::Right)));
        Json::ObjectSet(destination, &pointer, S("buttons"), buttons);
        Json::ObjectSet(destination, &pointer, S("hover"), w.ID(g_Context->Input.HoverTarget ? g_Context->Input.HoverTarget->ID : ElementID{}));
        Json::ObjectSet(destination, &pointer, S("press"), w.ID(g_Context->Input.PressTargetID));
        Json::ObjectSet(destination, &pointer, S("scroll"), w.ID(g_Context->Input.ScrollTargetID));
        Json::ObjectSet(destination, &snap.Root, S("pointer"), pointer);

        Json::Value dropJson = Json::MakeNull();
        if (const auto& d = g_Context->Drop; d.Active)
        {
            dropJson = Json::MakeObject(destination, 8);
            Json::ObjectSet(destination, &dropJson, S("x"), CaptureLength(d.Position.X));
            Json::ObjectSet(destination, &dropJson, S("y"), CaptureLength(d.Position.Y));
            constexpr const SChar* c_kindNames[] = { S("files"), S("virtualFiles"), S("urls"), S("text"), S("html"), S("image") };
            static_assert(::Input::DropKind::Files == 1 && ::Input::DropKind::Image == 1 << 5);
            Json::Value kinds = Json::MakeArray(destination, 6);
            for (u32 i = 0; i < 6; ++i)
                if (d.Summary.Kinds & (1u << i)) Json::ArrayPush(destination, &kinds, Json::MakeString(destination, c_kindNames[i]));
            Json::ObjectSet(destination, &dropJson, S("kinds"), kinds);
            Json::ObjectSet(destination, &dropJson, S("fileCount"), Json::MakeNumber(d.Summary.FileCount));
            Json::ObjectSet(destination, &dropJson, S("virtualFileCount"), Json::MakeNumber(d.Summary.VirtualFileCount));
            Json::ObjectSet(destination, &dropJson, S("target"), w.ID(d.TargetID));
            Json::ObjectSet(destination, &dropJson, S("hit"), w.ID(d.HitID));
        }
        Json::ObjectSet(destination, &snap.Root, S("drop"), dropJson);

        const u32 cap = SSparseSet_Count(&g_Context->ElementPool);
        auto* captured = SArena_PushArrayRaw<CapturedElement>(destination, cap);
        auto* types = SArena_PushArrayRaw<const ElementType*>(destination, cap);
        auto* typeDefaults = SArena_PushArrayRaw<Json::Value>(destination, cap);
        u32 typeCount = 0, count = 0;
        TraversePreOrder(GetRootElement(), [&](const Element* el, u16 depth)
        {
            S_FAIL_IF(count >= cap, S("Frame capture found more elements than the pool holds"));
            Internal::ValidateElementData(*el, *el->Type);
            u32 t = 0;
            while (t < typeCount && types[t] != el->Type) ++t;
            if (t == typeCount)
            {
                void* initial = el->Type->DataSize > 0 ? SArena_AllocRaw(destination, el->Type->DataSize, el->Type->DataAlignment) : nullptr;
                if (initial) el->Type->Initialize(initial);
                types[typeCount] = el->Type;
                typeDefaults[typeCount++] = el->Type->Capture(initial, destination);
            }
            captured[count++] = { el, depth, el->Type->Capture(el->Data, destination), &typeDefaults[t] };
            return true;
        });

        const Physical::Rect viewport = { 0, 0, (i32)GetWindowPixels().Width, (i32)GetWindowPixels().Height };
        Json::Value elements = Json::MakeArray(destination, count);
        for (u32 i = 0; i < count; ++i)
            Json::ArrayPush(destination, &elements,
                CaptureElement(w, *captured[i].Source, viewport, captured[i].Data, AccessibleName(destination, captured, count, i), captured[i].Defaults));
        Json::ObjectSet(destination, &snap.Root, S("elements"), elements);

        const CaptureCtx d = { destination, true };
        Json::Value geoDef = Json::MakeObject(destination, 4);
        for (const SChar* k : { S("border"), S("content"), S("hit") }) Json::ObjectSet(destination, &geoDef, k, d.Rect({}));
        Json::ObjectSet(destination, &geoDef, S("transform"), d.Transform({}));
        Json::Value elDef = Json::MakeObject(destination, 15);
        for (const SChar* k : { S("id"), S("type") }) Json::ObjectSet(destination, &elDef, k, Json::MakeString(destination, S("")));
        for (const SChar* k : { S("elementId"), S("name"), S("parent"), S("visualParent") }) Json::ObjectSet(destination, &elDef, k, Json::MakeNull());
        Json::ObjectSet(destination, &elDef, S("geometry"), geoDef);
        Json::ObjectSet(destination, &elDef, S("layout"), d.Layout({}));
        Json::ObjectSet(destination, &elDef, S("style"), d.Style({}, {}));
        Json::ObjectSet(destination, &elDef, S("behavior"), d.Behavior({}));
        Json::ObjectSet(destination, &elDef, S("state"), d.State({}));
        Json::ObjectSet(destination, &elDef, S("scroll"), d.Scroll({}, {}));
        Json::ObjectSet(destination, &elDef, S("diagnostics"), Json::MakeArray(destination, 0));
        Json::ObjectSet(destination, &elDef, S("data"), Json::MakeObject(destination, 0));
        snap.ElementDefaults = elDef;

        snap.DataDefaults = Json::MakeObject(destination, typeCount);
        for (u32 i = 0; i < typeCount; ++i) Json::ObjectSet(destination, &snap.DataDefaults, types[i]->Name, typeDefaults[i]);
        return snap;
    }

    Internal::SnapshotField Internal::SnapshotData(const FrameSnapshot& snapshot, const Json::Value* element)
    {
        const auto* type = Json::Get(element, S("type"));
        return { Json::Get(element, S("data")), Json::Get(&snapshot.DataDefaults, Json::AsString(type, nullptr)) };
    }

    PropertyLookup FindProperty(const FrameSnapshot& snapshot, const Json::Value* element, const Json::Value* path)
    {
        struct PropertyAlias { const SChar* Section; const SChar* Key; const SChar* Target; };
        constexpr PropertyAlias c_aliases[] = {
            { nullptr, S("visualParent"), S("parent") },
            { S("geometry"), S("content"), S("border") },
            { S("geometry"), S("hit"), S("border") },
            { S("scroll"), S("targetX"), S("x") },
            { S("scroll"), S("targetY"), S("y") },
        };
        Internal::SnapshotField field = { element, &snapshot.ElementDefaults };
        const u32 count = path && Json::IsArray(path) ? path->ArrayValue.Count : 0;
        for (u32 i = 0; i < count; ++i)
        {
            const SChar* key = Json::AsString(&path->ArrayValue.Items[i]);
            auto child = i == 0 && !SStr_Compare(key, S("data")) ? Internal::SnapshotData(snapshot, element) : field.Child(key);
            for (const PropertyAlias& a : c_aliases)
            {
                if (child.Actual || i > 1 || SStr_Compare(a.Key, key)) continue;
                if (i == 0 ? !a.Section : a.Section && !SStr_Compare(a.Section, Json::AsString(&path->ArrayValue.Items[0])))
                    child.Actual = Json::Get(field.Actual, a.Target);
            }
            if (!child.Value()) return { nullptr, field.Default, i };
            field = child;
        }
        return { field.Value(), field.Default, count };
    }
}
