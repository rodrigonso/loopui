#include "tools/arch/extract.h"
#include "tools/arch/graph.h"
#include "tools/arch/json.h"
#include "arch_viewer_html.h"

#include <charconv>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;
using namespace LoopUIArch;

namespace
{
    constexpr const char* kDefaultCachePath = "build/arch_cache.json";
    constexpr const char* kDefaultHtmlPath = "build/loopui_arch.html";

    std::string DefaultBuildDir()
    {
#if defined(_WIN32)
        return "build/cmake/windows-x64";
#elif defined(__APPLE__)
        return "build/cmake/macos-arm64";
#else
        return "build";
#endif
    }

    fs::path FindRepoRoot()
    {
        std::error_code ec;
        fs::path cur = fs::current_path(ec);
        while (!cur.empty())
        {
            if (fs::is_regular_file(cur / "CMakeLists.txt", ec) &&
                fs::is_directory(cur / "loopui", ec))
            {
                return cur;
            }
            fs::path parent = cur.parent_path();
            if (parent == cur) break;
            cur = std::move(parent);
        }
        return fs::current_path(ec);
    }

    bool ParseIntArg(std::string_view s, int& out)
    {
        if (s.empty()) return false;
        auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
        return ec == std::errc{} && ptr == s.data() + s.size();
    }

    int CliError(std::string_view code, JsonValue extra = JsonValue::MakeObject())
    {
        JsonValue obj = JsonValue::MakeObject();
        obj.Set("error", JsonValue::String(std::string(code)));
        if (extra.IsObject())
        {
            for (auto& [k, v] : extra.ObjVal) obj.Set(k, std::move(v));
        }
        const std::string text = DumpJson(obj, true);
        std::fprintf(stderr, "%s\n", text.c_str());
        return 1;
    }

    void PrintUsage()
    {
        std::fprintf(stderr,
            "Usage: loopui_arch <command> [options]\n"
            "\n"
            "Commands:\n"
            "  extract [options]            Parse LoopUI TUs with libclang and write cache (and optional HTML)\n"
            "    --repo-root DIR            Repo root (default: auto-detected)\n"
            "    --build-dir DIR            CMake build dir (default: %s)\n"
            "    --config Debug|Release     Build configuration (default: Debug)\n"
            "    --compdb FILE              Optional compile_commands.json override\n"
            "    --scope SCOPE              all | framework | harness | gallery | <path-prefix> (default: all)\n"
            "    --include-os               Include system/OS API edges\n"
            "    --skip-bodies              Parse signatures/types only (faster)\n"
            "    --workers N                Worker threads (default: auto, up to 8)\n"
            "    --cache FILE               Output cache JSON (default: %s)\n"
            "    --out HTML                 Also render HTML diagram to FILE\n"
            "    --diff BASE.json           Baseline cache JSON for diff HTML (with --out)\n"
            "\n"
            "  html [options]               Render interactive HTML diagram from cache\n"
            "    --cache FILE               Input cache JSON (default: %s)\n"
            "    --diff BASE.json           Baseline cache JSON for Before/Split/After diff view\n"
            "    --out HTML                 Output HTML path (default: %s)\n"
            "\n"
            "  query <subcmd> [options]     Query architecture graph (JSON stdout)\n"
            "    summary                    High-level layer & dependency summary\n"
            "    nodes [--prefix P] [--role R] [--depth N] [--leaf-only]\n"
            "    deps <node> [--leaf] [--direction both|out|in] [--limit N] [--cross-layer-only] [--all-symbols]\n"
            "    api <node> [--filter TEXT] [--kind K] [--full]\n"
            "    impact <node> [--max-depth N]\n"
            "    cycles [--level top|leaf] [--summary] [--max-edges N]\n"
            "    (common: --cache FILE, --include-tests)\n"
            "\n"
            "  diff <base.json> [options]   Structured JSON architecture diff vs baseline cache\n"
            "    --cache FILE               Current cache JSON (default: %s)\n"
            "    --level top|leaf           Granularity (default: leaf)\n"
            "    --include-tests            Include tests/ nodes\n"
            "    --fail-on-breaking         Exit 1 if API removed/changed or new cycle added\n"
            "\n"
            "  check [options]              Validate architecture rules (JSON stdout, exit 1 on violation)\n"
            "    --cache FILE               Input cache JSON (default: %s)\n"
            "    --rules FILE               Optional JSON rules file overriding LoopUI defaults\n"
            "    --dump-rules               Print effective rules JSON and exit\n"
            "    --include-tests            Include tests/ nodes\n",
            DefaultBuildDir().c_str(), kDefaultCachePath, kDefaultCachePath,
            kDefaultHtmlPath, kDefaultCachePath, kDefaultCachePath);
    }

