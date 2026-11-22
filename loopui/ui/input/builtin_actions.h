#pragma once
#include "loopui/ui/input/actions.h"

namespace UI::Input::Builtins
{
    struct Handles
    {
        ActionHandle MoveCharacterPrevious;
        ActionHandle MoveCharacterNext;
        ActionHandle MoveWordPrevious;
        ActionHandle MoveWordNext;
        ActionHandle MoveLineStart;
        ActionHandle MoveLineEnd;
        ActionHandle MoveDocumentStart;
        ActionHandle MoveDocumentEnd;
        ActionHandle MoveUp;
        ActionHandle MoveDown;
        ActionHandle MovePageUp;
        ActionHandle MovePageDown;

        ActionHandle DeleteCharacterPrevious;
        ActionHandle DeleteCharacterNext;
        ActionHandle DeleteWordPrevious;
        ActionHandle DeleteWordNext;
        ActionHandle Copy;
        ActionHandle Cut;
        ActionHandle Paste;
        ActionHandle SelectAll;
        ActionHandle Undo;
        ActionHandle Redo;

        ActionHandle Accept;
        ActionHandle Cancel;

        ActionHandle FocusNext;
        ActionHandle FocusPrevious;
        ActionHandle Activate;
        ActionHandle ReleaseKeyboardCapture;
        ActionHandle ReorderPrevious;
        ActionHandle ReorderNext;
        ActionHandle FocusMenuBar;

        ActionHandle NewTab;
        ActionHandle CloseTab;
        ActionHandle NextTab;
        ActionHandle PreviousTab;
        ActionHandle SelectTab[9];
    };

    const Handles& Get();

    void RegisterAll();
}
