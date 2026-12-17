#include "tools/arch/graph.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <functional>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace LoopUIArch
{
    namespace
    {
        std::string ToLowerAscii(std::string_view s)
        {
            std::string out(s);
            for (char& c : out)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        std::vector<std::string> SplitBy(std::string_view s, std::string_view delim)
        {
            std::vector<std::string> out;
            std::size_t pos = 0;
            while (pos <= s.size())
            {
                const std::size_t idx = s.find(delim, pos);
                if (idx == std::string_view::npos)
                {
                    out.emplace_back(s.substr(pos));
                    break;
                }
                out.emplace_back(s.substr(pos, idx - pos));
                pos = idx + delim.size();
            }
            return out;
        }

        std::string PathStem(std::string_view relPath)
        {
            const std::size_t slash = relPath.rfind('/');
            std::string_view base = (slash == std::string_view::npos) ? relPath : relPath.substr(slash + 1);
            const std::size_t dot = base.rfind('.');
            if (dot != std::string_view::npos && dot > 0) base = base.substr(0, dot);
            return std::string(base);
        }

        int ApiKindOrder(std::string_view kind)
        {
            if (kind == "struct" || kind == "class" || kind == "union") return 0;
            if (kind == "enum") return 1;
            if (kind == "alias") return 2;
            if (kind == "const") return 3;
            if (kind == "fn") return 4;
            return 9;
        }

        bool IsDescendantOrSelf(std::string_view nodeId, std::string_view ancestorId)
        {
            return nodeId == ancestorId ||
                   (nodeId.size() > ancestorId.size() &&
                    nodeId.starts_with(ancestorId) &&
                    nodeId[ancestorId.size()] == '/');
        }

        void MergeSamples(std::vector<std::string>& dst, const std::vector<std::string>& src, std::size_t limit = 6)
        {
            for (const auto& sym : src)
            {
                if (dst.size() >= limit) return;
                if (std::find(dst.begin(), dst.end(), sym) == dst.end())
                    dst.push_back(sym);
            }
        }

        void MergeSampleOne(std::vector<std::string>& dst, const std::string& sym, std::size_t limit = 5)
        {
            if (dst.size() >= limit) return;
            if (std::find(dst.begin(), dst.end(), sym) == dst.end())
                dst.push_back(sym);
        }

        std::string TruncateSig(const std::string& sig, std::size_t maxItems = 16, std::string_view hint = "")
        {
            if (sig.size() < 4 || !sig.ends_with(" }")) return sig;
            const std::size_t brace = sig.find("{ ");
            if (brace == std::string::npos || brace + 4 > sig.size()) return sig;
            const std::string_view inner(sig.data() + brace + 2, sig.size() - brace - 4);
            if (inner.empty()) return sig;
            const std::string_view sep = (inner.find("; ") != std::string_view::npos) ? "; " : ", ";
            std::vector<std::string> parts = SplitBy(inner, sep);
            if (parts.size() <= maxItems) return sig;
            const std::size_t extra = parts.size() - maxItems;
            std::string out = sig.substr(0, brace) + "{ ";
            for (std::size_t i = 0; i < maxItems; ++i)
            {
                if (i > 0) out += sep;
                out += parts[i];
            }
            out += std::string(sep) + "+" + std::to_string(extra) + " more" + std::string(hint) + " }";
            return out;
        }

        std::string CleanSubNs(std::string_view ns, std::string_view prefix)
        {
            if (ns.empty()) return {};
            std::vector<std::string> parts;
            for (auto& p : SplitBy(ns, "::"))
            {
                if (!p.empty() && p != "(anon)") parts.push_back(std::move(p));
            }
            while (parts.size() > 1 && (parts.back() == "Internal" || parts.back() == "Backend"))
                parts.pop_back();
            if (parts.size() >= 2 && parts[0] == prefix) return parts[1];
            return {};
        }

        bool IsUtilNode(std::string_view nid)
        {
            for (std::string_view u : { "platform/crash", "platform/logging", "platform/os_helpers" })
            {
                if (IsDescendantOrSelf(nid, u)) return true;
            }
            return false;
        }

        std::string ClassifyRole(std::string_view nid, std::string_view label, std::string_view topId,
                                 bool isUtil, bool isBackend)
        {
            if (isBackend) return "backend";
            if (topId == "entry" || topId == "apps" || topId == "tests" || topId == "harness") return "app";
            if (label.find("Internal") != std::string_view::npos ||
                ToLowerAscii(nid).find("internal") != std::string::npos)
                return "internal";
            if (topId == "core" || isUtil) return "utility";
            if (topId == "ui" && IsDescendantOrSelf(nid, "ui/components")) return "component";
            return "contract";
        }

        std::vector<std::pair<std::string, std::string>> MapHierarchy(std::string_view relPath, std::string_view ns)
        {
            if (relPath == "<OS>") return { { "OS", "OS" } };

            const std::vector<std::string> parts = SplitBy(relPath, "/");
            std::string stem = PathStem(relPath);
            if (stem != "_internal" && stem.ends_with("_internal"))
                stem.resize(stem.size() - 9);

            if (!parts.empty() && parts[0] == "loopui" && parts.size() >= 2)
            {
                const std::string& layer = parts[1];
                if (layer == "entry.cpp" || layer == "entry_internal.h") return { { "entry", "entry" } };
                if (layer == "core")
                {
                    if (parts.size() >= 3 && parts[2] == "types")
                        return { { "core", "core" }, { "core/types", "types" }, { "core/types/" + stem, stem } };
                    if (parts.size() >= 3 && parts[2] == "memory")
                    {
                        for (std::size_t i = 3; i < parts.size(); ++i)
                        {
                            if (IsBackendDirName(parts[i]))
                                return { { "core", "core" }, { "core/memory", "memory" }, { "core/memory/" + parts[i], parts[i] + " [backend]" } };
                        }
                        return { { "core", "core" }, { "core/memory", "memory" }, { "core/memory/contract", "memory" } };
                    }
                    return { { "core", "core" }, { "core/" + stem, stem } };
                }
                if (layer == "platform" && parts.size() >= 3)
                {
                    const std::string& cap = parts[2];
                    std::vector<std::pair<std::string, std::string>> chain = {
                        { "platform", "platform" },
                        { "platform/" + cap, cap },
                    };
                    std::string backendDir;
                    for (std::size_t i = 3; i < parts.size(); ++i)
                    {
                        if (IsBackendDirName(parts[i])) { backendDir = parts[i]; break; }
                    }
                    if (!backendDir.empty())
                    {
                        chain.emplace_back("platform/" + cap + "/" + backendDir, backendDir + " [backend]");
                    }
                    else
                    {
                        if (cap == "renderer" && (stem == "types" || stem == "path" || stem == "text"))
                        {
                            chain.emplace_back("platform/renderer/" + stem, stem);
                        }
                        else if (cap == "renderer" && parts.size() >= 4 && parts[3] == "internal")
                        {
                            chain.emplace_back("platform/renderer/internal", "internal");
                            std::string subNs = CleanSubNs(ns, "Renderer");
                            std::string leafLbl = (!subNs.empty() && subNs != "PathInternal") ? subNs : stem;
                            chain.emplace_back("platform/renderer/internal/" + leafLbl, leafLbl);
                        }
                        else
                        {
                            std::string subNs = (cap == "renderer") ? CleanSubNs(ns, "Renderer") : std::string{};
                            if (!subNs.empty() && subNs != "PathInternal")
                                chain.emplace_back("platform/" + cap + "/" + subNs, subNs);
                            else
                                chain.emplace_back("platform/" + cap + "/contract", cap + " (contract)");
                        }
                    }
                    return chain;
                }
                if (layer == "win32.h" || layer == "macos.h")
                {
                    return { { "platform", "platform" }, { "platform/os_helpers", "os_helpers [backend]" } };
                }
                if (layer == "host")
                {
                    return { { "host", "host" }, { "host/" + stem, stem } };
                }
                if (layer == "automation")
                {
                    return { { "automation", "automation" }, { "automation/" + stem, stem } };
                }
                if (layer == "ui")
                {
                    if (parts.size() >= 3 && parts[2] == "components")
                    {
                        std::string sub = "authoring";
                        if (parts.size() >= 4 &&
                            (parts[3] == "internal" || parts[3] == "primitives" || parts[3] == "controls" || parts[3] == "composites"))
                        {
                            sub = parts[3];
                        }
                        std::string leafLbl = CleanSubNs(ns, "UI");
                        if (leafLbl.empty()) leafLbl = stem;
                        if (sub == "composites" && parts.size() >= 5 && parts[4] == "internal")
                        {
                            return {
                                { "ui", "ui" },
                                { "ui/components", "components" },
                                { "ui/components/composites", "composites" },
                                { "ui/components/composites/internal", "internal" },
                                { "ui/components/composites/internal/" + leafLbl, leafLbl },
                            };
                        }
                        return {
                            { "ui", "ui" },
                            { "ui/components", "components" },
                            { "ui/components/" + sub, sub },
                            { "ui/components/" + sub + "/" + leafLbl, leafLbl },
                        };
                    }
                    if (parts.size() >= 3 && parts[2] == "input")
                        return { { "ui", "ui" }, { "ui/input", "input" }, { "ui/input/" + stem, stem } };
                    return { { "ui", "ui" }, { "ui/core", "core" }, { "ui/core/" + stem, stem } };
                }
                return { { "loopui", "loopui" }, { "loopui/" + layer, layer } };
            }

            if (!parts.empty() && parts[0] == "harness")
            {
                std::string sub = "core";
                if (parts.size() >= 2 &&
                    (parts[1] == "cli" || parts[1] == "win32" || parts[1] == "macos"))
                {
                    sub = parts[1];
                }
                return { { "harness", "harness" }, { "harness/" + sub, sub }, { "harness/" + sub + "/" + stem, stem } };
            }

            if (!parts.empty() && parts[0] == "examples" && parts.size() >= 2)
            {
                const std::string& app = parts[1];
                return { { "apps", "apps" }, { "apps/" + app, app }, { "apps/" + app + "/" + stem, stem } };
            }

            if (!parts.empty() && parts[0] == "templates")
                return { { "apps", "apps" }, { "apps/template", "template" } };

            if (!parts.empty() && parts[0] == "tests")
            {
                const std::string sub = (parts.size() >= 2) ? parts[1] : stem;
                return { { "tests", "tests" }, { "tests/" + sub, sub } };
            }

            const std::string first = parts.empty() ? std::string(relPath) : parts[0];
            return { { first, first } };
        }

        struct AggEdge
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
            std::vector<std::string> Symbols;
            bool HasAllSymbols = false;
        };

        std::vector<AggEdge> RollupEdges(const ArchTree& tree,
                                         const std::function<std::string(const std::string&)>& repFn,
                                         bool includeTests,
                                         bool includeAllSymbols = false)
        {
            std::map<std::pair<std::string, std::string>, AggEdge> agg;
            std::map<std::pair<std::string, std::string>, std::set<std::string>> symSets;

            for (const auto& e : tree.LeafEdges)
            {
                auto itF = tree.Nodes.find(e.From);
                auto itT = tree.Nodes.find(e.To);
                if (itF == tree.Nodes.end() || itT == tree.Nodes.end()) continue;
                if (!includeTests && (itF->second.IsTest || itT->second.IsTest)) continue;
                std::string s = repFn(e.From);
                std::string d = repFn(e.To);
                if (s.empty() || d.empty() || s == d) continue;

                auto key = std::make_pair(s, d);
                auto& rec = agg[key];
                if (rec.From.empty()) { rec.From = s; rec.To = d; }
                rec.Refs += e.Refs;
                rec.Calls += e.Calls;
                rec.InternalRefs += e.InternalRefs;
                rec.InternalFileRefs += e.InternalFileRefs;
                if (!e.AllSymbols.empty())
                {
                    auto& ss = symSets[key];
                    ss.insert(e.AllSymbols.begin(), e.AllSymbols.end());
                }
                else
                {
                    rec.UniqueSymbols += e.UniqueSymbols;
                }
                MergeSamples(rec.SampleSymbols, e.SampleSymbols, 6);
                MergeSamples(rec.InternalSymbols, e.InternalSymbols, 6);
                MergeSamples(rec.InternalFileSymbols, e.InternalFileSymbols, 6);
            }

            std::vector<AggEdge> out;
            out.reserve(agg.size());
            for (auto& [k, rec] : agg)
            {
                if (auto it = symSets.find(k); it != symSets.end())
                {
                    rec.UniqueSymbols = static_cast<int>(it->second.size());
                    if (includeAllSymbols)
                    {
                        rec.HasAllSymbols = true;
                        rec.Symbols.assign(it->second.begin(), it->second.end());
                    }
                }
                out.push_back(std::move(rec));
            }
            std::sort(out.begin(), out.end(), [](const AggEdge& a, const AggEdge& b) {
                if (a.Refs != b.Refs) return a.Refs > b.Refs;
                if (a.From != b.From) return a.From < b.From;
                return a.To < b.To;
            });
            return out;
        }

        JsonValue StringArrayJson(const std::vector<std::string>& vec)
        {
            JsonValue arr = JsonValue::MakeArray();
            arr.ArrVal.reserve(vec.size());
            for (const auto& s : vec) arr.Push(JsonValue::String(s));
            return arr;
        }

        JsonValue AggEdgeToJson(const AggEdge& e)
        {
            JsonValue obj = JsonValue::MakeObject();
            obj.Set("from", JsonValue::String(e.From));
            obj.Set("to", JsonValue::String(e.To));
            obj.Set("refs", JsonValue::Int(e.Refs));
            obj.Set("calls", JsonValue::Int(e.Calls));
            obj.Set("internal_refs", JsonValue::Int(e.InternalRefs));
            obj.Set("unique_symbols", JsonValue::Int(e.UniqueSymbols));
            obj.Set("sample_symbols", StringArrayJson(e.SampleSymbols));
            obj.Set("internal_symbols", StringArrayJson(e.InternalSymbols));
            if (e.HasAllSymbols) obj.Set("symbols", StringArrayJson(e.Symbols));
            return obj;
        }

        std::vector<std::vector<std::string>> FindSccs(const std::vector<AggEdge>& edges)
        {
            std::map<std::string, std::vector<std::string>> adj;
            std::set<std::string> verts;
            for (const auto& e : edges)
            {
                adj[e.From].push_back(e.To);
                verts.insert(e.From);
                verts.insert(e.To);
            }

            int index = 0;
            std::unordered_map<std::string, int> idx;
            std::unordered_map<std::string, int> low;
            std::vector<std::string> stack;
            std::unordered_set<std::string> onStack;
            std::vector<std::vector<std::string>> sccs;

            for (const auto& root : verts)
            {
                if (idx.count(root)) continue;
                std::vector<std::pair<std::string, std::size_t>> callStack;
                callStack.emplace_back(root, 0);
                idx[root] = low[root] = index++;
                stack.push_back(root);
                onStack.insert(root);

                while (!callStack.empty())
                {
                    auto& [v, ni] = callStack.back();
                    auto itAdj = adj.find(v);
                    const std::size_t deg = (itAdj != adj.end()) ? itAdj->second.size() : 0;
                    if (ni < deg)
                    {
                        const std::string w = itAdj->second[ni++];
                        if (!idx.count(w))
                        {
                            idx[w] = low[w] = index++;
                            stack.push_back(w);
                            onStack.insert(w);
                            callStack.emplace_back(w, 0);
                        }
                        else if (onStack.count(w))
                        {
                            if (idx[w] < low[v]) low[v] = idx[w];
                        }
                    }
                    else
                    {
                        const std::string finished = v;
                        callStack.pop_back();
                        if (!callStack.empty())
                        {
                            const std::string& parent = callStack.back().first;
                            if (low[finished] < low[parent]) low[parent] = low[finished];
                        }
                        if (low[finished] == idx[finished])
                        {
                            std::vector<std::string> comp;
                            while (true)
                            {
                                std::string w = std::move(stack.back());
                                stack.pop_back();
                                onStack.erase(w);
                                comp.push_back(w);
                                if (w == finished) break;
                            }
                            if (comp.size() > 1)
                            {
                                std::sort(comp.begin(), comp.end());
                                sccs.push_back(std::move(comp));
                            }
                        }
                    }
                }
            }

            std::sort(sccs.begin(), sccs.end(), [](const auto& a, const auto& b) {
                if (a.size() != b.size()) return a.size() > b.size();
                return a < b;
            });
            return sccs;
        }

        std::vector<ApiItem> CollectNodeApi(const ArchTree& tree, const std::string& nodeId)
        {
            std::set<std::tuple<std::string, std::string, std::string>> seen;
            std::vector<ApiItem> out;
            for (const auto& [nid, n] : tree.Nodes)
            {
                if (!IsDescendantOrSelf(nid, nodeId)) continue;
                for (const auto& item : n.Api)
                {
                    if (seen.emplace(item.Kind, item.Name, item.Sig).second)
                        out.push_back(item);
                }
            }
            std::sort(out.begin(), out.end(), [](const ApiItem& a, const ApiItem& b) {
                const int oa = ApiKindOrder(a.Kind), ob = ApiKindOrder(b.Kind);
                if (oa != ob) return oa < ob;
                if (a.Name != b.Name) return a.Name < b.Name;
                return a.Sig < b.Sig;
            });
            return out;
        }

        bool GlobMatch(std::string_view text, std::string_view pat)
        {
            std::size_t ti = 0, pi = 0, starIdx = std::string_view::npos, matchIdx = 0;
            while (ti < text.size())
            {
                if (pi < pat.size() && (pat[pi] == '?' || pat[pi] == text[ti]))
                {
                    ++ti;
                    ++pi;
                }
                else if (pi < pat.size() && pat[pi] == '*')
                {
                    starIdx = pi++;
                    matchIdx = ti;
                }
                else if (starIdx != std::string_view::npos)
                {
                    pi = starIdx + 1;
                    ti = ++matchIdx;
                }
                else
                {
                    return false;
                }
            }
            while (pi < pat.size() && pat[pi] == '*') ++pi;
            return pi == pat.size();
        }

        bool MatchesPattern(std::string_view nid, std::string_view pattern)
        {
            if (nid == pattern || GlobMatch(nid, pattern)) return true;
            if (pattern.ends_with("/*"))
            {
                const std::string_view base = pattern.substr(0, pattern.size() - 2);
                if (!base.empty() && base.find('*') == std::string_view::npos && base.find('?') == std::string_view::npos)
                    return IsDescendantOrSelf(nid, base);
            }
            if (pattern.find('*') == std::string_view::npos && pattern.find('?') == std::string_view::npos)
            {
                while (!pattern.empty() && pattern.back() == '/') pattern.remove_suffix(1);
                return !pattern.empty() && IsDescendantOrSelf(nid, pattern);
            }
            return false;
        }

        JsonValue TreeToJson(const ArchTree& tree)
        {
            JsonValue jNodes = JsonValue::MakeObject();
            jNodes.ObjVal.reserve(tree.Nodes.size());
            for (const auto& [nid, n] : tree.Nodes)
            {
                JsonValue jn = JsonValue::MakeObject();
                jn.Set("id", JsonValue::String(n.Id));
                jn.Set("label", JsonValue::String(n.Label));
                jn.Set("parent", n.Parent.empty() ? JsonValue::Null() : JsonValue::String(n.Parent));
                jn.Set("top", JsonValue::String(n.Top));
                jn.Set("depth", JsonValue::Int(n.Depth));
                jn.Set("isCore", JsonValue::Bool(n.IsCore));
                jn.Set("isUtil", JsonValue::Bool(n.IsUtil));
                jn.Set("isTest", JsonValue::Bool(n.IsTest));
                jn.Set("isBackend", JsonValue::Bool(n.IsBackend));
                jn.Set("isInternal", JsonValue::Bool(n.IsInternal));
                jn.Set("role", JsonValue::String(n.Role));
                jn.Set("children", StringArrayJson(n.Children));
                if (!n.Api.empty())
                {
                    JsonValue jApi = JsonValue::MakeArray();
                    jApi.ArrVal.reserve(n.Api.size());
                    for (const auto& item : n.Api)
                    {
                        JsonValue ja = JsonValue::MakeObject();
                        ja.Set("name", JsonValue::String(item.Name));
                        ja.Set("kind", JsonValue::String(item.Kind));
                        ja.Set("sig", JsonValue::String(item.Sig));
                        jApi.Push(std::move(ja));
                    }
                    jn.Set("api", std::move(jApi));
                }
                jNodes.ObjVal.emplace_back(nid, std::move(jn));
            }

            JsonValue jEdges = JsonValue::MakeArray();
            jEdges.ArrVal.reserve(tree.LeafEdges.size());
            for (const auto& e : tree.LeafEdges)
            {
                JsonValue je = JsonValue::MakeObject();
                je.Set("from", JsonValue::String(e.From));
                je.Set("to", JsonValue::String(e.To));
                je.Set("refs", JsonValue::Int(e.Refs));
                je.Set("calls", JsonValue::Int(e.Calls));
                je.Set("internal_refs", JsonValue::Int(e.InternalRefs));
                je.Set("unique_symbols", JsonValue::Int(e.UniqueSymbols));
                je.Set("sample_symbols", StringArrayJson(e.SampleSymbols));
                je.Set("internal_symbols", StringArrayJson(e.InternalSymbols));
                jEdges.Push(std::move(je));
            }

            JsonValue out = JsonValue::MakeObject();
            out.Set("nodes", std::move(jNodes));
            out.Set("roots", StringArrayJson(tree.Roots));
            out.Set("leafEdges", std::move(jEdges));
            return out;
        }

        JsonValue BuildNodeStatus(const ArchTree& curTree, const ArchTree& baseTree)
        {
            JsonValue leafDiff = ComputeArchDiff(curTree, baseTree, "leaf", false);

            std::vector<std::string> remNodes, addNodes;
            if (const auto* nObj = leafDiff.Find("nodes"))
            {
                if (const auto* r = nObj->Find("removed"))
                    for (const auto& x : r->ArrVal) remNodes.push_back(x.StrVal);
                if (const auto* a = nObj->Find("added"))
                    for (const auto& x : a->ArrVal) addNodes.push_back(x.StrVal);
            }

            std::vector<std::string> remLeaves, addLeaves;
            for (const auto& n : remNodes)
            {
                auto it = baseTree.Nodes.find(n);
                if (it == baseTree.Nodes.end() || it->second.Children.empty()) remLeaves.push_back(n);
            }
            for (const auto& n : addNodes)
            {
                auto it = curTree.Nodes.find(n);
                if (it == curTree.Nodes.end() || it->second.Children.empty()) addLeaves.push_back(n);
            }

            std::unordered_map<std::string, std::string> moveTargetOf;
            std::unordered_map<std::string, std::string> moveSourceOf;
            std::unordered_set<std::string> matchedRem, matchedAdd;

            auto lastStemLower = [](const std::string& nid) {
                const std::size_t slash = nid.rfind('/');
                return ToLowerAscii(slash == std::string::npos ? std::string_view(nid) : std::string_view(nid).substr(slash + 1));
            };

            std::unordered_map<std::string, std::vector<std::string>> addByStem;
            for (const auto& a : addLeaves) addByStem[lastStemLower(a)].push_back(a);

            for (const auto& r : remLeaves)
            {
                const std::string stem = lastStemLower(r);
                auto it = addByStem.find(stem);
                if (it == addByStem.end()) continue;
                std::vector<std::string> cands;
                for (const auto& a : it->second)
                    if (!matchedAdd.count(a)) cands.push_back(a);
                if (cands.size() == 1)
                {
                    moveTargetOf[r] = cands[0];
                    moveSourceOf[cands[0]] = r;
                    matchedRem.insert(r);
                    matchedAdd.insert(cands[0]);
                }
            }

            auto shortApiNames = [](const ArchTree& t, const std::string& nid) {
                std::unordered_set<std::string> names;
                auto it = t.Nodes.find(nid);
                if (it == t.Nodes.end()) return names;
                for (const auto& a : it->second.Api)
                {
                    if (a.Name.empty()) continue;
                    const std::size_t sep = a.Name.rfind("::");
                    names.insert(sep == std::string::npos ? a.Name : a.Name.substr(sep + 2));
                }
                return names;
            };

            for (const auto& r : remLeaves)
            {
                if (matchedRem.count(r)) continue;
                auto rSyms = shortApiNames(baseTree, r);
                if (rSyms.size() < 2) continue;
                double bestScore = 0.0;
                std::string bestAdd;
                for (const auto& a : addLeaves)
                {
                    if (matchedAdd.count(a)) continue;
                    auto aSyms = shortApiNames(curTree, a);
                    if (aSyms.empty()) continue;
                    std::size_t inter = 0;
                    for (const auto& s : rSyms)
                        if (aSyms.count(s)) ++inter;
                    const double denom = static_cast<double>(std::max<std::size_t>(1, std::min(rSyms.size(), aSyms.size())));
                    const double score = static_cast<double>(inter) / denom;
                    if (inter >= 2 && score >= 0.4 && score > bestScore)
                    {
                        bestScore = score;
                        bestAdd = a;
                    }
                }
                if (!bestAdd.empty())
                {
                    moveTargetOf[r] = bestAdd;
                    moveSourceOf[bestAdd] = r;
                    matchedRem.insert(r);
                    matchedAdd.insert(bestAdd);
                }
            }

            std::unordered_set<std::string> pureAdded, pureRemoved;
            for (const auto& n : addNodes) if (!matchedAdd.count(n)) pureAdded.insert(n);
            for (const auto& n : remNodes) if (!matchedRem.count(n)) pureRemoved.insert(n);

            std::unordered_map<std::string, int> outAddedCnt, outRemovedCnt, apiChgCnt;
            if (const auto* eObj = leafDiff.Find("edges"))
            {
                if (const auto* ea = eObj->Find("added"))
                    for (const auto& e : ea->ArrVal)
                        if (const auto* f = e.Find("from"); f && f->IsString()) ++outAddedCnt[f->StrVal];
                if (const auto* er = eObj->Find("removed"))
                    for (const auto& e : er->ArrVal)
                        if (const auto* f = e.Find("from"); f && f->IsString()) ++outRemovedCnt[f->StrVal];
            }
            if (const auto* apiObj = leafDiff.Find("api"))
            {
                for (const char* k : { "changed", "removed", "added" })
                {
                    if (const auto* arr = apiObj->Find(k))
                    {
                        for (const auto& item : arr->ArrVal)
                            if (const auto* nd = item.Find("node"); nd && nd->IsString()) ++apiChgCnt[nd->StrVal];
                    }
                }
            }

            auto buildSide = [&](const ArchTree& tree, bool isAfter) -> JsonValue {
                std::map<std::string, std::pair<std::string, std::string>> status;
                std::unordered_set<std::string> directChanged;

                for (const auto& [nid, _] : tree.Nodes)
                {
                    if (isAfter && pureAdded.count(nid))
                    {
                        status[nid] = { "A", "Added" };
                        directChanged.insert(nid);
                    }
                    else if (!isAfter && pureRemoved.count(nid))
                    {
                        status[nid] = { "D", "Deleted" };
                        directChanged.insert(nid);
                    }
                    else if (!isAfter && moveTargetOf.count(nid))
                    {
                        status[nid] = { "M", "Moved \xE2\x86\x92 " + moveTargetOf[nid] };
                        directChanged.insert(nid);
                    }
                    else if (isAfter && moveSourceOf.count(nid))
                    {
                        status[nid] = { "M", "Moved \xE2\x86\x90 " + moveSourceOf[nid] };
                        directChanged.insert(nid);
                    }
                    else if (curTree.Nodes.count(nid) && baseTree.Nodes.count(nid))
                    {
                        std::vector<std::string> reasons;
                        if (int c = apiChgCnt[nid]; c > 0)
                            reasons.push_back(std::to_string(c) + " API \xCE\x94");
                        const int da = outAddedCnt[nid], dr = outRemovedCnt[nid];
                        if (da > 0 || dr > 0)
                        {
                            std::string d;
                            if (da > 0) d += "+" + std::to_string(da);
                            if (da > 0 && dr > 0) d += "/";
                            if (dr > 0) d += "-" + std::to_string(dr);
                            reasons.push_back(d + " deps");
                        }
                        if (!reasons.empty())
                        {
                            std::string tip = "Modified: ";
                            for (std::size_t i = 0; i < reasons.size(); ++i)
                            {
                                if (i > 0) tip += ", ";
                                tip += reasons[i];
                            }
                            status[nid] = { "M", std::move(tip) };
                            directChanged.insert(nid);
                        }
                    }
                }

                std::map<std::string, int> childHits;
                for (const auto& nid : directChanged)
                {
                    auto it = tree.Nodes.find(nid);
                    std::string p = (it != tree.Nodes.end()) ? it->second.Parent : std::string{};
                    while (!p.empty())
                    {
                        ++childHits[p];
                        auto pit = tree.Nodes.find(p);
                        p = (pit != tree.Nodes.end()) ? pit->second.Parent : std::string{};
                    }
                }
                for (const auto& [pid, cnt] : childHits)
                {
                    if (!status.count(pid))
                    {
                        status[pid] = {
                            "M",
                            "Contains " + std::to_string(cnt) + " changed module" + (cnt != 1 ? "s" : ""),
                        };
                    }
                }

                JsonValue jMap = JsonValue::MakeObject();
                for (const auto& [nid, st] : status)
                {
                    JsonValue entry = JsonValue::MakeObject();
                    entry.Set("code", JsonValue::String(st.first));
                    entry.Set("tip", JsonValue::String(st.second));
                    jMap.Set(nid, std::move(entry));
                }
                return jMap;
            };

            JsonValue out = JsonValue::MakeObject();
            out.Set("before", buildSide(baseTree, false));
            out.Set("after", buildSide(curTree, true));
            return out;
        }
    }

    ArchTree BuildHierarchy(const RawGraph& raw, bool compact)
    {
        ArchTree tree;
        std::map<std::string, std::set<std::string>> childrenSets;

        auto ensureChain = [&](const std::vector<std::pair<std::string, std::string>>& chain) -> std::string {
            std::string parentId;
            const std::string& topId = chain[0].first;
            for (int depth = 0; depth < static_cast<int>(chain.size()); ++depth)
            {
                const auto& [nid, label] = chain[static_cast<std::size_t>(depth)];
                if (!tree.Nodes.count(nid))
                {
                    const bool isUtil = IsUtilNode(nid);
                    bool isBackend = label.find("[backend]") != std::string::npos;
                    if (!isBackend)
                    {
                        for (const auto& part : SplitBy(nid, "/"))
                            if (IsBackendDirName(part)) { isBackend = true; break; }
                    }
                    TreeNode node;
                    node.Id = nid;
                    node.Label = label;
                    node.Parent = parentId;
                    node.Top = topId;
                    node.Depth = depth;
                    node.IsCore = (topId == "core");
                    node.IsUtil = isUtil;
                    node.IsTest = (topId == "tests");
                    node.IsBackend = isBackend;
                    node.IsInternal = label.find("Internal") != std::string::npos ||
                                      ToLowerAscii(nid).find("internal") != std::string::npos;
                    node.Role = ClassifyRole(nid, label, topId, isUtil, isBackend);
                    tree.Nodes.emplace(nid, std::move(node));
                }
                if (!parentId.empty()) childrenSets[parentId].insert(nid);
                parentId = nid;
            }
            return chain.back().first;
        };

        struct TempEdge
        {
            int Refs = 0;
            int Calls = 0;
            int InternalRefs = 0;
            int InternalFileRefs = 0;
            std::set<std::string> Symbols;
            std::vector<std::string> SampleSymbols;
            std::vector<std::string> InternalSymbols;
            std::vector<std::string> InternalFileSymbols;
        };
        std::map<std::pair<std::string, std::string>, TempEdge> edgeData;

        std::vector<const std::pair<const RawEdgeKey, RawEdgeVal>*> sortedRawEdges;
        sortedRawEdges.reserve(raw.Edges.size());
        for (const auto& kv : raw.Edges) sortedRawEdges.push_back(&kv);
        std::sort(sortedRawEdges.begin(), sortedRawEdges.end(), [](const auto* a, const auto* b) {
            if (a->first.SrcFile != b->first.SrcFile) return a->first.SrcFile < b->first.SrcFile;
            if (a->first.Line != b->first.Line) return a->first.Line < b->first.Line;
            if (a->first.Col != b->first.Col) return a->first.Col < b->first.Col;
            return a->first.DstUsr < b->first.DstUsr;
        });

        const auto dirOf = [](std::string_view p) -> std::string_view {
            const std::size_t slash = p.rfind('/');
            return slash == std::string_view::npos ? std::string_view{} : p.substr(0, slash + 1);
        };
        const auto isLocalImpl = [&](std::string_view declPath, std::string_view defPath) {
            if (IsBackendPath(defPath)) return true;
            if (declPath.starts_with("loopui/") && !defPath.starts_with("loopui/")) return true;
            const std::string_view declDir = dirOf(declPath);
            const std::string_view defDir = dirOf(defPath);
            if (declDir == defDir) return true;
            if (!declDir.empty() && defDir.starts_with(declDir) &&
                defDir.substr(declDir.size()).starts_with("internal/"))
                return true;
            return false;
        };

        for (const auto* kv : sortedRawEdges)
        {
            const auto& key = kv->first;
            const auto& val = kv->second;
            auto itOwner = raw.Owners.find(key.DstUsr);
            if (itOwner == raw.Owners.end()) continue;
            const auto& owner = itOwner->second;

            auto srcChain = MapHierarchy(key.SrcFile, val.SrcNs);
            const std::string& dstFile = (!owner.DefFile.empty() && !isLocalImpl(owner.File, owner.DefFile))
                ? owner.DefFile
                : owner.File;
            auto dstChain = MapHierarchy(dstFile, owner.Ns);
            if (srcChain.back().first == dstChain.back().first) continue;

            const std::string srcId = ensureChain(srcChain);
            const std::string dstId = ensureChain(dstChain);
            auto& rec = edgeData[{ srcId, dstId }];
            ++rec.Refs;
            if (val.Kind == "call") ++rec.Calls;

            const std::string symLabel = owner.Ns.empty() ? owner.Name : (owner.Ns + "::" + owner.Name);
            if (IsInternalSymbol(owner.File, owner.Ns))
            {
                ++rec.InternalRefs;
                MergeSampleOne(rec.InternalSymbols, symLabel, 5);
            }
            if (IsInternalFile(owner.File))
            {
                ++rec.InternalFileRefs;
                MergeSampleOne(rec.InternalFileSymbols, symLabel, 5);
            }
            if (rec.Symbols.insert(symLabel).second)
                MergeSampleOne(rec.SampleSymbols, symLabel, 5);
        }

        std::unordered_map<std::string, std::string> collapsedRemap;
        bool changed = true;
        while (changed)
        {
            changed = false;
            std::vector<std::string> ids;
            ids.reserve(tree.Nodes.size());
            for (const auto& [nid, _] : tree.Nodes) ids.push_back(nid);
            for (const auto& nid : ids)
            {
                auto it = tree.Nodes.find(nid);
                if (it == tree.Nodes.end() || it->second.Depth == 0) continue;
                auto& kids = childrenSets[nid];
                if (kids.size() == 1)
                {
                    const std::string onlyKid = *kids.begin();
                    if (childrenSets[onlyKid].empty())
                    {
                        collapsedRemap[onlyKid] = nid;
                        tree.Nodes.erase(onlyKid);
                        kids.clear();
                        changed = true;
                    }
                }
            }
        }

        auto resolveLeaf = [&](std::string lid) {
            for (auto it = collapsedRemap.find(lid); it != collapsedRemap.end(); it = collapsedRemap.find(lid))
                lid = it->second;
            return lid;
        };

        std::map<std::pair<std::string, std::string>, LeafEdge> finalEdges;
        std::map<std::pair<std::string, std::string>, std::set<std::string>> edgeSymSets;

        for (const auto& [k, rec] : edgeData)
        {
            std::string rs = resolveLeaf(k.first);
            std::string rd = resolveLeaf(k.second);
            if (rs == rd) continue;
            auto fkey = std::make_pair(rs, rd);
            auto& dstRec = finalEdges[fkey];
            if (dstRec.From.empty()) { dstRec.From = rs; dstRec.To = rd; }
            dstRec.Refs += rec.Refs;
            dstRec.Calls += rec.Calls;
            dstRec.InternalRefs += rec.InternalRefs;
            dstRec.InternalFileRefs += rec.InternalFileRefs;
            edgeSymSets[fkey].insert(rec.Symbols.begin(), rec.Symbols.end());
            MergeSamples(dstRec.SampleSymbols, rec.SampleSymbols, 6);
            MergeSamples(dstRec.InternalSymbols, rec.InternalSymbols, 6);
            MergeSamples(dstRec.InternalFileSymbols, rec.InternalFileSymbols, 6);
        }

        for (auto& [k, dstRec] : finalEdges)
        {
            const auto& syms = edgeSymSets[k];
            dstRec.UniqueSymbols = static_cast<int>(syms.size());
            if (!compact) dstRec.AllSymbols.assign(syms.begin(), syms.end());
            tree.LeafEdges.push_back(std::move(dstRec));
        }
        std::sort(tree.LeafEdges.begin(), tree.LeafEdges.end(), [](const LeafEdge& a, const LeafEdge& b) {
            if (a.Refs != b.Refs) return a.Refs > b.Refs;
            if (a.From != b.From) return a.From < b.From;
            return a.To < b.To;
        });

        std::unordered_map<std::string, std::set<std::string>> defFilesByUsr;
        for (const auto& [effUsr, o] : raw.Owners)
        {
            if (o.IsDef && o.File != "<OS>" && !IsBackendPath(o.File))
            {
                std::string rawUsr = effUsr;
                const std::size_t sep = effUsr.find("::");
                if (sep != std::string::npos)
                {
                    std::string_view pfx(effUsr.data(), sep);
                    if (pfx.ends_with(".cpp") || pfx.ends_with(".cc") || pfx.ends_with(".cxx") || pfx.ends_with(".mm"))
                        rawUsr = effUsr.substr(sep + 2);
                }
                defFilesByUsr[rawUsr].insert(o.File);
            }
        }

        std::unordered_map<std::string, std::map<std::string, int>> nsFileCounts;
        for (const auto& [_, decl] : raw.Api)
        {
            if (!decl.Ns.empty() &&
                (decl.Kind == "fn" || decl.Kind == "enum" || decl.Kind == "alias") &&
                !IsBackendPath(decl.File))
            {
                ++nsFileCounts[decl.Ns][decl.File];
            }
        }

        std::map<std::string, std::map<std::tuple<std::string, std::string, std::string>, ApiItem>> apiByNode;
        for (const auto& [usr, decl] : raw.Api)
        {
            std::string effFile = decl.File;
            if (!IsBackendPath(decl.File))
            {
                if (auto it = defFilesByUsr.find(usr); it != defFilesByUsr.end())
                {
                    std::vector<std::string> cppDefs;
                    for (const auto& f : it->second)
                    {
                        if (f.ends_with(".cpp") || f.ends_with(".cc") || f.ends_with(".cxx") || f.ends_with(".mm"))
                            cppDefs.push_back(f);
                    }
                    if (cppDefs.size() == 1) effFile = cppDefs[0];
                }
                if (effFile == decl.File && (decl.Kind == "struct" || decl.Kind == "class") && !decl.Ns.empty())
                {
                    if (auto itNs = nsFileCounts.find(decl.Ns); itNs != nsFileCounts.end())
                    {
                        if (!itNs->second.count(decl.File) && !itNs->second.empty())
                        {
                            std::string bestFile;
                            int bestCnt = -1;
                            for (const auto& [f, c] : itNs->second)
                            {
                                if (c > bestCnt) { bestCnt = c; bestFile = f; }
                            }
                            if (!bestFile.empty()) effFile = bestFile;
                        }
                    }
                }
            }
            auto chain = MapHierarchy(effFile, decl.Ns);
            std::string targetId = resolveLeaf(chain.back().first);
            while (!tree.Nodes.count(targetId))
            {
                const std::size_t slash = targetId.rfind('/');
                if (slash == std::string::npos) break;
                targetId.resize(slash);
            }
            if (!tree.Nodes.count(targetId)) continue;
            const std::string fullName = decl.Ns.empty() ? decl.Name : (decl.Ns + "::" + decl.Name);
            const std::string outSig = compact ? TruncateSig(decl.Sig, 16) : decl.Sig;
            apiByNode[targetId][{ decl.Kind, fullName, outSig }] = ApiItem{ fullName, decl.Kind, outSig };
        }

        for (auto& [nid, node] : tree.Nodes)
        {
            if (auto it = childrenSets.find(nid); it != childrenSets.end())
                node.Children.assign(it->second.begin(), it->second.end());
            if (auto itApi = apiByNode.find(nid); itApi != apiByNode.end())
            {
                node.Api.reserve(itApi->second.size());
                for (auto& [_, item] : itApi->second) node.Api.push_back(item);
                std::sort(node.Api.begin(), node.Api.end(), [](const ApiItem& a, const ApiItem& b) {
                    const int oa = ApiKindOrder(a.Kind), ob = ApiKindOrder(b.Kind);
                    if (oa != ob) return oa < ob;
                    if (a.Name != b.Name) return a.Name < b.Name;
                    return a.Sig < b.Sig;
                });
            }
            if (node.Parent.empty()) tree.Roots.push_back(nid);
        }
        std::sort(tree.Roots.begin(), tree.Roots.end());
        return tree;
    }

    bool ResolveNodeId(const ArchTree& tree, std::string_view query,
                       std::string& outResolved, std::vector<std::string>& outSuggestions)
    {
        outResolved.clear();
        outSuggestions.clear();
        if (tree.Nodes.count(std::string(query)))
        {
            outResolved = std::string(query);
            return true;
        }
        const std::string qLow = ToLowerAscii(query);
        std::vector<std::string> exactCi, suffix, sub;
        const std::string suf = "/" + qLow;
        for (const auto& [nid, _] : tree.Nodes)
        {
            const std::string nLow = ToLowerAscii(nid);
            if (nLow == qLow) exactCi.push_back(nid);
            if (nLow.ends_with(suf)) suffix.push_back(nid);
            if (nLow.find(qLow) != std::string::npos) sub.push_back(nid);
        }
        if (exactCi.size() == 1) { outResolved = exactCi[0]; return true; }
        if (suffix.size() == 1) { outResolved = suffix[0]; return true; }
        const auto& src = !suffix.empty() ? suffix : sub;
        const std::size_t n = std::min<std::size_t>(src.size(), 12);
        outSuggestions.assign(src.begin(), src.begin() + static_cast<std::ptrdiff_t>(n));
        return false;
    }

    JsonValue QuerySummary(const ArchTree& tree, bool includeTests)
    {
        auto topEdges = RollupEdges(tree, [&](const std::string& id) { return tree.Nodes.at(id).Top; }, includeTests);
        auto topCycles = FindSccs(topEdges);
        auto leafEdges = RollupEdges(tree, [](const std::string& id) { return id; }, includeTests);
        auto leafCycles = FindSccs(leafEdges);

        JsonValue rootsInfo = JsonValue::MakeArray();
        for (const auto& r : tree.Roots)
        {
            const auto& rn = tree.Nodes.at(r);
            if (!includeTests && rn.IsTest) continue;
            int descCount = 0;
            for (const auto& [nid, _] : tree.Nodes)
                if (IsDescendantOrSelf(nid, r)) ++descCount;
            JsonValue ri = JsonValue::MakeObject();
            ri.Set("id", JsonValue::String(r));
            ri.Set("nodes", JsonValue::Int(descCount));
            ri.Set("direct_children", JsonValue::Int(static_cast<std::int64_t>(rn.Children.size())));
            ri.Set("api_symbols", JsonValue::Int(static_cast<std::int64_t>(CollectNodeApi(tree, r).size())));
            rootsInfo.Push(std::move(ri));
        }

        int totalNodes = 0, totalApi = 0;
        for (const auto& [_, n] : tree.Nodes)
        {
            if (includeTests || !n.IsTest)
            {
                ++totalNodes;
                totalApi += static_cast<int>(n.Api.size());
            }
        }

        JsonValue jTopEdges = JsonValue::MakeArray();
        for (const auto& e : topEdges)
        {
            JsonValue je = JsonValue::MakeObject();
            je.Set("from", JsonValue::String(e.From));
            je.Set("to", JsonValue::String(e.To));
            je.Set("refs", JsonValue::Int(e.Refs));
            je.Set("internal_refs", JsonValue::Int(e.InternalRefs));
            jTopEdges.Push(std::move(je));
        }

        JsonValue jTopCycles = JsonValue::MakeArray();
        for (const auto& c : topCycles) jTopCycles.Push(StringArrayJson(c));

        JsonValue out = JsonValue::MakeObject();
        out.Set("total_nodes", JsonValue::Int(totalNodes));
        out.Set("total_leaf_edges", JsonValue::Int(static_cast<std::int64_t>(leafEdges.size())));
        out.Set("total_api_symbols", JsonValue::Int(totalApi));
        out.Set("roots", std::move(rootsInfo));
        out.Set("top_edges", std::move(jTopEdges));
        out.Set("top_cycles", std::move(jTopCycles));
        out.Set("leaf_cycle_count", JsonValue::Int(static_cast<std::int64_t>(leafCycles.size())));
        return out;
    }

    JsonValue QueryNodes(const ArchTree& tree,
                         std::string_view prefix,
                         std::string_view role,
                         std::optional<int> depth,
                         bool leafOnly,
                         bool includeTests)
    {
        const std::string pLow = ToLowerAscii(prefix);
        JsonValue arr = JsonValue::MakeArray();
        for (const auto& [nid, n] : tree.Nodes)
        {
            if (!includeTests && n.IsTest) continue;
            if (!pLow.empty() && !ToLowerAscii(nid).starts_with(pLow)) continue;
            if (!role.empty() && n.Role != role) continue;
            if (depth.has_value() && n.Depth != *depth) continue;
            if (leafOnly && !n.Children.empty()) continue;

            JsonValue obj = JsonValue::MakeObject();
            obj.Set("id", JsonValue::String(nid));
            obj.Set("role", JsonValue::String(n.Role));
            obj.Set("top", JsonValue::String(n.Top));
            obj.Set("depth", JsonValue::Int(n.Depth));
            obj.Set("children", JsonValue::Int(static_cast<std::int64_t>(n.Children.size())));
            obj.Set("api_count", JsonValue::Int(static_cast<std::int64_t>(CollectNodeApi(tree, nid).size())));
            arr.Push(std::move(obj));
        }
        JsonValue out = JsonValue::MakeObject();
        out.Set("count", JsonValue::Int(static_cast<std::int64_t>(arr.ArrVal.size())));
        out.Set("nodes", std::move(arr));
        return out;
    }

    JsonValue QueryDeps(const ArchTree& tree,
                        const std::string& nodeId,
                        bool leafLevel,
                        std::string_view direction,
                        std::optional<int> limit,
                        bool crossLayerOnly,
                        bool allSymbols,
                        bool includeTests)
    {
        const auto& target = tree.Nodes.at(nodeId);
        std::vector<AggEdge> dependsOn, usedBy;

        if (leafLevel)
        {
            auto leafEdges = RollupEdges(tree, [](const std::string& id) { return id; }, includeTests, allSymbols);
            for (const auto& e : leafEdges)
            {
                if (IsDescendantOrSelf(e.From, nodeId) && !IsDescendantOrSelf(e.To, nodeId))
                    dependsOn.push_back(e);
                if (IsDescendantOrSelf(e.To, nodeId) && !IsDescendantOrSelf(e.From, nodeId))
                    usedBy.push_back(e);
            }
        }
        else
        {
            const int maxDepth = std::max(1, target.Depth);
            auto rep = [&](const std::string& nid) -> std::string {
                if (IsDescendantOrSelf(nid, nodeId)) return nodeId;
                std::string cur = nid;
                while (true)
                {
                    const auto& n = tree.Nodes.at(cur);
                    if (n.Parent.empty() || n.Depth <= maxDepth) break;
                    cur = n.Parent;
                }
                return cur;
            };
            auto edges = RollupEdges(tree, rep, includeTests, allSymbols);
            for (const auto& e : edges)
            {
                if (e.From == nodeId) dependsOn.push_back(e);
                if (e.To == nodeId) usedBy.push_back(e);
            }
        }

        if (crossLayerOnly)
        {
            auto filterCross = [&](std::vector<AggEdge>& vec) {
                vec.erase(std::remove_if(vec.begin(), vec.end(), [&](const AggEdge& e) {
                    return tree.Nodes.at(e.From).Top == tree.Nodes.at(e.To).Top;
                }), vec.end());
            };
            filterCross(dependsOn);
            filterCross(usedBy);
        }

        auto sliceToJson = [&](const std::vector<AggEdge>& vec) {
            const std::size_t n = limit.has_value()
                ? std::min<std::size_t>(vec.size(), static_cast<std::size_t>(std::max(0, *limit)))
                : vec.size();
            JsonValue arr = JsonValue::MakeArray();
            arr.ArrVal.reserve(n);
            for (std::size_t i = 0; i < n; ++i) arr.Push(AggEdgeToJson(vec[i]));
            return arr;
        };

        JsonValue res = JsonValue::MakeObject();
        res.Set("node", JsonValue::String(nodeId));
        res.Set("role", JsonValue::String(target.Role));
        res.Set("children", StringArrayJson(target.Children));
        res.Set("depends_on_count", JsonValue::Int(static_cast<std::int64_t>(dependsOn.size())));
        res.Set("used_by_count", JsonValue::Int(static_cast<std::int64_t>(usedBy.size())));
        if (direction == "both" || direction == "out") res.Set("depends_on", sliceToJson(dependsOn));
        if (direction == "both" || direction == "in") res.Set("used_by", sliceToJson(usedBy));
        return res;
    }

    JsonValue QueryApi(const ArchTree& tree,
                       const std::string& nodeId,
                       std::string_view filterText,
                       std::string_view kind,
                       bool full)
    {
        auto syms = CollectNodeApi(tree, nodeId);
        const std::string q = ToLowerAscii(filterText);

        JsonValue arr = JsonValue::MakeArray();
        for (const auto& s : syms)
        {
            if (!kind.empty() && s.Kind != kind) continue;
            if (!q.empty())
            {
                if (ToLowerAscii(s.Name).find(q) == std::string::npos &&
                    ToLowerAscii(s.Sig).find(q) == std::string::npos &&
                    s.Kind.find(q) == std::string::npos)
                {
                    continue;
                }
            }
            JsonValue obj = JsonValue::MakeObject();
            obj.Set("name", JsonValue::String(s.Name));
            obj.Set("kind", JsonValue::String(s.Kind));
            obj.Set("sig", JsonValue::String(full ? s.Sig : TruncateSig(s.Sig, 16, " (use --full)")));
            arr.Push(std::move(obj));
        }

        JsonValue out = JsonValue::MakeObject();
        out.Set("node", JsonValue::String(nodeId));
        out.Set("count", JsonValue::Int(static_cast<std::int64_t>(arr.ArrVal.size())));
        out.Set("symbols", std::move(arr));
        return out;
    }

    JsonValue QueryImpact(const ArchTree& tree,
                          const std::string& nodeId,
                          int maxDepth,
                          bool includeTests)
    {
        auto leafEdges = RollupEdges(tree, [](const std::string& id) { return id; }, includeTests);
        std::unordered_map<std::string, std::vector<std::pair<std::string, int>>> revAdj;
        for (const auto& e : leafEdges) revAdj[e.To].emplace_back(e.From, e.Refs);

        std::unordered_set<std::string> visited;
        std::vector<std::string> frontier;
        for (const auto& [nid, _] : tree.Nodes)
        {
            if (IsDescendantOrSelf(nid, nodeId))
            {
                visited.insert(nid);
                frontier.push_back(nid);
            }
        }

        JsonValue byHop = JsonValue::MakeObject();
        std::set<std::string> affectedLayers;
        int directCount = 0;
        int totalCount = 0;

        for (int hop = 1; hop <= maxDepth; ++hop)
        {
            std::map<std::string, int> nxt;
            for (const auto& cur : frontier)
            {
                auto it = revAdj.find(cur);
                if (it == revAdj.end()) continue;
                for (const auto& [dep, refs] : it->second)
                {
                    if (!visited.count(dep)) nxt[dep] += refs;
                }
            }
            if (nxt.empty()) break;

            std::vector<std::pair<std::string, int>> sorted(nxt.begin(), nxt.end());
            std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
                if (a.second != b.second) return a.second > b.second;
                return a.first < b.first;
            });

            std::vector<std::string> hopNodes;
            hopNodes.reserve(sorted.size());
            for (const auto& [dep, _] : sorted)
            {
                hopNodes.push_back(dep);
                visited.insert(dep);
                affectedLayers.insert(tree.Nodes.at(dep).Top);
            }
            if (hop == 1) directCount = static_cast<int>(hopNodes.size());
            totalCount += static_cast<int>(hopNodes.size());
            byHop.Set(std::to_string(hop), StringArrayJson(hopNodes));
            frontier = std::move(hopNodes);
        }

        std::vector<std::string> layers(affectedLayers.begin(), affectedLayers.end());
        JsonValue out = JsonValue::MakeObject();
        out.Set("node", JsonValue::String(nodeId));
        out.Set("direct_dependent_count", JsonValue::Int(directCount));
        out.Set("transitive_dependent_count", JsonValue::Int(totalCount));
        out.Set("affected_layers", StringArrayJson(layers));
        out.Set("by_hop", std::move(byHop));
        return out;
    }

    JsonValue QueryCycles(const ArchTree& tree,
                          std::string_view level,
                          bool summaryOnly,
                          std::optional<int> maxEdges,
                          bool includeTests)
    {
        auto rep = [&](const std::string& id) {
            return (level == "top") ? tree.Nodes.at(id).Top : id;
        };
        auto edges = RollupEdges(tree, rep, includeTests);
        auto sccs = FindSccs(edges);

        JsonValue arr = JsonValue::MakeArray();
        for (const auto& comp : sccs)
        {
            std::unordered_set<std::string> cset(comp.begin(), comp.end());
            std::vector<const AggEdge*> compEdges;
            for (const auto& e : edges)
            {
                if (cset.count(e.From) && cset.count(e.To)) compEdges.push_back(&e);
            }
            JsonValue item = JsonValue::MakeObject();
            item.Set("nodes", StringArrayJson(comp));
            item.Set("size", JsonValue::Int(static_cast<std::int64_t>(comp.size())));
            item.Set("edge_count", JsonValue::Int(static_cast<std::int64_t>(compEdges.size())));
            if (!summaryOnly)
            {
                const std::size_t n = maxEdges.has_value()
                    ? std::min<std::size_t>(compEdges.size(), static_cast<std::size_t>(std::max(0, *maxEdges)))
                    : compEdges.size();
                JsonValue jeArr = JsonValue::MakeArray();
                for (std::size_t i = 0; i < n; ++i)
                {
                    const auto* e = compEdges[i];
                    JsonValue je = JsonValue::MakeObject();
                    je.Set("from", JsonValue::String(e->From));
                    je.Set("to", JsonValue::String(e->To));
                    je.Set("refs", JsonValue::Int(e->Refs));
                    je.Set("sample_symbols", StringArrayJson(e->SampleSymbols));
                    jeArr.Push(std::move(je));
                }
                item.Set("edges", std::move(jeArr));
            }
            arr.Push(std::move(item));
        }

        JsonValue out = JsonValue::MakeObject();
        out.Set("level", JsonValue::String(std::string(level)));
        out.Set("cycle_count", JsonValue::Int(static_cast<std::int64_t>(arr.ArrVal.size())));
        out.Set("cycles", std::move(arr));
        return out;
    }

    JsonValue ComputeArchDiff(const ArchTree& curTree,
                              const ArchTree& baseTree,
                              std::string_view level,
                              bool includeTests)
    {
        auto filterNodes = [&](const ArchTree& t) {
            std::set<std::string> s;
            for (const auto& [nid, n] : t.Nodes)
                if (includeTests || !n.IsTest) s.insert(nid);
            return s;
        };
        const std::set<std::string> curNodes = filterNodes(curTree);
        const std::set<std::string> baseNodes = filterNodes(baseTree);

        std::vector<std::string> addedNodes, removedNodes;
        for (const auto& n : curNodes) if (!baseNodes.count(n)) addedNodes.push_back(n);
        for (const auto& n : baseNodes) if (!curNodes.count(n)) removedNodes.push_back(n);

        auto repCur = [&](const std::string& id) { return (level == "top") ? curTree.Nodes.at(id).Top : id; };
        auto repBase = [&](const std::string& id) { return (level == "top") ? baseTree.Nodes.at(id).Top : id; };
        auto curEdges = RollupEdges(curTree, repCur, includeTests);
        auto baseEdges = RollupEdges(baseTree, repBase, includeTests);

        std::map<std::pair<std::string, std::string>, const AggEdge*> curMap, baseMap;
        for (const auto& e : curEdges) curMap[{ e.From, e.To }] = &e;
        for (const auto& e : baseEdges) baseMap[{ e.From, e.To }] = &e;

        JsonValue jAddedEdges = JsonValue::MakeArray();
        JsonValue jRemovedEdges = JsonValue::MakeArray();
        struct ChangedEdge { std::string From, To; int BaseRefs, CurRefs, Delta; };
        std::vector<ChangedEdge> changedEdges;

        for (const auto& [k, e] : curMap)
        {
            auto bit = baseMap.find(k);
            if (bit == baseMap.end())
                jAddedEdges.Push(AggEdgeToJson(*e));
            else if (e->Refs != bit->second->Refs)
                changedEdges.push_back({ k.first, k.second, bit->second->Refs, e->Refs, e->Refs - bit->second->Refs });
        }
        for (const auto& [k, e] : baseMap)
        {
            if (!curMap.count(k)) jRemovedEdges.Push(AggEdgeToJson(*e));
        }
        std::sort(changedEdges.begin(), changedEdges.end(), [](const ChangedEdge& a, const ChangedEdge& b) {
            if (std::abs(a.Delta) != std::abs(b.Delta)) return std::abs(a.Delta) > std::abs(b.Delta);
            if (a.From != b.From) return a.From < b.From;
            return a.To < b.To;
        });
        JsonValue jChangedEdges = JsonValue::MakeArray();
        for (const auto& ce : changedEdges)
        {
            JsonValue obj = JsonValue::MakeObject();
            obj.Set("from", JsonValue::String(ce.From));
            obj.Set("to", JsonValue::String(ce.To));
            obj.Set("base_refs", JsonValue::Int(ce.BaseRefs));
            obj.Set("cur_refs", JsonValue::Int(ce.CurRefs));
            obj.Set("delta_refs", JsonValue::Int(ce.Delta));
            jChangedEdges.Push(std::move(obj));
        }

        auto curSccsVec = FindSccs(curEdges);
        auto baseSccsVec = FindSccs(baseEdges);
        std::set<std::vector<std::string>> curCycles(curSccsVec.begin(), curSccsVec.end());
        std::set<std::vector<std::string>> baseCycles(baseSccsVec.begin(), baseSccsVec.end());
        JsonValue jAddedCycles = JsonValue::MakeArray();
        JsonValue jRemovedCycles = JsonValue::MakeArray();
        for (const auto& c : curCycles) if (!baseCycles.count(c)) jAddedCycles.Push(StringArrayJson(c));
        for (const auto& c : baseCycles) if (!curCycles.count(c)) jRemovedCycles.Push(StringArrayJson(c));

        std::set<std::string> allNodes = curNodes;
        allNodes.insert(baseNodes.begin(), baseNodes.end());
        JsonValue jApiAdded = JsonValue::MakeArray();
        JsonValue jApiRemoved = JsonValue::MakeArray();
        JsonValue jApiChanged = JsonValue::MakeArray();

        static const std::vector<ApiItem> kEmptyApi;
        for (const auto& nid : allNodes)
        {
            auto itC = curTree.Nodes.find(nid);
            auto itB = baseTree.Nodes.find(nid);
            const auto& cList = (itC != curTree.Nodes.end()) ? itC->second.Api : kEmptyApi;
            const auto& bList = (itB != baseTree.Nodes.end()) ? itB->second.Api : kEmptyApi;

            using ApiKey = std::tuple<std::string, std::string, std::string>;
            std::set<ApiKey> cExact, bExact;
            for (const auto& a : cList) cExact.emplace(a.Kind, a.Name, a.Sig);
            for (const auto& a : bList) bExact.emplace(a.Kind, a.Name, a.Sig);

            std::vector<const ApiItem*> cOnly, bOnly;
            for (const auto& a : cList) if (!bExact.count({ a.Kind, a.Name, a.Sig })) cOnly.push_back(&a);
            for (const auto& a : bList) if (!cExact.count({ a.Kind, a.Name, a.Sig })) bOnly.push_back(&a);

            std::map<std::pair<std::string, std::string>, std::vector<const ApiItem*>> bByKn;
            for (const auto* b : bOnly) bByKn[{ b->Kind, b->Name }].push_back(b);

            std::set<ApiKey> matchedB;
            for (const auto* c : cOnly)
            {
                auto it = bByKn.find({ c->Kind, c->Name });
                if (it != bByKn.end() && it->second.size() == 1)
                {
                    const auto* b0 = it->second[0];
                    ApiKey bk{ b0->Kind, b0->Name, b0->Sig };
                    if (matchedB.insert(bk).second)
                    {
                        JsonValue obj = JsonValue::MakeObject();
                        obj.Set("node", JsonValue::String(nid));
                        obj.Set("kind", JsonValue::String(c->Kind));
                        obj.Set("name", JsonValue::String(c->Name));
                        obj.Set("old_sig", JsonValue::String(b0->Sig));
                        obj.Set("new_sig", JsonValue::String(c->Sig));
                        jApiChanged.Push(std::move(obj));
                        continue;
                    }
                }
                JsonValue obj = JsonValue::MakeObject();
                obj.Set("node", JsonValue::String(nid));
                obj.Set("kind", JsonValue::String(c->Kind));
                obj.Set("name", JsonValue::String(c->Name));
                obj.Set("sig", JsonValue::String(c->Sig));
                jApiAdded.Push(std::move(obj));
            }
            for (const auto* b : bOnly)
            {
                if (!matchedB.count({ b->Kind, b->Name, b->Sig }))
                {
                    JsonValue obj = JsonValue::MakeObject();
                    obj.Set("node", JsonValue::String(nid));
                    obj.Set("kind", JsonValue::String(b->Kind));
                    obj.Set("name", JsonValue::String(b->Name));
                    obj.Set("sig", JsonValue::String(b->Sig));
                    jApiRemoved.Push(std::move(obj));
                }
            }
        }

        JsonValue summary = JsonValue::MakeObject();
        summary.Set("added_nodes", JsonValue::Int(static_cast<std::int64_t>(addedNodes.size())));
        summary.Set("removed_nodes", JsonValue::Int(static_cast<std::int64_t>(removedNodes.size())));
        summary.Set("added_edges", JsonValue::Int(static_cast<std::int64_t>(jAddedEdges.ArrVal.size())));
        summary.Set("removed_edges", JsonValue::Int(static_cast<std::int64_t>(jRemovedEdges.ArrVal.size())));
        summary.Set("changed_edges", JsonValue::Int(static_cast<std::int64_t>(jChangedEdges.ArrVal.size())));
        summary.Set("added_cycles", JsonValue::Int(static_cast<std::int64_t>(jAddedCycles.ArrVal.size())));
        summary.Set("removed_cycles", JsonValue::Int(static_cast<std::int64_t>(jRemovedCycles.ArrVal.size())));
        summary.Set("added_api", JsonValue::Int(static_cast<std::int64_t>(jApiAdded.ArrVal.size())));
        summary.Set("removed_api", JsonValue::Int(static_cast<std::int64_t>(jApiRemoved.ArrVal.size())));
        summary.Set("changed_api", JsonValue::Int(static_cast<std::int64_t>(jApiChanged.ArrVal.size())));

        JsonValue jNodes = JsonValue::MakeObject();
        jNodes.Set("added", StringArrayJson(addedNodes));
        jNodes.Set("removed", StringArrayJson(removedNodes));

        JsonValue jEdges = JsonValue::MakeObject();
        jEdges.Set("added", std::move(jAddedEdges));
        jEdges.Set("removed", std::move(jRemovedEdges));
        jEdges.Set("changed", std::move(jChangedEdges));

        JsonValue jCycles = JsonValue::MakeObject();
        jCycles.Set("added", std::move(jAddedCycles));
        jCycles.Set("removed", std::move(jRemovedCycles));

        JsonValue jApi = JsonValue::MakeObject();
        jApi.Set("added", std::move(jApiAdded));
        jApi.Set("removed", std::move(jApiRemoved));
        jApi.Set("changed", std::move(jApiChanged));

        JsonValue out = JsonValue::MakeObject();
        out.Set("level", JsonValue::String(std::string(level)));
        out.Set("summary", std::move(summary));
        out.Set("nodes", std::move(jNodes));
        out.Set("edges", std::move(jEdges));
        out.Set("cycles", std::move(jCycles));
        out.Set("api", std::move(jApi));
        return out;
    }

    JsonValue DefaultArchRulesJson()
    {
        JsonValue layers = JsonValue::MakeArray();
        layers.Push(StringArrayJson({ "apps", "entry", "harness", "tests" }));
        layers.Push(StringArrayJson({ "automation" }));
        layers.Push(StringArrayJson({ "host" }));
        layers.Push(StringArrayJson({ "ui" }));
        layers.Push(StringArrayJson({ "platform" }));
        layers.Push(StringArrayJson({ "core" }));

        JsonValue forbidEdges = JsonValue::MakeArray();
        auto addForbid = [&](const char* from, const char* to, const char* reason) {
            JsonValue e = JsonValue::MakeObject();
            e.Set("from", JsonValue::String(from));
            e.Set("to", JsonValue::String(to));
            e.Set("reason", JsonValue::String(reason));
            forbidEdges.Push(std::move(e));
        };
        addForbid("ui/core/*", "ui/components/*", "UI core must not depend on components");
        addForbid("ui/input/*", "ui/components/*", "UI input must not depend on components");
        addForbid("ui/input/*", "ui/core/ui", "UI input actions must not depend on UI element context");
        addForbid("ui/components/authoring/*", "ui/components/primitives/*", "Component authoring must not depend on primitives");
        addForbid("ui/components/authoring/*", "ui/components/controls/*", "Component authoring must not depend on controls");
        addForbid("ui/components/authoring/*", "ui/components/composites/*", "Component authoring must not depend on composites");
        addForbid("ui/components/internal/*", "ui/components/primitives/*", "Component internals must not depend on primitives");
        addForbid("ui/components/internal/*", "ui/components/controls/*", "Component internals must not depend on controls");
        addForbid("ui/components/internal/*", "ui/components/composites/*", "Component internals must not depend on composites");
        addForbid("ui/components/primitives/*", "ui/components/controls/*", "Primitives must not depend on controls");
        addForbid("ui/components/primitives/*", "ui/components/composites/*", "Primitives must not depend on composites");
        addForbid("ui/components/controls/*", "ui/components/composites/*", "Controls must not depend on composites");
        addForbid("ui/*", "platform/renderer/internal/*", "UI must not depend on renderer internals");
        addForbid("host/*", "platform/renderer/internal/*", "Host must not depend on renderer internals");
        addForbid("automation/*", "platform/renderer/internal/*", "Automation must not depend on renderer internals");
        addForbid("harness/*", "platform/renderer/internal/*", "Harness must not depend on renderer internals");
        addForbid("apps/*", "platform/renderer/internal/*", "Apps must not depend on renderer internals");
        addForbid("host/*", "ui/components/internal/*", "Host must not depend on component internals");
        addForbid("host/*", "ui/components/composites/internal/*", "Host must not depend on composite internals");
        addForbid("automation/*", "ui/components/internal/*", "Automation must not depend on component internals");
        addForbid("automation/*", "ui/components/composites/internal/*", "Automation must not depend on composite internals");
        addForbid("harness/*", "ui/components/internal/*", "Harness must not depend on component internals");
        addForbid("harness/*", "ui/components/composites/internal/*", "Harness must not depend on composite internals");
        addForbid("apps/*", "ui/components/internal/*", "Apps must not depend on component internals");
        addForbid("apps/*", "ui/components/composites/internal/*", "Apps must not depend on composite internals");

        JsonValue cfg = JsonValue::MakeObject();
        cfg.Set("layer_order", std::move(layers));
        cfg.Set("forbid_backend_imports", JsonValue::Bool(true));
        cfg.Set("forbid_app_internals", JsonValue::Bool(true));
        cfg.Set("forbid_internal_crossings", JsonValue::Bool(false));
        cfg.Set("forbid_cycles", JsonValue::String("leaf"));
        cfg.Set("forbid_edges", std::move(forbidEdges));
        cfg.Set("umbrella_header", JsonValue::String("loopui/loopui.h"));
        cfg.Set("allow_exceptions", JsonValue::MakeArray());
        return cfg;
    }

    namespace
    {
        bool IsPublicLoopUIPath(std::string_view rel, std::string_view umbrellaRel, bool allowInc)
        {
            if (!rel.starts_with("loopui/"))
                return false;
            const bool validExt = rel.ends_with(".h") || (allowInc && rel.ends_with(".inc"));
            if (!validExt)
                return false;
            if (rel == umbrellaRel)
                return false;
            if (rel.ends_with("_internal.h") || rel.ends_with("_internals.h") ||
                rel.ends_with("_internal.inc") || rel.ends_with("_internals.inc"))
                return false;
            if (rel.find("/internal/") != std::string_view::npos)
                return false;
            if (IsBackendPath(rel))
                return false;
            static constexpr std::string_view kFrameworkInfra[] = {
                "loopui/pch.h", "loopui/pch_platform.h", "loopui/win32.h", "loopui/macos.h",
                "loopui/layering_assertions.h",
            };
            for (std::string_view ex : kFrameworkInfra)
                if (rel == ex) return false;
            return true;
        }

        bool IsPublicLoopUIHeader(std::string_view rel, std::string_view umbrellaRel = "loopui/loopui.h")
        {
            return IsPublicLoopUIPath(rel, umbrellaRel, false);
        }

        struct ParsedInclude
        {
            std::string Target;
            bool Angled = false;
        };

        bool ParseHeaderIncludes(const std::filesystem::path& filePath, std::vector<ParsedInclude>& out)
        {
            std::ifstream in(filePath, std::ios::binary);
            if (!in) return false;

            bool inBlockComment = false;
            std::string rawLine;
            while (std::getline(in, rawLine))
            {
                std::string line;
                line.reserve(rawLine.size());
                for (std::size_t i = 0; i < rawLine.size();)
                {
                    if (inBlockComment)
                    {
                        if (i + 1 < rawLine.size() && rawLine[i] == '*' && rawLine[i + 1] == '/')
                        {
                            inBlockComment = false;
                            i += 2;
                        }
                        else
                        {
                            ++i;
                        }
                    }
                    else if (i + 1 < rawLine.size() && rawLine[i] == '/' && rawLine[i + 1] == '/')
                    {
                        break;
                    }
                    else if (i + 1 < rawLine.size() && rawLine[i] == '/' && rawLine[i + 1] == '*')
                    {
                        inBlockComment = true;
                        i += 2;
                    }
                    else
                    {
                        line.push_back(rawLine[i++]);
                    }
                }

                std::size_t p = 0;
                while (p < line.size() && (line[p] == ' ' || line[p] == '\t' || line[p] == '\r')) ++p;
                if (p >= line.size() || line[p] != '#') continue;
                ++p;
                while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
                if (line.compare(p, 7, "include") != 0) continue;
                p += 7;
                while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
                if (p >= line.size()) continue;

                if (line[p] == '<' || line[p] == '"')
                {
                    const bool angled = (line[p] == '<');
                    const std::size_t end = line.find(angled ? '>' : '"', p + 1);
                    if (end != std::string::npos)
                    {
                        std::string target = line.substr(p + 1, end - p - 1);
                        for (char& ch : target)
                            if (ch == '\\') ch = '/';
                        out.push_back({ std::move(target), angled });
                    }
                }
            }
            return true;
        }

        std::string NormalizeIncludedHeader(const std::filesystem::path& repoRoot,
                                            std::string_view fromRel,
                                            const std::string& rawTarget)
        {
            namespace fs = std::filesystem;
            std::error_code ec;
            if (fs::is_regular_file(repoRoot / rawTarget, ec))
                return fs::path(rawTarget).lexically_normal().generic_string();

            const fs::path sibling = (fs::path(fromRel).parent_path() / rawTarget).lexically_normal();
            if (fs::is_regular_file(repoRoot / sibling, ec))
                return sibling.generic_string();

            return rawTarget;
        }

        void CheckUmbrellaHeader(const std::filesystem::path& repoRoot,
                                 const std::string& umbrellaRel,
                                 JsonValue& violations)
        {
            namespace fs = std::filesystem;
            std::error_code ec;
            if (umbrellaRel.empty()) return;

            auto addViolation = [&](const std::string& from, const std::string& to, std::string message) {
                JsonValue v = JsonValue::MakeObject();
                v.Set("rule", JsonValue::String("umbrella_header"));
                v.Set("from", JsonValue::String(from));
                if (!to.empty()) v.Set("to", JsonValue::String(to));
                v.Set("message", JsonValue::String(std::move(message)));
                violations.Push(std::move(v));
            };

            if (repoRoot.empty() || !fs::is_directory(repoRoot / "loopui", ec))
            {
                addViolation(umbrellaRel, "",
                    "Cannot verify umbrella header '" + umbrellaRel + "': repo root '" +
                    repoRoot.generic_string() + "' does not contain 'loopui/' (pass --repo-root DIR)");
                return;
            }

            const fs::path umbrellaPath = repoRoot / umbrellaRel;
            if (!fs::is_regular_file(umbrellaPath, ec))
            {
                addViolation(umbrellaRel, "", "Umbrella header '" + umbrellaRel + "' does not exist");
                return;
            }

            std::vector<ParsedInclude> directIncludes;
            if (!ParseHeaderIncludes(umbrellaPath, directIncludes)) return;

            std::set<std::string> included;
            std::set<std::string> visited;
            std::vector<std::string> worklist;

            for (const ParsedInclude& inc : directIncludes)
            {
                if (inc.Angled)
                {
                    addViolation(umbrellaRel, "<" + inc.Target + ">",
                        "Umbrella header '" + umbrellaRel + "' must not include system header <" + inc.Target + ">");
                    continue;
                }

                const std::string target = NormalizeIncludedHeader(repoRoot, umbrellaRel, inc.Target);
                if (!included.insert(target).second)
                {
                    addViolation(umbrellaRel, target,
                        "Umbrella header '" + umbrellaRel + "' includes '" + target + "' more than once");
                    continue;
                }

                if (!IsPublicLoopUIHeader(target, umbrellaRel))
                {
                    addViolation(umbrellaRel, target,
                        "Umbrella header '" + umbrellaRel + "' must not include non-public header '" + target + "'");
                }
                else if (!fs::is_regular_file(repoRoot / target, ec))
                {
                    addViolation(umbrellaRel, target,
                        "Umbrella header '" + umbrellaRel + "' includes missing header '" + target + "'");
                }
                else if (visited.insert(target).second)
                {
                    worklist.push_back(target);
                }
            }

            // Transitively inspect every header reachable from the umbrella so a public header
            // cannot silently pull internal, backend, or infrastructure headers into apps.
            std::set<std::pair<std::string, std::string>> reportedTransitive;
            for (std::size_t head = 0; head < worklist.size(); ++head)
            {
                const std::string cur = worklist[head];
                std::vector<ParsedInclude> childIncludes;
                if (!ParseHeaderIncludes(repoRoot / cur, childIncludes)) continue;

                for (const ParsedInclude& inc : childIncludes)
                {
                    if (inc.Angled && !inc.Target.starts_with("loopui/") && !fs::is_regular_file(repoRoot / inc.Target, ec))
                        continue;

                    const std::string target = NormalizeIncludedHeader(repoRoot, cur, inc.Target);
                    if (!IsPublicLoopUIPath(target, umbrellaRel, true))
                    {
                        if (reportedTransitive.insert({ cur, target }).second)
                        {
                            addViolation(cur, target,
                                "Public header '" + cur + "' reachable from '" + umbrellaRel +
                                "' must not include non-public header '" + target + "'");
                        }
                    }
                    else if (!fs::is_regular_file(repoRoot / target, ec))
                    {
                        if (reportedTransitive.insert({ cur, target }).second)
                        {
                            addViolation(cur, target,
                                "Public header '" + cur + "' reachable from '" + umbrellaRel +
                                "' includes missing header '" + target + "'");
                        }
                    }
                    else if (visited.insert(target).second)
                    {
                        worklist.push_back(target);
                    }
                }
            }

            std::vector<std::string> publicHeaders;
            for (fs::recursive_directory_iterator it(repoRoot / "loopui", ec), end; it != end && !ec; it.increment(ec))
            {
                if (!it->is_regular_file(ec)) continue;
                fs::path relPath = fs::relative(it->path(), repoRoot, ec);
                if (ec) continue;
                std::string rel = relPath.generic_string();
                if (IsPublicLoopUIHeader(rel, umbrellaRel))
                    publicHeaders.push_back(std::move(rel));
            }
            std::sort(publicHeaders.begin(), publicHeaders.end());
            for (const std::string& hdr : publicHeaders)
            {
                if (!included.count(hdr))
                {
                    addViolation(umbrellaRel, hdr,
                        "Umbrella header '" + umbrellaRel + "' is missing public header '" + hdr + "'");
                }
            }
        }
    }

    JsonValue CheckArchRules(const ArchTree& tree,
                             const JsonValue* rulesOverride,
                             bool includeTests,
                             const std::filesystem::path& repoRoot)
    {
        JsonValue cfg = DefaultArchRulesJson();
        if (rulesOverride && rulesOverride->IsObject())
        {
            for (const auto& [k, v] : rulesOverride->ObjVal) cfg.Set(k, v);
        }

        std::unordered_map<std::string, int> layerRank;
        if (const auto* lo = cfg.Find("layer_order"); lo && lo->IsArray())
        {
            for (int r = 0; r < static_cast<int>(lo->ArrVal.size()); ++r)
            {
                const auto& grp = lo->ArrVal[static_cast<std::size_t>(r)];
                if (!grp.IsArray()) continue;
                for (const auto& layer : grp.ArrVal)
                    if (layer.IsString()) layerRank[layer.StrVal] = r;
            }
        }

        const bool forbidBackend = cfg.Find("forbid_backend_imports") && cfg.Find("forbid_backend_imports")->BoolVal;
        const bool forbidAppInternals = cfg.Find("forbid_app_internals") && cfg.Find("forbid_app_internals")->BoolVal;
        const bool forbidInternal = cfg.Find("forbid_internal_crossings") && cfg.Find("forbid_internal_crossings")->BoolVal;
        const std::string forbidCycles = (cfg.Find("forbid_cycles") && cfg.Find("forbid_cycles")->IsString())
            ? cfg.Find("forbid_cycles")->StrVal
            : std::string("top");

        auto isExempt = [&](std::string_view src, std::string_view dst, std::string_view ruleName) -> bool {
            const auto* exArr = cfg.Find("allow_exceptions");
            if (!exArr || !exArr->IsArray()) return false;
            for (const auto& ex : exArr->ArrVal)
            {
                if (!ex.IsObject()) continue;
                if (const auto* r = ex.Find("rule"); r && r->IsString() && !r->StrVal.empty() && r->StrVal != ruleName)
                    continue;
                const std::string_view fPat = (ex.Find("from") && ex.Find("from")->IsString()) ? std::string_view(ex.Find("from")->StrVal) : "*";
                const std::string_view tPat = (ex.Find("to") && ex.Find("to")->IsString()) ? std::string_view(ex.Find("to")->StrVal) : "*";
                if (MatchesPattern(src, fPat) && MatchesPattern(dst, tPat)) return true;
            }
            return false;
        };

        auto leafEdges = RollupEdges(tree, [](const std::string& id) { return id; }, includeTests);
        JsonValue violations = JsonValue::MakeArray();

        for (const auto& e : leafEdges)
        {
            const auto& ns = tree.Nodes.at(e.From);
            const auto& nd = tree.Nodes.at(e.To);

            auto itRs = layerRank.find(ns.Top);
            auto itRd = layerRank.find(nd.Top);
            if (itRs != layerRank.end() && itRd != layerRank.end() && itRs->second > itRd->second)
            {
                if (!isExempt(e.From, e.To, "layer_order"))
                {
                    JsonValue v = JsonValue::MakeObject();
                    v.Set("rule", JsonValue::String("layer_order"));
                    v.Set("from", JsonValue::String(e.From));
                    v.Set("to", JsonValue::String(e.To));
                    v.Set("refs", JsonValue::Int(e.Refs));
                    v.Set("sample_symbols", StringArrayJson(e.SampleSymbols));
                    v.Set("message", JsonValue::String("Layer violation: '" + ns.Top + "' must not depend on higher layer '" + nd.Top + "'"));
                    violations.Push(std::move(v));
                }
            }

            if (forbidBackend && nd.IsBackend && !ns.IsBackend)
            {
                const bool sameCap = (ns.Top == "platform" && nd.Top == "platform" && ns.Parent == nd.Parent);
                if (!sameCap && !isExempt(e.From, e.To, "forbid_backend_imports"))
                {
                    JsonValue v = JsonValue::MakeObject();
                    v.Set("rule", JsonValue::String("forbid_backend_imports"));
                    v.Set("from", JsonValue::String(e.From));
                    v.Set("to", JsonValue::String(e.To));
                    v.Set("refs", JsonValue::Int(e.Refs));
                    v.Set("sample_symbols", StringArrayJson(e.SampleSymbols));
                    v.Set("message", JsonValue::String("Backend leak: '" + e.From + "' directly imports backend '" + e.To + "'"));
                    violations.Push(std::move(v));
                }
            }

            if (forbidAppInternals && ns.Top == "apps" && nd.Top != "apps" && e.InternalFileRefs > 0)
            {
                if (!isExempt(e.From, e.To, "forbid_app_internals"))
                {
                    JsonValue v = JsonValue::MakeObject();
                    v.Set("rule", JsonValue::String("forbid_app_internals"));
                    v.Set("from", JsonValue::String(e.From));
                    v.Set("to", JsonValue::String(e.To));
                    v.Set("refs", JsonValue::Int(e.InternalFileRefs));
                    v.Set("sample_symbols", StringArrayJson(e.InternalFileSymbols));
                    v.Set("message", JsonValue::String("App internal leak: '" + e.From + "' directly uses framework internal symbols from '" + e.To + "'"));
                    violations.Push(std::move(v));
                }
            }

            if (forbidInternal && e.InternalRefs > 0 && ns.Top != nd.Top)
            {
                if (!isExempt(e.From, e.To, "forbid_internal_crossings"))
                {
                    JsonValue v = JsonValue::MakeObject();
                    v.Set("rule", JsonValue::String("forbid_internal_crossings"));
                    v.Set("from", JsonValue::String(e.From));
                    v.Set("to", JsonValue::String(e.To));
                    v.Set("refs", JsonValue::Int(e.InternalRefs));
                    v.Set("sample_symbols", StringArrayJson(e.InternalSymbols));
                    v.Set("message", JsonValue::String("Cross-layer ::Internal usage from '" + ns.Top + "' into '" + nd.Top + "'"));
                    violations.Push(std::move(v));
                }
            }

            if (const auto* feArr = cfg.Find("forbid_edges"); feArr && feArr->IsArray())
            {
                for (const auto& fe : feArr->ArrVal)
                {
                    if (!fe.IsObject()) continue;
                    const auto* f = fe.Find("from");
                    const auto* t = fe.Find("to");
                    if (!f || !f->IsString() || !t || !t->IsString()) continue;
                    if (MatchesPattern(e.From, f->StrVal) && MatchesPattern(e.To, t->StrVal))
                    {
                        if (!isExempt(e.From, e.To, "forbid_edges"))
                        {
                            const std::string msg = (fe.Find("reason") && fe.Find("reason")->IsString())
                                ? fe.Find("reason")->StrVal
                                : ("Forbidden dependency '" + e.From + "' -> '" + e.To + "'");
                            JsonValue v = JsonValue::MakeObject();
                            v.Set("rule", JsonValue::String("forbid_edges"));
                            v.Set("from", JsonValue::String(e.From));
                            v.Set("to", JsonValue::String(e.To));
                            v.Set("refs", JsonValue::Int(e.Refs));
                            v.Set("sample_symbols", StringArrayJson(e.SampleSymbols));
                            v.Set("message", JsonValue::String(msg));
                            violations.Push(std::move(v));
                        }
                    }
                }
            }
        }

        if (forbidCycles == "top" || forbidCycles == "leaf")
        {
            const std::vector<std::string> levels = (forbidCycles == "leaf")
                ? std::vector<std::string>{ "top", "leaf" }
                : std::vector<std::string>{ "top" };
            for (const std::string& level : levels)
            {
                JsonValue cycRes = QueryCycles(tree, level, true, std::nullopt, includeTests);
                if (const auto* cycs = cycRes.Find("cycles"); cycs && cycs->IsArray())
                {
                    for (const auto& cyc : cycs->ArrVal)
                    {
                        const auto* nds = cyc.Find("nodes");
                        if (!nds || !nds->IsArray()) continue;
                        std::string joined;
                        for (std::size_t i = 0; i < nds->ArrVal.size(); ++i)
                        {
                            if (i > 0) joined += " <-> ";
                            joined += nds->ArrVal[i].StrVal;
                        }
                        JsonValue v = JsonValue::MakeObject();
                        v.Set("rule", JsonValue::String("forbid_cycles:" + level));
                        v.Set("nodes", *nds);
                        v.Set("message", JsonValue::String("Dependency cycle (" + level + "): " + joined));
                        violations.Push(std::move(v));
                    }
                }
            }
        }

        if (const auto* uh = cfg.Find("umbrella_header"); uh && uh->IsString() && !uh->StrVal.empty())
        {
            CheckUmbrellaHeader(repoRoot, uh->StrVal, violations);
        }

        JsonValue out = JsonValue::MakeObject();
        out.Set("ok", JsonValue::Bool(violations.ArrVal.empty()));
        out.Set("violation_count", JsonValue::Int(static_cast<std::int64_t>(violations.ArrVal.size())));
        out.Set("violations", std::move(violations));
        return out;
    }

    std::string FormatHtml(const RawGraph& curRaw,
                           const RawGraph* baseRaw,
                           std::string_view baseLabel,
                           std::string_view viewerTemplate)
    {
        const ArchTree curTree = BuildHierarchy(curRaw, /*compact=*/true);
        JsonValue payload = JsonValue::MakeObject();
        payload.Set("tree", TreeToJson(curTree));

        if (baseRaw != nullptr)
        {
            const ArchTree baseTree = BuildHierarchy(*baseRaw, /*compact=*/true);
            JsonValue baseObj = JsonValue::MakeObject();
            baseObj.Set("label", JsonValue::String(std::string(baseLabel)));
            baseObj.Set("tree", TreeToJson(baseTree));
            payload.Set("base", std::move(baseObj));
            payload.Set("nodeStatus", BuildNodeStatus(curTree, baseTree));
        }
        else
        {
            payload.Set("base", JsonValue::Null());
            payload.Set("nodeStatus", JsonValue::Null());
        }

        const std::string payloadJson = DumpJson(payload, /*pretty=*/false, /*escapeScriptClose=*/true);
        const std::string_view marker = "__PAYLOAD__";
        const std::size_t pos = viewerTemplate.find(marker);
        if (pos == std::string_view::npos) return std::string(viewerTemplate);

        std::string out;
        out.reserve(viewerTemplate.size() - marker.size() + payloadJson.size());
        out.append(viewerTemplate.data(), pos);
        out.append(payloadJson);
        out.append(viewerTemplate.data() + pos + marker.size(), viewerTemplate.size() - pos - marker.size());
        return out;
    }

    namespace
    {
        bool IsExcludedApiHeader(std::string_view rel)
        {
            if (rel == "loopui/core/compiler.h") return true;
            return !IsPublicLoopUIHeader(rel);
        }

        int ApiHeaderCategory(std::string_view rel)
        {
            if (rel.starts_with("loopui/core/")) return 0;
            if (rel.starts_with("loopui/platform/")) return 1;
            if (rel.starts_with("loopui/host/")) return 2;
            if (rel.starts_with("loopui/ui/") && !rel.starts_with("loopui/ui/components/"))
                return 2;
            return 3;
        }

        const char* ApiCategoryLabel(int cat)
        {
            switch (cat)
            {
            case 0: return "Core";
            case 1: return "Runtime & Services";
            case 2: return "UI Foundation";
            default: return "UI Components";
            }
        }

        std::string ApiHeaderTitle(std::string_view rel)
        {
            const std::size_t slash = rel.rfind('/');
            std::string_view stem = (slash == std::string_view::npos) ? rel : rel.substr(slash + 1);
            if (stem.ends_with(".h")) stem.remove_suffix(2);

            struct Override { std::string_view Stem; const char* Title; };
            static constexpr Override kOverrides[] = {
                { "ui", "UI Core" }, { "schar", "SChar & String Utilities" }, { "sstring", "SString" },
                { "sarray", "SArray" }, { "spool", "SPool" }, { "ssparseset", "SSparseSet" },
                { "basictypes", "Basic Types" }, { "http", "HTTP" }, { "json", "JSON" },
                { "filesystem", "FileSystem" }, { "toolbar", "Toolbar & StatusBar" },
            };
            for (const auto& o : kOverrides)
                if (stem == o.Stem) return o.Title;

            std::string out;
            bool cap = true;
            for (char c : stem)
            {
                if (c == '_') { cap = true; continue; }
                out.push_back(cap ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c);
                cap = false;
            }
            return out;
        }

        int MarkdownKindRank(std::string_view kind)
        {
            if (kind == "alias") return 0;
            if (kind == "enum") return 1;
            if (kind == "struct") return 2;
            if (kind == "class") return 3;
            if (kind == "union") return 4;
            if (kind == "const") return 5;
            if (kind == "fn") return 6;
            return 9;
        }

        std::string TrimView(std::string_view s)
        {
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
            return std::string(s);
        }

        std::vector<std::string> ExtractPublicMacroLines(const std::filesystem::path& repoRoot,
                                                         std::string_view relHeader)
        {
            std::vector<std::string> out;
            if (repoRoot.empty()) return out;
            static constexpr std::string_view kPublicMacros[] = {
                "S", "S_FAIL", "S_FAIL_IF", "SString_Literal"
            };
            std::string content, err;
            if (!ReadTextFile(repoRoot / relHeader, content, err)) return out;

            std::size_t pos = 0;
            while (pos < content.size())
            {
                std::size_t nl = content.find('\n', pos);
                if (nl == std::string::npos) nl = content.size();
                std::string_view line(content.data() + pos, nl - pos);
                if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
                pos = nl + 1;

                std::size_t p = 0;
                while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
                if (!line.substr(p).starts_with("#define ")) continue;
                p += 8;
                while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
                std::size_t nameStart = p;
                while (p < line.size() && (std::isalnum(static_cast<unsigned char>(line[p])) || line[p] == '_')) ++p;
                const std::string_view name = line.substr(nameStart, p - nameStart);
                bool wanted = false;
                for (std::string_view m : kPublicMacros)
                    if (name == m) { wanted = true; break; }
                if (!wanted) continue;

                std::string sig = "#define " + std::string(name);
                if (p < line.size() && line[p] == '(')
                {
                    const std::size_t close = line.find(')', p);
                    if (close != std::string_view::npos)
                        sig.append(line.data() + p, close - p + 1);
                }
                out.push_back(std::move(sig));
            }
            return out;
        }

        std::string MethodSignatureKey(std::string_view member)
        {
            const std::size_t lp = member.find('(');
            if (lp == std::string_view::npos) return {};
            std::size_t nameStart = lp;
            while (nameStart > 0 && (std::isalnum(static_cast<unsigned char>(member[nameStart - 1])) ||
                                     member[nameStart - 1] == '_'))
                --nameStart;
            if (nameStart == lp) return {};
            std::string_view raw = member.substr(nameStart);
            std::string out;
            out.reserve(raw.size());
            bool skippingDefault = false;
            int depth = 0;
            for (std::size_t i = 0; i < raw.size(); ++i)
            {
                const char c = raw[i];
                if (skippingDefault)
                {
                    if (c == '(' || c == '{' || c == '[') ++depth;
                    else if (c == ')' || c == '}' || c == ']')
                    {
                        if (depth == 0) { skippingDefault = false; out.push_back(c); }
                        else --depth;
                    }
                    else if (c == ',' && depth == 0)
                    {
                        skippingDefault = false;
                        out.push_back(c);
                    }
                    continue;
                }
                if (c == '=')
                {
                    while (!out.empty() && out.back() == ' ') out.pop_back();
                    skippingDefault = true;
                    depth = 0;
                    continue;
                }
                out.push_back(c);
            }
            return out;
        }

        void FormatDeclMarkdown(std::string& out,
                                const ApiDecl& d,
                                const std::string& indent,
                                const std::unordered_set<std::string>& elementOptionMembers)
        {
            const std::string& s = d.Sig;
            if (d.Kind == "fn")
            {
                const std::size_t lp = s.find('(');
                if (lp != std::string::npos)
                {
                    const std::string head = TrimView(std::string_view(s.data(), lp));
                    const std::string params = s.substr(lp);
                    std::string prefix = head;
                    if (!prefix.empty() && prefix.back() != '*' && prefix.back() != '&') prefix.push_back(' ');
                    out += indent + prefix + d.Name + params + ";\n";
                }
                else
                {
                    out += indent + d.Name + "();\n";
                }
                return;
            }
            if (d.Kind == "alias")
            {
                out += indent + "using " + d.Name + (s.empty() ? ";\n" : (" = " + s + ";\n"));
                return;
            }
            if (d.Kind == "const")
            {
                if (s.empty())
                {
                    out += indent + "constexpr auto " + d.Name + ";\n";
                }
                else if (s.starts_with("constexpr ") || s.starts_with("const "))
                {
                    out += indent + s + " " + d.Name + ";\n";
                }
                else
                {
                    out += indent + "constexpr " + s + " " + d.Name + ";\n";
                }
                return;
            }
            if (d.Kind == "enum")
            {
                const std::size_t brace = s.find('{');
                if (brace == std::string::npos || !s.ends_with("}"))
                {
                    out += indent + "enum class " + d.Name + (s.empty() ? ";\n" : (" " + s + ";\n"));
                    return;
                }
                const std::string hdr = TrimView(std::string_view(s.data(), brace));
                const std::string inner = TrimView(std::string_view(s.data() + brace + 1, s.size() - brace - 2));
                const std::string prefix = indent + "enum class " + d.Name + (hdr.empty() ? "" : (" " + hdr));
                if (inner.empty())
                {
                    out += prefix + " {};\n";
                    return;
                }
                std::vector<std::string> items;
                for (auto& part : SplitBy(inner, ","))
                {
                    std::string t = TrimView(part);
                    if (!t.empty()) items.push_back(std::move(t));
                }
                if (items.size() <= 8 && inner.size() <= 96)
                {
                    out += prefix + " { " + inner + " };\n";
                    return;
                }
                out += prefix + " {\n";
                std::string row = indent + "  ";
                for (std::size_t i = 0; i < items.size(); ++i)
                {
                    const std::string tok = items[i] + (i + 1 < items.size() ? ", " : "");
                    if (row.size() > indent.size() + 2 && row.size() + tok.size() > 100)
                    {
                        while (!row.empty() && row.back() == ' ') row.pop_back();
                        out += row + "\n";
                        row = indent + "  ";
                    }
                    row += tok;
                }
                if (row.size() > indent.size() + 2)
                {
                    while (!row.empty() && row.back() == ' ') row.pop_back();
                    out += row + "\n";
                }
                out += indent + "};\n";
                return;
            }
            if (s.empty())
            {
                out += indent + d.Kind + " " + d.Name + ";\n";
                return;
            }
            if (s == "opaque")
            {
                out += indent + d.Kind + " " + d.Name + "; // opaque\n";
                return;
            }

            std::string_view sv(s);
            std::string templateHdr;
            if (sv.starts_with("template <"))
            {
                int depth = 0;
                for (std::size_t i = 9; i < sv.size(); ++i)
                {
                    if (sv[i] == '<') ++depth;
                    else if (sv[i] == '>')
                    {
                        --depth;
                        if (depth == 0)
                        {
                            templateHdr = std::string(sv.substr(0, i + 1)) + " ";
                            sv = sv.substr(i + 1);
                            while (!sv.empty() && sv.front() == ' ') sv.remove_prefix(1);
                            break;
                        }
                    }
                }
            }

            const std::size_t brace = sv.find('{');
            if (brace == std::string_view::npos || !sv.ends_with("}"))
            {
                out += indent + templateHdr + d.Kind + " " + d.Name + " " + std::string(sv) + ";\n";
                return;
            }
            const std::string baseClause = TrimView(sv.substr(0, brace));
            const std::string declHead = indent + templateHdr + d.Kind + " " + d.Name +
                                         (baseClause.empty() ? "" : (" " + baseClause));
            const std::string inner = TrimView(sv.substr(brace + 1, sv.size() - brace - 2));
            if (inner.empty())
            {
                out += declHead + " {};\n";
                return;
            }
            std::vector<std::string> members;
            for (auto& part : SplitBy(inner, ";"))
            {
                std::string t = TrimView(part);
                if (t.empty()) continue;
                const std::string key = MethodSignatureKey(t);
                if (key.starts_with("CaptureData(")) continue;
                members.push_back(std::move(t));
            }
            if (members.empty())
            {
                out += declHead + " {};\n";
                return;
            }
            const std::string fq = d.Ns.empty() ? d.Name : (d.Ns + "::" + d.Name);
            std::size_t inheritedCount = 0;
            if (fq != "UI::ElementOptions" && !elementOptionMembers.empty())
            {
                for (const auto& m : members)
                {
                    const std::string key = MethodSignatureKey(m);
                    if (!key.empty() && elementOptionMembers.count(key)) ++inheritedCount;
                }
            }
            const bool elideElementBuilders = inheritedCount >= 15;
            if (!elideElementBuilders && members.size() <= 3 && inner.size() <= 96)
            {
                std::string flat;
                for (std::size_t i = 0; i < members.size(); ++i)
                {
                    if (i > 0) flat += "; ";
                    flat += members[i];
                }
                out += declHead + " { " + flat + "; };\n";
                return;
            }
            out += declHead + " {\n";
            if (elideElementBuilders)
                out += indent + "  // + UI::ElementOptions builders\n";
            for (const auto& m : members)
            {
                if (elideElementBuilders)
                {
                    const std::string key = MethodSignatureKey(m);
                    if (!key.empty() && elementOptionMembers.count(key)) continue;
                }
                out += indent + "  " + m + ";\n";
            }
            out += indent + "};\n";
        }
    }

    std::string FormatApiMarkdown(const RawGraph& raw, const std::filesystem::path& repoRoot)
    {
        std::unordered_set<std::string> elementOptionMembers;
        for (const auto& [usr, d] : raw.Api)
        {
            (void)usr;
            if (d.Ns == "UI" && d.Name == "ElementOptions")
            {
                const std::size_t brace = d.Sig.find('{');
                if (brace != std::string::npos && d.Sig.ends_with("}"))
                {
                    const std::string inner = TrimView(std::string_view(d.Sig.data() + brace + 1, d.Sig.size() - brace - 2));
                    for (auto& part : SplitBy(inner, ";"))
                    {
                        const std::string key = MethodSignatureKey(TrimView(part));
                        if (!key.empty()) elementOptionMembers.insert(key);
                    }
                }
            }
        }

        struct DeclKey
        {
            std::string File, Ns, Name, Kind, Sig;
            bool operator<(const DeclKey& o) const
            {
                return std::tie(File, Ns, Name, Kind, Sig) < std::tie(o.File, o.Ns, o.Name, o.Kind, o.Sig);
            }
        };
        std::map<std::tuple<std::string, std::string, std::string, std::string>, bool> hasDef;
        for (const auto& [usr, d] : raw.Api)
        {
            (void)usr;
            if (IsExcludedApiHeader(d.File) || IsInternalSymbol(d.File, d.Ns)) continue;
            if (d.IsDef) hasDef[{ d.File, d.Ns, d.Name, d.Kind }] = true;
        }

        std::map<std::string, std::vector<ApiDecl>> byFile;
        std::set<DeclKey> seen;
        for (const auto& [usr, d] : raw.Api)
        {
            (void)usr;
            if (IsExcludedApiHeader(d.File) || IsInternalSymbol(d.File, d.Ns)) continue;
            if (!d.IsDef && hasDef.count({ d.File, d.Ns, d.Name, d.Kind })) continue;
            if (!seen.insert({ d.File, d.Ns, d.Name, d.Kind, d.Sig }).second) continue;
            byFile[d.File].push_back(d);
        }

        struct HeaderSec
        {
            int Category = 0;
            std::string File;
            std::string Title;
            std::vector<ApiDecl> Decls;
            std::vector<std::string> Macros;
        };
        std::vector<HeaderSec> sections;
        sections.reserve(byFile.size());
        for (auto& [file, decls] : byFile)
        {
            HeaderSec sec;
            sec.Category = ApiHeaderCategory(file);
            sec.File = file;
            sec.Title = ApiHeaderTitle(file);
            sec.Decls = std::move(decls);
            sec.Macros = ExtractPublicMacroLines(repoRoot, file);
            sections.push_back(std::move(sec));
        }

        std::sort(sections.begin(), sections.end(), [](const HeaderSec& a, const HeaderSec& b) {
            if (a.Category != b.Category) return a.Category < b.Category;
            return a.File < b.File;
        });

        std::string out;
        out.reserve(128 * 1024);
        out += "# LoopUI API Reference\n\n";
        out += "Generated by `loopui_arch` from LoopUI public headers.\n";
        out += "Query a single section with `loopui docs api <query> --raw` (or `loopui docs <query> --raw`).\n\n";
        out += "## Index\n\n";

        for (int cat = 0; cat < 4; ++cat)
        {
            bool any = false;
            for (const auto& s : sections)
            {
                if (s.Category != cat) continue;
                if (!any)
                {
                    out += "- **";
                    out += ApiCategoryLabel(cat);
                    out += "**: ";
                    any = true;
                }
                else
                {
                    out += ", ";
                }
                out += s.Title + " (`" + s.File + "`)";
            }
            if (any) out += "\n";
        }
        out += "\n";

        for (auto& sec : sections)
        {
            out += "## " + sec.Title + " (`" + sec.File + "`)\n\n";
            out += "`#include \"" + sec.File + "\"`\n\n";
            out += "```cpp\n";
            for (const auto& m : sec.Macros)
                out += m + "\n";

            std::map<std::string, std::vector<const ApiDecl*>> byNs;
            for (const auto& d : sec.Decls)
                byNs[d.Ns].push_back(&d);

            bool firstBlock = sec.Macros.empty();
            for (auto& [ns, list] : byNs)
            {
                std::sort(list.begin(), list.end(), [](const ApiDecl* a, const ApiDecl* b) {
                    const int ka = MarkdownKindRank(a->Kind);
                    const int kb = MarkdownKindRank(b->Kind);
                    if (ka != kb) return ka < kb;
                    if (a->Name != b->Name) return a->Name < b->Name;
                    return a->Sig < b->Sig;
                });
                if (!firstBlock) out += "\n";
                firstBlock = false;
                if (!ns.empty()) out += "namespace " + ns + " {\n";
                const std::string indent = ns.empty() ? "" : "  ";
                for (const ApiDecl* d : list)
                    FormatDeclMarkdown(out, *d, indent, elementOptionMembers);
                if (!ns.empty()) out += "}\n";
            }
            out += "```\n\n";
        }

        return out;
    }
}