    bool RequireValue(int argc, char** argv, int& i, std::string& out, std::string_view flag)
    {
        if (i + 1 >= argc)
        {
            JsonValue extra = JsonValue::MakeObject();
            extra.Set("flag", JsonValue::String(std::string(flag)));
            CliError("missing_argument", std::move(extra));
            return false;
        }
        out = argv[++i];
        return true;
    }

    bool LoadTreeForCli(const fs::path& cachePath, ArchTree& outTree, bool compact = false)
    {
        std::error_code ec;
        if (!fs::is_regular_file(cachePath, ec))
        {
            JsonValue extra = JsonValue::MakeObject();
            extra.Set("path", JsonValue::String(cachePath.string()));
            extra.Set("hint", JsonValue::String("Generate cache with: loopui_arch extract --cache " + cachePath.string()));
            CliError("cache_not_found", std::move(extra));
            return false;
        }
        RawGraph raw;
        std::string err;
        if (!LoadCache(cachePath, raw, err))
        {
            JsonValue extra = JsonValue::MakeObject();
            extra.Set("path", JsonValue::String(cachePath.string()));
            extra.Set("detail", JsonValue::String(err));
            CliError("invalid_cache", std::move(extra));
            return false;
        }
        outTree = BuildHierarchy(raw, compact);
        return true;
    }

    bool LoadRulesFile(const std::string& rulesPath, std::optional<JsonValue>& outRules)
    {
        if (rulesPath.empty()) return true;
        std::error_code ec;
        if (!fs::is_regular_file(rulesPath, ec))
        {
            JsonValue extra = JsonValue::MakeObject();
            extra.Set("path", JsonValue::String(rulesPath));
            CliError("rules_not_found", std::move(extra));
            return false;
        }
        std::string text, err;
        if (!ReadTextFile(rulesPath, text, err))
        {
            JsonValue extra = JsonValue::MakeObject();
            extra.Set("path", JsonValue::String(rulesPath));
            extra.Set("detail", JsonValue::String(err));
            CliError("invalid_rules", std::move(extra));
            return false;
        }
        JsonValue parsed;
        if (!ParseJson(text, parsed, err) || !parsed.IsObject())
        {
            JsonValue extra = JsonValue::MakeObject();
            extra.Set("path", JsonValue::String(rulesPath));
            extra.Set("detail", JsonValue::String(err.empty() ? "rules JSON root must be an object" : err));
            CliError("invalid_rules", std::move(extra));
            return false;
        }
        outRules = std::move(parsed);
        return true;
    }

