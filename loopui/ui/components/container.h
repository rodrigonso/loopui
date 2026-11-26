#pragma once
#include "loopui/ui/ui.h"

namespace UI
{
    struct ContainerResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("container");
    };
    Element& BeginContainer(const SChar* id, const ElementOptions& options = {},
        const ElementType& type = ElementTypeOf<ContainerResult>);
    template <typename TResult>
    Element& BeginContainer(const SChar* id, const ElementOptions& options = {})
    {
        return BeginContainer(id, options, ElementTypeOf<TResult>);
    }
    ElementResult EndContainer();
}
