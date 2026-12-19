#include "loopui/pch_platform.h"
#include "loopui/renderer/icons/icons_internal.h"
#include "loopui/renderer/icons/macos/macos_icon_symbols.h"

Icons::Symbol Icons::Internal::ResolveSemantic(u32 id)
{
    const SChar* name = Icons::c_sfSymbolNames[id];
    return name ? Icons::Symbol(name) : Icons::Symbol{};
}