    int CmdExtract(int argc, char** argv)
    {
        ExtractOptions opts;
        opts.RepoRoot = FindRepoRoot();
        std::string buildDirStr = DefaultBuildDir();
        std::string cachePath = kDefaultCachePath;
        std::string outHtml;
        std::string diffPath;

        for (int i = 2; i < argc; ++i)
        {
            std::string_view arg = argv[i];
            std::string val;
            if (arg == "-h" || arg == "--help") { PrintUsage(); return 0; }
            else if (arg == "--repo-root") { if (!RequireValue(argc, argv, i, val, arg)) return 1; opts.RepoRoot = val; }
            else if (arg == "--build-dir") { if (!RequireValue(argc, argv, i, buildDirStr, arg)) return 1; }
            else if (arg == "--config") { if (!RequireValue(argc, argv, i, opts.Config, arg)) return 1; }
            else if (arg == "--compdb") { if (!RequireValue(argc, argv, i, val, arg)) return 1; opts.CompDbPath = val; }
            else if (arg == "--scope") { if (!RequireValue(argc, argv, i, opts.Scope, arg)) return 1; }
            else if (arg == "--include-os") { opts.IncludeOs = true; }
            else if (arg == "--skip-bodies") { opts.SkipBodies = true; }
            else if (arg == "--workers")
            {
                if (!RequireValue(argc, argv, i, val, arg)) return 1;
                if (!ParseIntArg(val, opts.Workers) || opts.Workers < 1)
                {
                    JsonValue extra = JsonValue::MakeObject();
                    extra.Set("flag", JsonValue::String("--workers"));
                    extra.Set("value", JsonValue::String(val));
                    return CliError("invalid_argument", std::move(extra));
                }
            }
            else if (arg == "--cache" || arg == "--save-cache") { if (!RequireValue(argc, argv, i, cachePath, arg)) return 1; }
            else if (arg == "--out") { if (!RequireValue(argc, argv, i, outHtml, arg)) return 1; }
            else if (arg == "--diff") { if (!RequireValue(argc, argv, i, diffPath, arg)) return 1; }
            else
            {
                JsonValue extra = JsonValue::MakeObject();
                extra.Set("argument", JsonValue::String(std::string(arg)));
                return CliError("unknown_argument", std::move(extra));
            }
        }

        fs::path bd(buildDirStr);
        opts.BuildDir = bd.is_absolute() ? bd : (opts.RepoRoot / bd);

        RawGraph raw;
        ExtractStats stats;
        std::string err;
        if (!ExtractGraph(opts, raw, stats, err))
        {
            JsonValue extra = JsonValue::MakeObject();
            extra.Set("detail", JsonValue::String(err));
            return CliError("extract_failed", std::move(extra));
        }

        std::fprintf(stderr, "Extracted %zu refs, %zu symbols, %zu public API decls in %.1fs across %d TUs (%d had diagnostics, %d failed).\n",
                     raw.Edges.size(), raw.Owners.size(), raw.Api.size(),
                     stats.ElapsedSec, stats.TotalTUs, stats.TUsWithDiagnostics, stats.FailedTUs);

        if (!cachePath.empty())
        {
            if (!SaveCache(cachePath, raw, err))
            {
                JsonValue extra = JsonValue::MakeObject();
                extra.Set("path", JsonValue::String(cachePath));
                extra.Set("detail", JsonValue::String(err));
                return CliError("save_cache_failed", std::move(extra));
            }
            std::fprintf(stderr, "Saved AST cache to %s\n", cachePath.c_str());
        }

        if (!outHtml.empty())
        {
            RawGraph baseRaw;
            const RawGraph* basePtr = nullptr;
            std::string baseLabel;
            if (!diffPath.empty())
            {
                if (!LoadCache(diffPath, baseRaw, err))
                {
                    JsonValue extra = JsonValue::MakeObject();
                    extra.Set("path", JsonValue::String(diffPath));
                    extra.Set("detail", JsonValue::String(err));
                    return CliError("invalid_cache", std::move(extra));
                }
                basePtr = &baseRaw;
                baseLabel = fs::path(diffPath).filename().string();
            }
            const std::string html = FormatHtml(raw, basePtr, baseLabel, ArchViewerHtml());
            if (!WriteTextFile(outHtml, html, err))
            {
                JsonValue extra = JsonValue::MakeObject();
                extra.Set("path", JsonValue::String(outHtml));
                extra.Set("detail", JsonValue::String(err));
                return CliError("write_failed", std::move(extra));
            }
            std::fprintf(stderr, "Wrote %s\n", outHtml.c_str());
        }

        return 0;
    }

