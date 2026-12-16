#pragma once

#include <map>
#include <span>
#include <string>
#include <utility>
#include <vector>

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
        std::string header = {};
    };

    Result CompileHlsl(std::span<const Source> sources, const Bindings& bindings = {});
    Result CompileMsl(std::span<const Source> sources, const Bindings& bindings = {});

    Result CompileAppShader(std::vector<Source> sources, const std::string& name, bool metal, std::size_t appSourceCount = 1);
}
