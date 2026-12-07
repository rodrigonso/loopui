#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace LoopUIArch
{
    struct RawEdgeKey
    {
        std::string SrcFile;
        std::uint32_t Line = 0;
        std::uint32_t Col = 0;
        std::string DstUsr;

        bool operator==(const RawEdgeKey& o) const = default;
    };

    struct RawEdgeKeyHash
    {
        std::size_t operator()(const RawEdgeKey& k) const noexcept
        {
            std::size_t h = std::hash<std::string>{}(k.SrcFile);
            auto mix = [&](std::size_t v) {
                h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
            };
            mix(std::hash<std::uint32_t>{}(k.Line));
            mix(std::hash<std::uint32_t>{}(k.Col));
            mix(std::hash<std::string>{}(k.DstUsr));
            return h;
        }
    };

    struct RawEdgeVal
    {
        std::string SrcNs;
        std::string Kind;
    };

    struct UsrOwner
    {
        std::string File;
        std::string Ns;
        std::string Name;
        bool IsDef = false;
        std::string DefFile;
    };

    struct ApiDecl
    {
        std::string File;
        std::string Ns;
        std::string Name;
        std::string Kind;
        std::string Sig;
        bool IsDef = false;
    };

    struct RawGraph
    {
        std::unordered_map<RawEdgeKey, RawEdgeVal, RawEdgeKeyHash> Edges;
        std::unordered_map<std::string, UsrOwner> Owners;
        std::unordered_map<std::string, ApiDecl> Api;
        std::unordered_map<std::string, std::string> DefFiles;
    };

    struct ExtractOptions
    {
        std::filesystem::path RepoRoot;
        std::filesystem::path BuildDir;
        std::string Config = "Debug";
        std::filesystem::path CompDbPath;
        std::string Scope = "all";
        bool IncludeOs = false;
        bool SkipBodies = false;
        int Workers = 0;
    };

    struct ExtractStats
    {
        int TotalTUs = 0;
        int FailedTUs = 0;
        int TUsWithDiagnostics = 0;
        double ElapsedSec = 0.0;
    };

    inline bool IsBackendDirName(std::string_view part)
    {
        return part == "win32" || part == "macos" || part == "d3d11" || part == "metal" ||
               part == "wic" || part == "imageio" || part == "winhttp" || part == "nsurlsession";
    }

    inline bool IsBackendPath(std::string_view relPath)
    {
        if (relPath == "loopui/win32.h" || relPath == "loopui/macos.h") return true;
        std::size_t pos = 0;
        while (pos < relPath.size())
        {
            const std::size_t slash = relPath.find('/', pos);
            const std::string_view part = (slash == std::string_view::npos)
                ? relPath.substr(pos)
                : relPath.substr(pos, slash - pos);
            if (IsBackendDirName(part)) return true;
            if (slash == std::string_view::npos) break;
            pos = slash + 1;
        }
        return false;
    }

    inline bool IsInternalFile(std::string_view relPath)
    {
        return relPath.ends_with("_internal.h") || relPath.ends_with("_internal.cpp") ||
               relPath.find("/internal/") != std::string_view::npos;
    }

    inline bool IsInternalSymbol(std::string_view relPath, std::string_view ns)
    {
        if (IsInternalFile(relPath)) return true;
        std::size_t pos = 0;
        while (pos < ns.size())
        {
            const std::size_t sep = ns.find("::", pos);
            const std::string_view part = (sep == std::string_view::npos)
                ? ns.substr(pos)
                : ns.substr(pos, sep - pos);
            if (part == "Internal" || part == "Backend" || part.ends_with("Internal")) return true;
            if (sep == std::string_view::npos) break;
            pos = sep + 2;
        }
        return false;
    }

    bool ExtractGraph(const ExtractOptions& opts, RawGraph& outGraph, ExtractStats& outStats, std::string& err);
    bool SaveCache(const std::filesystem::path& path, const RawGraph& graph, std::string& err);
    bool LoadCache(const std::filesystem::path& path, RawGraph& outGraph, std::string& err);

    bool ReadTextFile(const std::filesystem::path& path, std::string& out, std::string& err);
    bool WriteTextFile(const std::filesystem::path& path, std::string_view text, std::string& err);
}
