#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"
#include <cmath>

namespace Harness::Cli::GalleryApp
{
    namespace
    {
        namespace Animation = UI::Animation;
        using Animation::Easing::SmoothStep;
        using Animation::Kind::Decorative;
        using Activity = Host::AutomationActivity;
        using Kind = Host::AutomationActionKind;
        using Permission = Host::AutomationPermissionMode;

        constexpr u64 c_actionDurationUs = 1200000;
        constexpr u64 c_keyPopUs = 55000;
        constexpr f32 c_fadeMs = 150.0f;
        constexpr f32 c_labelMs = 110.0f;
        constexpr SChar c_prompt[] = S("Use the LoopUI CLI to attach to the running LoopUI Gallery. "
            "Explore the components, interact with the controls, and demonstrate what you can do. Detach when finished.");

        struct Preferences
        {
            Permission PermissionMode = Permission::AppPrompt;
            u32 DelayMs = 0;
            i32 Size = 1;
            bool Animate = true;
            bool Ripple = true;
            bool ShowStatus = true;
            bool ShowAction = true;
        };

        struct ActionFeedback
        {
            SChar Text[96] = {};
            Input::KeyChord Chord = {};
            u64 StartedUs = 0;

            bool Visible() const { return Text[0] != 0; }

            void Update(u64 now, bool enabled)
            {
                if (!Visible()) return;
                if (!StartedUs) StartedUs = now;
                const u64 expires = StartedUs + c_actionDurationUs;
                if (!enabled || now >= expires) *this = {};
                else UI::RequestFrameAfter(expires - now);
            }
        };

        struct CursorStyle
        {
            f32 Opacity;
            const SChar* Status;
            bool Frozen = false;
        };

        CursorStyle StyleFor(Activity activity)
        {
            switch (activity)
            {
            case Activity::Idle: return { 0.8f, S("Idle") };
            case Activity::Acting: return { 1.0f, S("Acting") };
            case Activity::Yielding: return { 0.4f, S("You\u2019re in control"), true };
            case Activity::Observing: return { 0.65f, S("Awaiting inspection"), true };
            }
        }

        struct Feedback
        {
            ActionFeedback Action = {};
            CursorStyle Style = {};
            Animation::Float Presence = { .Kind = Decorative };
            Animation::Float Opacity = { .Kind = Decorative };
            Animation::Float X = { .Kind = Decorative };
            Animation::Float Y = { .Kind = Decorative };
            Animation::Float LabelWidth = { .Kind = Decorative };
            SChar Status[96] = {};
            u64 StatusChangedUs = 0;
            u64 PressUs = 0;
            bool Down = false;
            bool PendingPress = false;

            f32 UpdateLabel(UI::Element& label, bool animate, u16 maxWidth)
            {
                const SChar* status = Action.Visible() ? Action.Text : Style.Status;
                if (SStr_Compare(Status, status) != 0)
                {
                    SStr_Copy(Status, status);
                    StatusChangedUs = UI::GetFrameTimeUs();
                }
                const u32 contentWidth = label.Geometry.MaxContentSize.Width;
                if (animate && contentWidth)
                {
                    const auto& padding = label.Layout.Padding;
                    const u32 target = min((u32)maxWidth, contentWidth + padding.Left + padding.Right);
                    label.Layout.Width = UI::SizePhysical((u32)roundf(Animation::To(&LabelWidth, (f32)target, c_labelMs)));
                }
                else LabelWidth = { .Kind = Decorative };

                return animate ? 0.3f + 0.7f * Animation::Progress(StatusChangedUs, c_labelMs, Decorative) : 1.0f;
            }
        };

        struct State
        {
            GalleryHost* Host = nullptr;
            UI::Modal::State* PermissionDialog = nullptr;
            UI::Accordion::State* RequestDetails = nullptr;
            u64 RequestId = 0;
            Preferences Settings = {};
            Feedback Live = {};
        };
        State* g = nullptr;

        void Initialize(SArena* arena, GalleryHost* host)
        {
            g = SArena_Push<State>(arena);
            g->Host = host;
            g->PermissionDialog = UI::Modal::MakeState();
            g->RequestDetails = UI::Accordion::MakeState();
            Host::SetAutomationPermissionMode(g->Settings.PermissionMode);
        }

        void Shutdown()
        {
            UI::Accordion::ReleaseState(g->RequestDetails);
            UI::Modal::ReleaseState(g->PermissionDialog);
        }

