#pragma once
#include "loopui/ui/ui.h"

namespace UI
{
    struct ContainerResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("container");
    };
    Element& BeginContainer(const SChar* id, const ElementOptionsData& options = {},
        const ElementType& type = ElementTypeOf<ContainerResult>);
    template <typename TResult>
    Element& BeginContainer(const SChar* id, const ElementOptionsData& options = {})
    {
        return BeginContainer(id, options, ElementTypeOf<TResult>);
    }
    Element& BeginContainer(const SChar* prefix, u64 key, const ElementOptionsData& options = {},
        const ElementType& type = ElementTypeOf<ContainerResult>);
    template <typename TResult>
    Element& BeginContainer(const SChar* prefix, u64 key, const ElementOptionsData& options = {})
    {
        return BeginContainer(prefix, key, options, ElementTypeOf<TResult>);
    }
    ElementResult EndContainer();
}
