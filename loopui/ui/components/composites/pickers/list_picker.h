#pragma once
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/composites/overlays/overlay.h"

namespace UI
{
    template <typename Derived, u32 Caps = OptionCap::Control>
    struct ListTriggerOptions : OptionsBase<Derived, Caps>
    {
        SString _Placeholder = {};
        FieldStyle _Style = FieldStyle::Outlined;
        ValidationState _Status = ValidationState::None;
        u8 _ShowChevron : 1 = true;
        u8 _Clearable : 1 = false;

        Derived& Placeholder(SString p) { _Placeholder = p; return static_cast<Derived&>(*this); }
        Derived& Bare(bool v = true) { _Style = v ? FieldStyle::Bare : FieldStyle::Outlined; return static_cast<Derived&>(*this); }
        Derived& Status(ValidationState s) { _Status = s; return static_cast<Derived&>(*this); }
        Derived& ShowChevron(bool v = true) { _ShowChevron = v; return static_cast<Derived&>(*this); }
        Derived& Clearable(bool v = true) { _Clearable = v; return static_cast<Derived&>(*this); }
    };

    struct ListPopupOptions : OptionsBase<ListPopupOptions, OptionCap::Surface | OptionCap::Interaction>
    {
        Overlay::Anchor _Anchor = Overlay::Anchor::Auto;
        const SChar* _SearchPlaceholder = nullptr;
        u16 _MaxRows = 8;
        bool _Searchable = false;

        ListPopupOptions& Anchor(Overlay::Anchor a) { _Anchor = a; return *this; }
        ListPopupOptions& MaxRows(u16 count) { _MaxRows = count; return *this; }
        ListPopupOptions& Searchable(bool v = true) { _Searchable = v; return *this; }
        ListPopupOptions& SearchPlaceholder(const SChar* p) { _SearchPlaceholder = p; return *this; }
    };
}
