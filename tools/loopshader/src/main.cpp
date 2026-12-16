#include "loopshader.h"
#include <charconv>
#include <fstream>
#include <iostream>
#include <string_view>
#include <vector>

namespace
{
    bool ParseBinding(std::string_view arg, LoopShader::Bindings& bindings)
    {
        unsigned group, binding, slot;
        const char* end = arg.data() + arg.size();
        auto g = std::from_chars(arg.data(), end, group);
        if (g.ec != std::errc{} || g.ptr == end || *g.ptr != ':') return false;
        auto b = std::from_chars(g.ptr + 1, end, binding);
        if (b.ec != std::errc{} || b.ptr == end || *b.ptr != '=') return false;
        auto r = std::from_chars(b.ptr + 1, end, slot);
        return r.ec == std::errc{} && r.ptr == end && bindings.emplace(std::pair{group, binding}, slot).second;
    }
    int Error(const std::string& message)
    {
        std::cerr << message << '\n';
        return 1;
    }
}

int main(int argc, char** argv)
{
    LoopShader::Bindings bindings;
    std::vector<LoopShader::Source> sources;
    size_t appSourceCount = 0;
    std::string output, app, header;
    std::string_view target = "hlsl";
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--target")
        {
            if (++i == argc) return Error("missing shader target");
            target = argv[i];
            if (target != "hlsl" && target != "msl") return Error("expected --target hlsl or msl");
        }
        else if (arg == "--app")
        {
            if (++i == argc || !app.empty()) return Error("expected --app NAME");
            app = argv[i];
        }
        else if (arg == "--framework")
        {
            if (sources.empty() || appSourceCount) return Error("expected --framework after app shader sources");
            appSourceCount = sources.size();
        }
        else if (arg == "--header")
        {
            if (++i == argc || !header.empty()) return Error("expected --header PATH");
            header = argv[i];
        }
        else if (arg == "--bind")
        {
            if (++i == argc || !ParseBinding(argv[i], bindings)) return Error("expected unique --bind GROUP:BINDING=SLOT");
        }
        else if (arg == "-o")
        {
            if (++i == argc || !output.empty()) return Error("expected one output path");
            output = argv[i];
        }
        else if (arg.starts_with('-'))
            return Error("unknown option: " + arg);
        else
        {
            std::ifstream input(arg, std::ios::binary);
            if (!input) return Error("cannot open " + arg);
            std::string text{std::istreambuf_iterator<char>(input), {}};
            if (input.bad()) return Error("cannot read " + arg);
            sources.push_back({arg, std::move(text)});
        }
    }
    if (sources.empty() || output.empty())
        return Error("usage: loopshader INPUT.wgsl ... --target hlsl|msl -o OUTPUT [--bind GROUP:BINDING=SLOT] [--app NAME [--framework FILE ...] [--header PATH]]");
    LoopShader::Result result;
    if (!app.empty())
    {
        if (!bindings.empty()) return Error("--app uses fixed bindings");
        if (appSourceCount == sources.size()) return Error("expected framework sources after --framework");
        result = LoopShader::CompileAppShader(std::move(sources), app, target == "msl", appSourceCount ? appSourceCount : 1);
    }
    else
    {
        if (!header.empty()) return Error("--header requires --app");
        if (appSourceCount) return Error("--framework requires --app");
        result = target == "msl" ? LoopShader::CompileMsl(sources, bindings) : LoopShader::CompileHlsl(sources, bindings);
    }
    if (!result.error.empty()) return Error(result.error);
    std::ofstream file(output, std::ios::binary);
    file << result.code;
    file.close();
    if (!file) return Error("cannot write " + output);
    if (!header.empty())
    {
        std::ofstream bindingsFile(header, std::ios::binary);
        bindingsFile << result.header;
        bindingsFile.close();
        if (!bindingsFile) return Error("cannot write " + header);
    }
    return 0;
}