    int CmdHtml(int argc, char** argv)
    {
        std::string cachePath = kDefaultCachePath;
        std::string diffPath;
        std::string outHtml = kDefaultHtmlPath;

        for (int i = 2; i < argc; ++i)
        {
            std::string_view arg = argv[i];
            if (arg == "-h" || arg == "--help") { PrintUsage(); return 0; }
            else if (arg == "--cache" || arg == "--from-cache") { if (!RequireValue(argc, argv, i, cachePath, arg)) return 1; }
            else if (arg == "--diff") { if (!RequireValue(argc, argv, i, diffPath, arg)) return 1; }
            else if (arg == "--out") { if (!RequireValue(argc, argv, i, outHtml, arg)) return 1; }
            else
            {
                JsonValue extra = JsonValue::MakeObject();
                extra.Set("argument", JsonValue::String(std::string(arg)));
                return CliError("unknown_argument", std::move(extra));
            }
        }

        RawGraph curRaw;
        std::string err;
        if (!LoadCache(cachePath, curRaw, err))
        {
            JsonValue extra = JsonValue::MakeObject();
            extra.Set("path", JsonValue::String(cachePath));
            extra.Set("detail", JsonValue::String(err));
            return CliError("invalid_cache", std::move(extra));
        }

        RawGraph baseRaw;
        const RawGraph* basePtr = nullptr;
        std::string baseLabel;
        if (!diffPath.empty())
        {
            if (!LoadCache(diffPath, baseRaw, err))
            {
                JsonValue extra = JsonValue::MakeObject();
                extra.Set("path", JsonValue::String(diffPath));
                extra.Set("detail", JsonValue::String(err));
                return CliError("invalid_cache", std::move(extra));
            }
            basePtr = &baseRaw;
            baseLabel = fs::path(diffPath).filename().string();
        }

        const std::string html = FormatHtml(curRaw, basePtr, baseLabel, ArchViewerHtml());
        if (!WriteTextFile(outHtml, html, err))
        {
            JsonValue extra = JsonValue::MakeObject();
            extra.Set("path", JsonValue::String(outHtml));
            extra.Set("detail", JsonValue::String(err));
            return CliError("write_failed", std::move(extra));
        }
        std::fprintf(stderr, "Wrote %s\n", outHtml.c_str());
        return 0;
    }

