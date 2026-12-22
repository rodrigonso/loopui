#pragma once
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/internal/text_core.h"

namespace UI::TextEditor
{
    TextCore::State* EditState(State* state);
    void SetHooks(State* state, const TextCore::EditHooks* hooks);
}
