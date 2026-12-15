#include "loopui/pch.h"
#include "harness/cli/cli.h"

namespace Harness::Cli
{
    namespace
    {
        constexpr char c_placeholder[] = "__APP_NAME__";
        constexpr u32 c_placeholderLength = sizeof(c_placeholder) - 1;

        constexpr const SChar* c_reservedNames[] = {
            S("all"), S("clean"), S("help"), S("install"), S("test"), S("package"), S("package_source"), S("edit_cache"),
            S("rebuild_cache"), S("list_install_components"), S("all_build"), S("zero_check"), S("run_tests"),
            S("con"), S("prn"), S("aux"), S("nul"),
        };

        const SChar* AppNameProblem(const SChar* name)
        {
            const u32 length = SStr_Length(name);
            if (!length || length > 64) return S("An app's name has 1 to 64 characters.");
            for (u32 i = 0; i < length; ++i)
            {
                const SChar c = name[i];
                const bool letter = (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || c == u'_';
                if (!letter && (!i || c < u'0' || c > u'9'))
                    return S("An app's name has letters, digits and '_', and starts with a letter or '_'.");
            }
            for (const SChar* reserved : c_reservedNames)
                if (!SStr_CompareIgnoreCaseAscii(name, reserved)) return S("CMake or Windows keeps that name for itself.");
            if (length == 4 && (StartsWith(name, S("com")) || StartsWith(name, S("lpt"))) && name[3] >= u'1' && name[3] <= u'9')
                return S("CMake or Windows keeps that name for itself.");
            if (StartsWith(name, S("loopui"))) return S("LoopUI's own targets start with LoopUI, so an app's name cannot.");
            return nullptr;
        }

        bool CopyFailed(const SChar* file, const SChar* message)
        {
            Detail(S("file"), Text(file));
            Detail(S("message"), Text(message));
            return FailTransport(S("io_failed"));
        }

        bool CopyTemplate(const SChar* const* files, u32 count, u32 templateLength, const SChar* destination, const SChar* name)
        {
            u32 nameLength = 0;
            const char* utf8Name = Utf8(g_arena, name, &nameLength);
            for (u32 i = 0; i < count; ++i)
            {
                const SChar* relative = files[i] + templateLength + 1;
                SChar target[c_maxPath], parent[c_maxPath];
                byte* data = nullptr;
                u64 size = 0;
                if (!FileSystem::ReadEntireFile(files[i], g_arena, &data, &size, 16 << 20))
                    return CopyFailed(files[i], S("Could not read a file of the template."));
                const void* outBytes = data;
                u64 outLength = size;
                if (size && !memchr(data, 0, (size_t)size))
                {
                    auto* copy = SArena_PushArrayRaw<char>(g_arena, (size_t)size + (size / c_placeholderLength + 1) * nameLength + 1);
                    u64 length = 0;
                    for (u64 at = 0; at < size;)
                    {
                        if (size - at >= c_placeholderLength && !memcmp(data + at, c_placeholder, c_placeholderLength))
                        {
                            memcpy(copy + length, utf8Name, nameLength);
                            length += nameLength;
                            at += c_placeholderLength;
                        }
                        else copy[length++] = (char)data[at++];
                    }
                    outBytes = copy;
                    outLength = length;
                }
                if (!FileSystem::JoinPath(destination, relative, target, c_maxPath)) return CopyFailed(relative, S("The app's path is too long."));
                ParentDirectory(target, parent);
                if (!MakeDirectories(parent) || !FileSystem::WriteEntireFileAtomic(target, outBytes, outLength))
                    return CopyFailed(target, S("Could not write a file of the app."));
                if (EndsWith(relative, S(".sh"))) Platform::MarkExecutable(target);
            }
            return true;
        }

        bool WriteProjectManifest(const SChar* destination, const SChar* name, const SChar* sdkVersion, const SChar* sdkSha256,
            const SChar* sdkLocalPath)
        {
            SChar manifestPath[c_maxPath];
            if (!FileSystem::JoinPath(destination, S("loopui.json"), manifestPath, c_maxPath))
                return CopyFailed(S("loopui.json"), S("The app's path is too long."));

            auto root = Object();
            Set(&root, S("app"), Text(name));
            auto sdk = Object();
            if (sdkLocalPath && sdkLocalPath[0])
            {
                SChar normalized[c_maxPath];
                SStr_Copy(normalized, c_maxPath, sdkLocalPath);
                ForwardSlashes(normalized);
                Set(&sdk, S("path"), Text(normalized));
            }
            else
            {
                Set(&sdk, S("version"), Text(sdkVersion));
                if (sdkSha256 && sdkSha256[0]) Set(&sdk, S("sha256"), Text(sdkSha256));
            }
            Set(&root, S("sdk"), sdk);

            u32 length = 0;
            const char* bytes = Automation::Protocol::Encode(g_arena, root, &length, true);
            if (!FileSystem::WriteEntireFileAtomic(manifestPath, bytes, length))
                return CopyFailed(manifestPath, S("Could not write loopui.json."));
            return true;
        }

        bool CreateApp(const SChar* name, const SChar* path, const SChar* sdkOverride, bool build)
        {
            SChar sdkDir[c_maxPath] = {}, sdkVer[64] = {}, sdkSha[65] = {};
            bool isLocal = false;
            if (!ResolveSdk(nullptr, sdkOverride, true, sdkDir, sdkVer, sdkSha, &isLocal)) return false;

            SChar joined[c_maxPath] = {}, templateDirectory[c_maxPath], destination[c_maxPath];
            const SChar** files = nullptr;
            u32 fileCount = 0;
            if (!FileSystem::JoinPath(sdkDir, S("templates/app"), joined, c_maxPath) || !Platform::FullPath(joined, templateDirectory, c_maxPath)
                || !Platform::ListFiles(templateDirectory, S(""), true, g_arena, &files, &fileCount) || !fileCount)
            {
                Detail(S("template"), Text(joined));
                Detail(S("message"), Text(S("The LoopUI SDK does not contain templates/app.")));
                return FailTransport(S("sdk_missing"));
            }

            if (!FullDirectoryPath(path, destination))
            {
                Detail(S("path"), Text(path));
                return Invalid(S("The path is not a valid path."));
            }
            const bool existed = FileSystem::Exists(destination);
            if (existed)
            {
                const SChar** present = nullptr;
                u32 presentCount = 0;
                if (!Platform::ListFiles(destination, S(""), true, g_arena, &present, &presentCount) || presentCount)
                {
                    Detail(S("path"), Text(destination));
                    Detail(S("message"), Text(S("The destination is a file, or a directory with files in it.")));
                    return FailTransport(S("destination_not_empty"));
                }
            }

            auto warnings = Json::MakeArray(g_arena, 4);
            if (isLocal)
                Json::ArrayPush(g_arena, &warnings,
                    Text(S("App points to a local LoopUI SDK directory rather than a published release. Run 'loopui sdk upgrade' to pin a release.")));

            bool ok = (MakeDirectories(destination) || CopyFailed(destination, S("Could not make the app's directory.")))
                && CopyTemplate(files, fileCount, SStr_Length(templateDirectory), destination, name)
                && WriteProjectManifest(destination, name, sdkVer, sdkSha, isLocal ? sdkDir : nullptr);
            if (!ok)
            {
                Platform::RemoveTree(destination);
                if (existed) FileSystem::MakeDirectory(destination);
                return false;
            }

            const SChar* output = S("");
            const SChar* init[] = { S("git"), S("-C"), destination, S("init"), S("-q") };
            if (!RunCommand(init, 5, &output))
            {
                const SChar* stage[] = { S("git"), S("-C"), destination, S("add"), S("-A") };
                RunCommand(stage, 5, &output);
            }
            else
            {
                Json::ArrayPush(g_arena, &warnings, Text(S("git was not available, so the new app was not initialized as a git repository.")));
            }

            g_result = Object();
            Set(&g_result, S("app"), Text(name));
            Set(&g_result, S("path"), Text(destination));
            auto sdk = Object();
            if (sdkVer[0]) Set(&sdk, S("version"), Text(sdkVer));
            if (sdkSha[0]) Set(&sdk, S("sha256"), Text(sdkSha));
            Set(&sdk, S("path"), Text(sdkDir));
            Set(&g_result, S("sdk"), sdk);
            if (warnings.ArrayValue.Count) Set(&g_result, S("warnings"), warnings);

            if (!build) return true;
            Project newProject;
            if (!FindProjectAt(destination, &newProject)) return FailTransport(S("no_project"));
            u32 elapsedMs = 0;
            if (!BuildProject(newProject, nullptr, S("Debug"), nullptr, true, nullptr, false, true, &elapsedMs))
            {
                Detail(S("path"), Text(destination));
                return false;
            }
            Set(&g_result, S("buildMs"), Json::MakeNumber(elapsedMs));
            Set(&g_result, S("tested"), Json::MakeBool(true));
            AddCompilerWarnings(&g_result);
            return true;
        }
    }

    int New(const Platform::Arguments& arguments)
    {
        Reset();
        bool valid = Parse(arguments, Bit(OPath) | Bit(OSdk) | Bit(ONoBuild), 1, 1);
        if (const SChar* problem = valid ? AppNameProblem(g_positionals[0]) : nullptr)
        {
            Detail(S("name"), Text(g_positionals[0]));
            valid = Invalid(problem);
        }
        if (!valid) return Usage();
        CreateApp(g_positionals[0], Has(OPath) ? g_values[OPath] : g_positionals[0], g_values[OSdk], !Has(ONoBuild));
        return Emit(0);
    }
}