    int CmdQuery(int argc, char** argv)
    {
        if (argc < 3 || std::string_view(argv[2]) == "-h" || std::string_view(argv[2]) == "--help")
        {
            PrintUsage();
            return argc < 3 ? 1 : 0;
        }

        const std::string_view qcmd = argv[2];
        std::string cachePath = kDefaultCachePath;
        bool includeTests = false;
        std::string prefix, role, direction = "both", filterText, kind, level = "leaf", nodeArg;
        std::optional<int> depth, limit, maxEdges;
        int maxDepth = 4;
        bool leafOnly = false, leafLevel = false, crossLayerOnly = false, allSymbols = false, full = false, summaryOnly = false;

        for (int i = 3; i < argc; ++i)
        {
            std::string_view arg = argv[i];
            std::string val;
            if (arg == "-h" || arg == "--help") { PrintUsage(); return 0; }
            else if (arg == "--cache") { if (!RequireValue(argc, argv, i, cachePath, arg)) return 1; }
            else if (arg == "--include-tests") { includeTests = true; }
            else if (arg == "--prefix") { if (!RequireValue(argc, argv, i, prefix, arg)) return 1; }
            else if (arg == "--role") { if (!RequireValue(argc, argv, i, role, arg)) return 1; }
            else if (arg == "--depth")
            {
                if (!RequireValue(argc, argv, i, val, arg)) return 1;
                int d = 0;
                if (!ParseIntArg(val, d)) return CliError("invalid_argument");
                depth = d;
            }
            else if (arg == "--leaf-only") { leafOnly = true; }
            else if (arg == "--leaf") { leafLevel = true; }
            else if (arg == "--direction") { if (!RequireValue(argc, argv, i, direction, arg)) return 1; }
            else if (arg == "--limit")
            {
                if (!RequireValue(argc, argv, i, val, arg)) return 1;
                int v = 0;
                if (!ParseIntArg(val, v)) return CliError("invalid_argument");
                limit = v;
            }
            else if (arg == "--cross-layer-only") { crossLayerOnly = true; }
            else if (arg == "--all-symbols") { allSymbols = true; }
            else if (arg == "--filter") { if (!RequireValue(argc, argv, i, filterText, arg)) return 1; }
            else if (arg == "--kind") { if (!RequireValue(argc, argv, i, kind, arg)) return 1; }
            else if (arg == "--full") { full = true; }
            else if (arg == "--max-depth")
            {
                if (!RequireValue(argc, argv, i, val, arg)) return 1;
                if (!ParseIntArg(val, maxDepth) || maxDepth < 1) return CliError("invalid_argument");
            }
            else if (arg == "--level") { if (!RequireValue(argc, argv, i, level, arg)) return 1; }
            else if (arg == "--summary") { summaryOnly = true; }
            else if (arg == "--max-edges")
            {
                if (!RequireValue(argc, argv, i, val, arg)) return 1;
                int v = 0;
                if (!ParseIntArg(val, v)) return CliError("invalid_argument");
                maxEdges = v;
            }
            else if (!arg.starts_with("-") && nodeArg.empty())
            {
                nodeArg = std::string(arg);
            }
            else
            {
                JsonValue extra = JsonValue::MakeObject();
                extra.Set("argument", JsonValue::String(std::string(arg)));
                return CliError("unknown_argument", std::move(extra));
            }
        }

        ArchTree tree;
        if (!LoadTreeForCli(cachePath, tree)) return 1;

        JsonValue res;
        if (qcmd == "summary")
        {
            res = QuerySummary(tree, includeTests);
        }
        else if (qcmd == "nodes")
        {
            res = QueryNodes(tree, prefix, role, depth, leafOnly, includeTests);
        }
        else if (qcmd == "cycles")
        {
            if (level != "top" && level != "leaf") return CliError("invalid_level");
            res = QueryCycles(tree, level, summaryOnly, maxEdges, includeTests);
        }
        else if (qcmd == "deps" || qcmd == "api" || qcmd == "impact")
        {
            if (nodeArg.empty())
            {
                JsonValue extra = JsonValue::MakeObject();
                extra.Set("subcommand", JsonValue::String(std::string(qcmd)));
                return CliError("missing_node", std::move(extra));
            }
            std::string resolved;
            std::vector<std::string> suggestions;
            if (!ResolveNodeId(tree, nodeArg, resolved, suggestions))
            {
                JsonValue extra = JsonValue::MakeObject();
                extra.Set("query", JsonValue::String(nodeArg));
                JsonValue sArr = JsonValue::MakeArray();
                for (const auto& s : suggestions) sArr.Push(JsonValue::String(s));
                extra.Set("suggestions", std::move(sArr));
                return CliError("unknown_node", std::move(extra));
            }
            if (qcmd == "deps")
            {
                if (direction != "both" && direction != "out" && direction != "in") return CliError("invalid_direction");
                res = QueryDeps(tree, resolved, leafLevel, direction, limit, crossLayerOnly, allSymbols, includeTests);
            }
            else if (qcmd == "api")
            {
                res = QueryApi(tree, resolved, filterText, kind, full);
            }
            else
            {
                res = QueryImpact(tree, resolved, maxDepth, includeTests);
            }
        }
        else
        {
            JsonValue extra = JsonValue::MakeObject();
            extra.Set("subcommand", JsonValue::String(std::string(qcmd)));
            return CliError("unknown_query", std::move(extra));
        }

        const std::string out = DumpJson(res, true);
        std::printf("%s\n", out.c_str());
        return 0;
    }

