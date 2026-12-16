#pragma once

#include <map>
#include <span>
#include <string>
#include <utility>

namespace LoopShader
{
    struct Source
    {
        std::string filename;
        std::string text;
    };

    // (WGSL group, binding) -> slot in the target's resource class.
    using Bindings = std::map<std::pair<unsigned, unsigned>, unsigned>;

    struct Result
    {
        std::string code;
        std::string error;
    };

    Result CompileHlsl(std::span<const Source> sources, const Bindings& bindings = {});
    Result CompileMsl(std::span<const Source> sources, const Bindings& bindings = {});
}
