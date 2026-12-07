#pragma once

#include "tools/arch/extract.h"
#include "tools/arch/json.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace LoopUIArch
{
    struct ApiItem
    {
        std::string Name;
        std::string Kind;
        std::string Sig;
    };

    struct TreeNode
    {
        std::string Id;
        std::string Label;
        std::string Parent;
        std::string Top;
        int Depth = 0;
        bool IsCore = false;
        bool IsUtil = false;
        bool IsTest = false;
        bool IsBackend = false;
        bool IsInternal = false;
        std::string Role;
        std::vector<std::string> Children;
        std::vector<ApiItem> Api;
    };

    struct LeafEdge
    {
        std::string From;
        std::string To;
        int Refs = 0;
        int Calls = 0;
        int InternalRefs = 0;
        int InternalFileRefs = 0;
        int UniqueSymbols = 0;
        std::vector<std::string> SampleSymbols;
        std::vector<std::string> InternalSymbols;
        std::vector<std::string> InternalFileSymbols;
        std::vector<std::string> AllSymbols;
    };

    struct ArchTree
    {
        std::map<std::string, TreeNode> Nodes;
        std::vector<std::string> Roots;
        std::vector<LeafEdge> LeafEdges;
    };

    ArchTree BuildHierarchy(const RawGraph& raw, bool compact = false);

    bool ResolveNodeId(const ArchTree& tree, std::string_view query,
                       std::string& outResolved, std::vector<std::string>& outSuggestions);

    JsonValue QuerySummary(const ArchTree& tree, bool includeTests = false);
    JsonValue QueryNodes(const ArchTree& tree,
                         std::string_view prefix,
                         std::string_view role,
                         std::optional<int> depth,
                         bool leafOnly,
                         bool includeTests);
    JsonValue QueryDeps(const ArchTree& tree,
                        const std::string& nodeId,
                        bool leafLevel,
                        std::string_view direction,
                        std::optional<int> limit,
                        bool crossLayerOnly,
                        bool allSymbols,
                        bool includeTests);
    JsonValue QueryApi(const ArchTree& tree,
                       const std::string& nodeId,
                       std::string_view filterText,
                       std::string_view kind,
                       bool full);
    JsonValue QueryImpact(const ArchTree& tree,
                          const std::string& nodeId,
                          int maxDepth,
                          bool includeTests);
    JsonValue QueryCycles(const ArchTree& tree,
                          std::string_view level,
                          bool summaryOnly,
                          std::optional<int> maxEdges,
                          bool includeTests);

    JsonValue ComputeArchDiff(const ArchTree& curTree,
                              const ArchTree& baseTree,
                              std::string_view level = "leaf",
                              bool includeTests = false);

    JsonValue DefaultArchRulesJson();
    JsonValue CheckArchRules(const ArchTree& tree,
                             const JsonValue* rulesOverride,
                             bool includeTests = false,
                             const std::filesystem::path& repoRoot = {});

    std::string FormatHtml(const RawGraph& curRaw,
                           const RawGraph* baseRaw,
                           std::string_view baseLabel,
                           std::string_view viewerTemplate);

    std::string FormatApiMarkdown(const RawGraph& raw,
                                  const std::filesystem::path& repoRoot = {});
}