    int CmdDiff(int argc, char** argv)
    {
        std::string cachePath = kDefaultCachePath;
        std::string basePath;
        std::string level = "leaf";
        bool includeTests = false;
        bool failOnBreaking = false;

        for (int i = 2; i < argc; ++i)
        {
            std::string_view arg = argv[i];
            if (arg == "-h" || arg == "--help") { PrintUsage(); return 0; }
            else if (arg == "--cache") { if (!RequireValue(argc, argv, i, cachePath, arg)) return 1; }
            else if (arg == "--level") { if (!RequireValue(argc, argv, i, level, arg)) return 1; }
            else if (arg == "--include-tests") { includeTests = true; }
            else if (arg == "--fail-on-breaking") { failOnBreaking = true; }
            else if (!arg.starts_with("-") && basePath.empty()) { basePath = std::string(arg); }
            else
            {
                JsonValue extra = JsonValue::MakeObject();
                extra.Set("argument", JsonValue::String(std::string(arg)));
                return CliError("unknown_argument", std::move(extra));
            }
        }

        if (basePath.empty()) return CliError("missing_base_cache");
        if (level != "top" && level != "leaf") return CliError("invalid_level");

        ArchTree curTree, baseTree;
        if (!LoadTreeForCli(cachePath, curTree)) return 1;
        if (!LoadTreeForCli(basePath, baseTree)) return 1;

        JsonValue res = ComputeArchDiff(curTree, baseTree, level, includeTests);
        const std::string out = DumpJson(res, true);
        std::printf("%s\n", out.c_str());

        if (failOnBreaking)
        {
            if (const auto* s = res.Find("summary"))
            {
                const auto remApi = s->Find("removed_api") ? s->Find("removed_api")->AsInt() : 0;
                const auto chgApi = s->Find("changed_api") ? s->Find("changed_api")->AsInt() : 0;
                const auto addCyc = s->Find("added_cycles") ? s->Find("added_cycles")->AsInt() : 0;
                if (remApi > 0 || chgApi > 0 || addCyc > 0) return 1;
            }
        }
        return 0;
    }

    int CmdCheck(int argc, char** argv)
    {
        std::string cachePath = kDefaultCachePath;
        std::string rulesPath;
        bool dumpRules = false;
        bool includeTests = false;

        for (int i = 2; i < argc; ++i)
        {
            std::string_view arg = argv[i];
            if (arg == "-h" || arg == "--help") { PrintUsage(); return 0; }
            else if (arg == "--cache") { if (!RequireValue(argc, argv, i, cachePath, arg)) return 1; }
            else if (arg == "--rules") { if (!RequireValue(argc, argv, i, rulesPath, arg)) return 1; }
            else if (arg == "--dump-rules") { dumpRules = true; }
            else if (arg == "--include-tests") { includeTests = true; }
            else
            {
                JsonValue extra = JsonValue::MakeObject();
                extra.Set("argument", JsonValue::String(std::string(arg)));
                return CliError("unknown_argument", std::move(extra));
            }
        }

        std::optional<JsonValue> rulesOverride;
        if (!LoadRulesFile(rulesPath, rulesOverride)) return 1;

        if (dumpRules)
        {
            JsonValue eff = DefaultArchRulesJson();
            if (rulesOverride.has_value())
            {
                for (const auto& [k, v] : rulesOverride->ObjVal) eff.Set(k, v);
            }
            const std::string out = DumpJson(eff, true);
            std::printf("%s\n", out.c_str());
            return 0;
        }

        ArchTree tree;
        if (!LoadTreeForCli(cachePath, tree)) return 1;

        JsonValue res = CheckArchRules(tree, rulesOverride.has_value() ? &*rulesOverride : nullptr, includeTests);
        const std::string out = DumpJson(res, true);
        std::printf("%s\n", out.c_str());
        const bool ok = res.Find("ok") && res.Find("ok")->BoolVal;
        return ok ? 0 : 1;
    }
} // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        PrintUsage();
        return 1;
    }
    const std::string_view cmd = argv[1];
    if (cmd == "-h" || cmd == "--help") { PrintUsage(); return 0; }
    if (cmd == "extract") return CmdExtract(argc, argv);
    if (cmd == "html") return CmdHtml(argc, argv);
    if (cmd == "query") return CmdQuery(argc, argv);
    if (cmd == "diff") return CmdDiff(argc, argv);
    if (cmd == "check") return CmdCheck(argc, argv);

    JsonValue extra = JsonValue::MakeObject();
    extra.Set("command", JsonValue::String(std::string(cmd)));
    return CliError("unknown_command", std::move(extra));
}