        void Toggle(const SChar* id, bool& value, const SChar* label)
        {
            if (UI::Toggle::Build(id, value, Label(label)).Toggled) value = !value;
        }

        void BuildPrompt()
        {
            UI::BeginContainer(S("prompt_header"), RowOptions().JustifyContent(UI::JustifyContent::SpaceBetween));
            SectionLabel(S("prompt_title"), S("AGENT PROMPT"));
            if (UI::Button::Build(S("copy_prompt"), Label(S("Copy prompt")),
                    UI::Button::Options{}.Small().Leading(UI::Button::Affix{}.Icon(UI::IconId::Copy))).Activated())
            {
                const bool copied = Clipboard::SetText(c_prompt, SStr_Length(c_prompt));
                UI::Toast::Show(g->Host->Toasts, { .Title = Label(copied ? S("Prompt copied") : S("Could not copy prompt")),
                    .Kind = copied ? UI::Toast::Kind::Success : UI::Toast::Kind::Danger });
            }
            UI::EndContainer();
            UI::Text(S("agent_prompt"), Label(c_prompt), UI::TextOptions{}.Width(UI::SizeFill()).Selectable()
                .FontFamily(UI::Theme::MonoFontFamily()).TextWrap(UI::TextWrap::Wrap).LineHeight(1.5f)
                .Padding(UI::Padding(UI::Sp(16))).BorderRadius(UI::BorderRadius(UI::PanelCornerRadius()))
                .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceSunken)));
        }

        void BuildPage(PageId)
        {
            auto& settings = g->Settings;
            const bool blocked = settings.PermissionMode == Permission::Deny;
            StoryHeader(blocked
                ? S("New requests are blocked. Choose Ask each time to review requests for control.")
                : S("Send this prompt to your AI agent, then approve its request to control this window."));
            const auto card = UI::Card::Options{}.Width(UI::SizeFill()).Gap(UI::Sp(UI::Theme::Spacing::M));
            UI::Card::Begin(S("agent_prompt_card"), card);
            BuildPrompt();
            UI::Card::End();

            UI::Card::Begin(S("agent_settings"), card);
            {
                SectionLabel(S("behavior_title"), S("AGENT BEHAVIOR"));
                UI::BeginContainer(S("permission_row"), WrapRowOptions());
                UI::Text(S("permission_label"), Label(S("New requests")));
                constexpr const SChar* prompts[] = { S("Ask each time"), S("Deny") };
                const i32 permission = Segmented(S("agent_permission"), prompts, blocked ? 1 : 0);
                if (permission >= 0)
                {
                    settings.PermissionMode = permission == 0 ? Permission::AppPrompt : Permission::Deny;
                    Host::SetAutomationPermissionMode(settings.PermissionMode);
                }
                UI::EndContainer();
                UI::BeginContainer(S("speed_row"), RowOptions());
                UI::Text(S("speed_label"), Label(S("Action delay")));
                const auto delay = UI::Slider::Build(S("agent_speed"), (f32)settings.DelayMs,
                    UI::Slider::Options{}.Range(0.0f, 1000.0f).Step(10.0f).Width(UI::SizePixels(UI::Sp(280))));
                if (delay.Changed)
                {
                    settings.DelayMs = (u32)delay.Value;
                    Host::SetAutomationActionDelay(settings.DelayMs);
                }
                UI::Text(S("delay_value"), FormatU32(S("%u ms"), settings.DelayMs), SecondaryText().Width(UI::SizePixels(UI::Sp(68))));
                UI::EndContainer();
                const auto toggleRow = WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL));
                UI::BeginContainer(S("motion_row"), toggleRow);
                Toggle(S("agent_animation"), settings.Animate, S("Pointer animation"));
                Toggle(S("agent_ripple"), settings.Ripple, S("Click ripple"));
                UI::EndContainer();
                UI::Divider(S("appearance_divider"));

                SectionLabel(S("appearance_title"), S("APPEARANCE"));
                UI::BeginContainer(S("size_row"), WrapRowOptions());
                UI::Text(S("size_label"), Label(S("Pointer size")));
                constexpr const SChar* sizes[] = { S("Small"), S("Medium"), S("Large") };
                const i32 size = Segmented(S("agent_size"), sizes, settings.Size);
                if (size >= 0) settings.Size = size;
                UI::EndContainer();
                UI::BeginContainer(S("labels_row"), toggleRow);
                Toggle(S("agent_show_label"), settings.ShowStatus, S("Status label"));
                Toggle(S("agent_show_action"), settings.ShowAction, S("Action indicator"));
                UI::EndContainer();
                UI::Divider(S("connection_divider"));
                UI::BeginContainer(S("connection_row"), WrapRowOptions());
                SectionLabel(S("connection_title"), S("CONNECTION"));
                const bool sharing = Host::GetAutomationState().Authorized;
                UI::Badge::Build(S("agent_connection"), Label(sharing ? S("Sharing") : S("Not sharing")),
                    sharing ? UI::Badge::Options{}.Success() : UI::Badge::Options{}.Neutral());
                UI::EndContainer();
            }
            UI::Card::End();
        }

        const SChar* Describe(const Host::AutomationAction& action, Input::KeyChord& chord)
        {
            switch (action.Kind)
            {
            case Kind::Click: return action.Click.Count == 2 ? S("Double-clicking") : S("Clicking");
            case Kind::Hover: return S("Hovering");
            case Kind::Drag: return S("Dragging");
            case Kind::Key:
                if (Input::IsTextKey(action.Key, action.Modifiers)) return S("Typing");
                chord = { action.Key, action.Modifiers };
                return S("Pressing");
            case Kind::Type: return S("Typing");
            case Kind::Scroll:
            case Kind::ScrollIntoView: return S("Scrolling");
            case Kind::Magnify: return S("Zooming");
            case Kind::Screenshot: return S("Taking screenshot");
            case Kind::Wait: return S("Waiting");
            case Kind::Assert: return S("Checking a result");
            case Kind::Query:
            case Kind::Ink:
            case Kind::Perf:
            case Kind::Preferences:
            case Kind::Clock:
            case Kind::HttpRequests:
            case Kind::FileChanges: return S("Inspecting");
            case Kind::None: return nullptr;
            }
        }

        SString TargetLabel(const Host::AutomationAction& action)
        {
            const UI::Element* target = UI::GetElement(action.Target);
            if (!target) return {};
            if (target->Is<UI::Button::Result>()) return target->DataAs<UI::Button::Result>().Label;
            if (action.Kind == Kind::Type)
            {
                for (auto* parent = UI::LogicalParentOf(target); parent; parent = UI::LogicalParentOf(parent))
                    if (parent->Is<UI::FormField::Result>()) return parent->DataAs<UI::FormField::Result>().Label;
            }
            return {};
        }

        void DrawPointer(UI::Element* element)
        {
            const auto box = element->Geometry.ContentRect;
            const f32 x = (f32)box.Left, y = (f32)box.Top, size = (f32)(box.Right - box.Left);
            Renderer::PathBuilder path(UI::GetArena(), 5);
            path.MoveTo(x, y).LineTo(x + size, y + size * 0.42f).LineTo(x + size * 0.49f, y + size * 0.53f)
                .LineTo(x + size * 0.34f, y + size).Close();
            Renderer::DrawPath(path.View(), Renderer::PathStyle{}.Fill(UI::Theme::GetColor(UI::Theme::ColorToken::Accent))
                .Stroke(UI::Theme::GetColor(UI::Theme::ColorToken::AccentForeground), UI::ToPhysical(1.5f))
                .Join(Renderer::PathStrokeJoin::Round));
        }

        f32 PressScale(u64 startUs, f32 durationMs)
        {
            const f32 t = Animation::Progress(startUs, durationMs, Decorative);
            if (t == 1.0f) return 1.0f;
            return 1.0f - 0.22f * (1.0f - t) * sinf(TWO_PI * t);
        }

        void BuildKeyPress(Input::KeyChord chord, u64 startUs)
        {
            UI::BeginContainer(S("agent_keys"), RowOptions().Width(UI::SizeFit()).FlexShrink(0).Gap(UI::Sp(4)));
            const auto foreground = UI::Theme::GetColor(UI::Theme::ColorToken::AccentForeground);
            const auto cap = UI::Badge::Options{}.Small().Padding(UI::Padding(UI::Sp(2), UI::Sp(5)))
                .FontColor(foreground).BackgroundColor(foreground.ScaleAlpha(0.1f)).BorderColor(foreground.ScaleAlpha(0.4f));
            const auto keycap = [&](const SChar* id, const SChar* name)
            {
                auto* box = UI::Badge::Build(id, Label(name), cap).Box;
                if (!startUs) return;
                const f32 pop = Animation::Progress(startUs, c_keyPopUs / 1000.0f, Decorative);
                const f32 scale = (0.78f + 0.22f * pop) * PressScale(startUs + c_keyPopUs, 125.0f);
                box->Style.Opacity = pop;
                box->VisualTransform = { .TranslateY = (1.0f - scale) * UI::ToPhysical(UI::Sp(8)), .ScaleX = scale, .ScaleY = scale };
                startUs += 18000;
            };
            const auto* separator = Input::GetKeyChordSeparator();
            const u16* order = nullptr;
            const u32 count = Input::GetModifierDisplayOrder(&order);
            for (u32 i = 0; i < count; ++i)
            {
                const u16 modifier = order[i];
                if (!(chord.Modifiers & modifier)) continue;
                keycap(UI::KeyedID(S("agent_modifier"), modifier), Input::GetModifierDisplayName(modifier));
                if (*separator) UI::Text(UI::KeyedID(S("agent_separator"), modifier), Label(separator));
            }
            keycap(S("agent_key"), Input::GetKeyDisplayName(chord.Key));
            UI::EndContainer();
        }

        void BuildLabel(i32 x, i32 y, u16 size, bool animate)
        {
            auto& live = g->Live;
            const auto& action = live.Action;
            const auto window = UI::GetWindowPixels();
            const i32 w = (i32)window.Width, h = (i32)window.Height;
            const i32 gap = size * 7 / 10;
            const u16 pad = UI::Sp(8);
            const i32 limit = UI::ToPhysical(UI::Sp(340));
            const bool left = w - x < limit + gap && x > w / 2;
            const bool above = y + gap + UI::ToPhysical(UI::Sp(48)) > h;
            const u16 maxWidth = (u16)clamp((left ? x : w - x) - gap - UI::ToPhysical(UI::Sp(4)), 1, limit);
            UI::BeginFloatingLayer(UI::Layer::Debug);
            auto& label = UI::BeginContainer(S("agent_label"), UI::ElementOptions{}.Position(UI::Position::Absolute)
                .Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(4)).Opacity(live.Presence.Value)
                .Width(UI::SizeFit()).MaxWidth(UI::SizePhysical(maxWidth)).Overflow(UI::Overflow::Hidden)
                .MinHeight(UI::SizePixels(UI::Sp(28))).TextWrap(UI::TextWrap::NoWrap)
                .Padding(UI::Padding(UI::Sp(2), pad)).BorderRadius(UI::BorderRadius(UI::Theme::CornerRadius(8)))
                .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Accent))
                .FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::AccentForeground))
                .FontSize(UI::Em(UI::Theme::Type::Caption)).FontWeight(Renderer::FontWeight::SemiBold));
            label.Layout.Inset = Physical::Inset(above ? UI::InsetAuto : y + gap, left ? w - x + gap : UI::InsetAuto,
                above ? h - y + gap : UI::InsetAuto, left ? UI::InsetAuto : x + gap);
            const f32 textOpacity = live.UpdateLabel(label, animate, maxWidth);
            label.VisualTransform.ScaleX = label.VisualTransform.ScaleY = 0.9f + 0.1f * live.Presence.Value;
            UI::Text(S("agent_status"), Label(live.Status), UI::TextOptions{}
                .FlexShrink(0).MaxWidth(UI::SizePhysical((u32)max(1, (i32)maxWidth - 2 * UI::ToPhysical(pad))))
                .Opacity(textOpacity).TextOverflow(Renderer::TextOverflow::Ellipsis));
            if (Input::IsValidKey(action.Chord.Key)) BuildKeyPress(action.Chord, animate ? action.StartedUs : 0);
            UI::EndContainer();
            UI::EndFloatingLayer();
        }

        void UpdatePointer(const Host::AutomationState& driver, bool animate, u64 now)
        {
            auto& live = g->Live;
            const bool frozen = !driver.Authorized || live.Style.Frozen;
            const bool showPress = !frozen && (animate || g->Settings.Ripple);
            const Physical::Point target = driver.HasPointer ? driver.PointerPosition
                : Physical::Point{ (i32)UI::GetWindowPixels().Width - UI::ToPhysical(UI::Sp(40)), (i32)UI::ToPhysical(UI::AppBar::Height()).Value + UI::ToPhysical(UI::Sp(16)) };
            const f32 toX = (f32)target.X, toY = (f32)target.Y;
            const bool moved = live.X.Target != toX || live.Y.Target != toY;
            if (!showPress || moved)
            {
                live.PendingPress = false;
                live.PressUs = 0;
            }
            if (frozen && live.X.Initialized)
            {
                Animation::Snap(&live.X, live.X.Value);
                Animation::Snap(&live.Y, live.Y.Value);
            }
            else
            {
                const f32 distance = moved ? hypotf(toX - live.X.Value, toY - live.Y.Value) : 0.0f;
                const f32 durationMs = animate ? min(420.0f, 150.0f + distance * 0.3f) : 0.0f;
                Animation::To(&live.X, toX, durationMs, SmoothStep);
                Animation::To(&live.Y, toY, durationMs, SmoothStep);
            }
            if (showPress && driver.PointerButtons && !live.Down) live.PendingPress = true;
            live.Down = driver.PointerButtons != 0;
            if (live.PendingPress && live.X.Finished && live.Y.Finished)
            {
                live.PressUs = now;
                live.PendingPress = false;
            }
        }

        void BuildPointer(bool animate)
        {
            const auto& live = g->Live;
            const auto& settings = g->Settings;
            const f32 press = animate && live.PressUs ? PressScale(live.PressUs, 180.0f) : 1.0f;
            const f32 scale = (0.75f + 0.25f * live.Presence.Value) * press;
            const i32 x = (i32)live.X.Value, y = (i32)live.Y.Value;
            constexpr u16 sizes[] = { 16, 20, 28 };
            const auto side = UI::SizePixels(UI::Sp(sizes[settings.Size]));
            const u16 size = (u16)UI::ToPhysical((u32)side.Value);
            UI::BeginFloatingLayer(UI::Layer::Debug);
            auto& pointer = UI::BeginContainer(S("agent_pointer"), UI::ElementOptions{}.Position(UI::Position::Absolute)
                .Width(side).Height(side)
                .Opacity(live.Presence.Value * live.Opacity.Value).RenderForeground(DrawPointer));
            pointer.Layout.Inset = Physical::Inset(y, UI::InsetAuto, UI::InsetAuto, x);
            const f32 tipOffset = (scale - 1.0f) * size * 0.5f;
            pointer.VisualTransform = { tipOffset, tipOffset, scale, scale };
            const f32 ripple = settings.Ripple && live.PressUs ? 1.0f - Animation::Progress(live.PressUs, 240.0f, Decorative) : 0.0f;
            if (ripple > 0.0f)
            {
                const auto accent = UI::Theme::GetColor(UI::Theme::ColorToken::Accent);
                const i32 r = (i32)UI::ToPhysical(UI::Sp(22) - ripple * UI::Sp(16));
                const auto diameter = UI::SizePhysical((u32)(2 * r));
                auto& ring = UI::MakeElement(S("agent_press"), UI::ElementOptions{}.Position(UI::Position::Absolute)
                    .Width(diameter).Height(diameter).Border(UI::Border(2)).BorderColor(accent.ScaleAlpha(ripple)));
                ring.Layout.Inset = Physical::Inset(-r, UI::InsetAuto, UI::InsetAuto, -r);
                ring.Style.BorderRadius = Physical::Corners((u16)r);
            }
            UI::EndContainer();
            UI::EndFloatingLayer();

            if (settings.ShowStatus || live.Action.Visible()) BuildLabel(x, y, size, animate);
        }

        void BuildRequestDetails(const Host::AutomationRequest& request)
        {
            auto* details = g->RequestDetails;
            UI::Accordion::Begin(S("request_details"), details, UI::Accordion::Options{}.Bare().Small().Padding(UI::Padding(0)));
            UI::Accordion::BeginItem(details, request.Id);
            UI::Accordion::BuildHeader(details, Label(S("Request details")));
            if (UI::Accordion::AcceptsContent(details))
            {
                const auto text = SecondaryText().Width(UI::SizeFill()).TextWrap(UI::TextWrap::Wrap);
                UI::Text(S("agent_executable"), Label(request.Executable), UI::TextOptions{ text }
                    .FontFamily(UI::Theme::MonoFontFamily()).FontSize(UI::Em(UI::Theme::Type::Small)));
                SChar process[32];
                SStr_Format(process, S("PID %llu"), (unsigned long long)request.ProcessId);
                UI::Text(S("agent_process"), Label(process), text);
                UI::Text(S("duration"), Label(S("Access ends when the program detaches or after 10 minutes of inactivity.")), text);
            }
            UI::Accordion::EndItem(details);
            UI::Accordion::End(details);
        }

        void BuildPermissionDialog(const Host::AutomationRequest& request)
        {
            auto* dialog = g->PermissionDialog;
            if (g->RequestId != request.Id)
            {
                UI::Modal::Reset(dialog);
                g->RequestId = request.Id;
                if (request.Id) UI::Modal::Open(dialog);
            }
            if (!request.Id) return;

            bool deny = false, allow = false;
            UI::Modal::Begin(UI::KeyedID(S("agent_request"), request.Id), dialog,
                UI::Modal::Options{}.Title(S("Allow control of Gallery?")).Width(UI::SizePixels(UI::Sp(400))).LightDismiss(false));
            if (UI::Modal::AcceptsContent(dialog))
            {
                SChar access[FileSystem::MaxPathLength + 96];
                SStr_Format(access, S("%s wants to view and control this window. It can also take screenshots."),
                    FileSystem::GetFileName(request.Executable));
                UI::Text(S("access"), Label(access),
                    UI::TextOptions{}.Width(UI::SizeFill()).TextWrap(UI::TextWrap::Wrap));
                BuildRequestDetails(request);
                UI::Text(S("stop_hint"), Label(S("You can stop sharing at any time.")),
                    SecondaryText().Width(UI::SizeFill()).TextWrap(UI::TextWrap::Wrap));
                UI::Modal::BeginFooter(dialog);
                deny = UI::Button::Build(S("agent_deny"), Label(S("Deny")), UI::Button::Options{}.Outline()).Activated();
                allow = UI::Button::Build(S("agent_allow"), Label(S("Allow control")), UI::Button::Options{}.Primary()).Activated();
                UI::Modal::EndFooter(dialog);
            }
            const auto result = UI::Modal::End(dialog);
            const bool dismissed = result.Closed || (result.Box && UI::WasFocusScopeCancelled(result.Box->ID));
            if (dismissed || deny) Host::RespondToAutomationRequest(request.Id, false);
            else if (allow) Host::RespondToAutomationRequest(request.Id, true);
        }

        void BuildLayers()
        {
            const auto driver = Host::GetAutomationState();
            BuildPermissionDialog(driver.PendingRequest);
            auto& live = g->Live;
            if (!driver.Authorized && !live.Presence.Initialized && !live.Action.Visible()) return;

            const bool animate = g->Settings.Animate && !UI::Settings::IsMotionReduced();
            const f32 fadeMs = animate ? c_fadeMs : 0.0f;
            const u64 now = UI::GetFrameTimeUs();
            if (driver.Authorized)
            {
                if (live.Presence.Target == 0.0f && live.Presence.Value > 0.0f) live = {};
                live.Style = StyleFor(driver.Activity);
                live.Action.Update(now, g->Settings.ShowAction && !live.Style.Frozen);
                if (!live.Presence.Initialized)
                {
                    if (!driver.HasPointer && !live.Action.Visible()) return;
                    Animation::Snap(&live.Presence, 0.0f);
                }
                Animation::To(&live.Opacity, live.Style.Opacity, driver.Activity == Activity::Acting ? 0.0f : fadeMs, SmoothStep);
            }
            Animation::To(&live.Presence, driver.Authorized ? 1.0f : 0.0f, fadeMs, SmoothStep);
            if (!driver.Authorized && live.Presence.Value == 0.0f)
            {
                live = {};
                return;
            }
            UpdatePointer(driver, animate, now);
            BuildPointer(animate);
        }
    }

    void OnAutomationAction(const Host::AutomationAction& action)
    {
        if (!g->Settings.ShowAction) return;
        auto& current = g->Live.Action;
        current = {};
        const SChar* verb = Describe(action, current.Chord);
        if (!verb) return;
        const SString name = TargetLabel(action);
        if (SString_IsEmpty(name)) SStr_Copy(current.Text, verb);
        else SStr_Format(current.Text, action.Kind == Kind::Type ? S("%s in %s") : S("%s %s"), verb, SString_Cstr(name));
    }

    const DomainModule AutomationModule = { Initialize, BuildPage, BuildLayers, Shutdown };
}
