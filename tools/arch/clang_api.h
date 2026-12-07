#pragma once

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace LoopUIArch
{
    struct CXString
    {
        const void* data;
        unsigned private_flags;
    };

    struct CXSourceLocation
    {
        const void* ptr_data[2];
        unsigned int_data;
    };

    struct CXSourceRange
    {
        const void* ptr_data[2];
        unsigned begin_int_data;
        unsigned end_int_data;
    };

    struct CXToken
    {
        unsigned int_data[4];
        void* ptr_data;
    };

    struct CXCursor
    {
        int kind;
        int xdata;
        const void* data[3];
    };

    struct CXType
    {
        int kind;
        void* data[2];
    };

    using CXIndex = void*;
    using CXTranslationUnit = void*;
    using CXDiagnostic = void*;
    using CXFile = void*;
    using CXClientData = void*;
    using CXCursorVisitor = int (*)(CXCursor cursor, CXCursor parent, CXClientData client_data);

    inline constexpr int CXCursor_StructDecl = 2;
    inline constexpr int CXCursor_UnionDecl = 3;
    inline constexpr int CXCursor_ClassDecl = 4;
    inline constexpr int CXCursor_EnumDecl = 5;
    inline constexpr int CXCursor_FieldDecl = 6;
    inline constexpr int CXCursor_EnumConstantDecl = 7;
    inline constexpr int CXCursor_FunctionDecl = 8;
    inline constexpr int CXCursor_VarDecl = 9;
    inline constexpr int CXCursor_ParmDecl = 10;
    inline constexpr int CXCursor_TypedefDecl = 20;
    inline constexpr int CXCursor_CXXMethod = 21;
    inline constexpr int CXCursor_Namespace = 22;
    inline constexpr int CXCursor_LinkageSpec = 23;
    inline constexpr int CXCursor_Constructor = 24;
    inline constexpr int CXCursor_Destructor = 25;
    inline constexpr int CXCursor_TemplateTypeParameter = 27;
    inline constexpr int CXCursor_NonTypeTemplateParameter = 28;
    inline constexpr int CXCursor_TemplateTemplateParameter = 29;
    inline constexpr int CXCursor_FunctionTemplate = 30;
    inline constexpr int CXCursor_ClassTemplate = 31;
    inline constexpr int CXCursor_TypeAliasDecl = 36;
    inline constexpr int CXCursor_TypeRef = 43;
    inline constexpr int CXCursor_CXXBaseSpecifier = 44;
    inline constexpr int CXCursor_TemplateRef = 45;
    inline constexpr int CXCursor_DeclRefExpr = 101;
    inline constexpr int CXCursor_MemberRefExpr = 102;
    inline constexpr int CXCursor_CallExpr = 103;
    inline constexpr int CXCursor_TranslationUnit = 350;

    inline constexpr int CXChildVisit_Continue = 1;
    inline constexpr int CXChildVisit_Recurse = 2;

    inline constexpr unsigned CXTranslationUnit_SkipFunctionBodies = 0x40;
    inline constexpr unsigned CXTranslationUnit_KeepGoing = 0x200;

    struct SourceLocInfo
    {
        CXFile File = nullptr;
        std::string FileName;
        unsigned Line = 0;
        unsigned Col = 0;
    };

    struct LibClang
    {
        void* Handle = nullptr;
        std::string LoadedPath;

        CXIndex (*createIndex)(int, int) = nullptr;
        void (*disposeIndex)(CXIndex) = nullptr;
        int (*parseTranslationUnit2)(CXIndex, const char*, const char* const*, int, void*, unsigned, unsigned, CXTranslationUnit*) = nullptr;
        void (*disposeTranslationUnit)(CXTranslationUnit) = nullptr;
        unsigned (*getNumDiagnostics)(CXTranslationUnit) = nullptr;
        CXDiagnostic (*getDiagnostic)(CXTranslationUnit, unsigned) = nullptr;
        int (*getDiagnosticSeverity)(CXDiagnostic) = nullptr;
        void (*disposeDiagnostic)(CXDiagnostic) = nullptr;
        CXCursor (*getTranslationUnitCursor)(CXTranslationUnit) = nullptr;
        unsigned (*visitChildren)(CXCursor, CXCursorVisitor, CXClientData) = nullptr;
        CXSourceLocation (*getCursorLocation)(CXCursor) = nullptr;
        void (*getExpansionLocation)(CXSourceLocation, CXFile*, unsigned*, unsigned*, unsigned*) = nullptr;
        CXString (*getFileName)(CXFile) = nullptr;
        const char* (*getCString)(CXString) = nullptr;
        void (*disposeString)(CXString) = nullptr;
        CXCursor (*getCursorReferenced)(CXCursor) = nullptr;
        CXCursor (*getCanonicalCursor)(CXCursor) = nullptr;
        CXCursor (*getCursorDefinition)(CXCursor) = nullptr;
        unsigned (*isCursorDefinition)(CXCursor) = nullptr;
        int (*Cursor_isNull)(CXCursor) = nullptr;
        CXString (*getCursorUSR)(CXCursor) = nullptr;
        CXString (*getCursorSpelling)(CXCursor) = nullptr;
        CXType (*getCursorType)(CXCursor) = nullptr;
        CXType (*getCursorResultType)(CXCursor) = nullptr;
        int (*Cursor_getNumArguments)(CXCursor) = nullptr;
        CXCursor (*Cursor_getArgument)(CXCursor, unsigned) = nullptr;
        CXType (*getEnumDeclIntegerType)(CXCursor) = nullptr;
        CXType (*getTypedefDeclUnderlyingType)(CXCursor) = nullptr;
        int (*getCXXAccessSpecifier)(CXCursor) = nullptr;
        CXString (*getTypeSpelling)(CXType) = nullptr;
        CXCursor (*getCursorSemanticParent)(CXCursor) = nullptr;
        int (*Location_isInSystemHeader)(CXSourceLocation) = nullptr;
        CXSourceRange (*getCursorExtent)(CXCursor) = nullptr;
        CXTranslationUnit (*Cursor_getTranslationUnit)(CXCursor) = nullptr;
        void (*tokenize)(CXTranslationUnit, CXSourceRange, CXToken**, unsigned*) = nullptr;
        void (*disposeTokens)(CXTranslationUnit, CXToken*, unsigned) = nullptr;
        CXString (*getTokenSpelling)(CXTranslationUnit, CXToken) = nullptr;
        unsigned (*CXXMethod_isStatic)(CXCursor) = nullptr;

        ~LibClang() { Unload(); }
        LibClang() = default;
        LibClang(const LibClang&) = delete;
        LibClang& operator=(const LibClang&) = delete;

        void Unload()
        {
            if (!Handle) return;
#if defined(_WIN32)
            FreeLibrary(static_cast<HMODULE>(Handle));
#else
            dlclose(Handle);
#endif
            Handle = nullptr;
        }

        template <typename Fn>
        bool Resolve(Fn& target, const char* name, std::string& err)
        {
#if defined(_WIN32)
            auto sym = GetProcAddress(static_cast<HMODULE>(Handle), name);
#else
            auto sym = dlsym(Handle, name);
#endif
            if (!sym)
            {
                err = std::string("missing libclang symbol: ") + name;
                return false;
            }
            target = reinterpret_cast<Fn>(sym);
            return true;
        }

        bool Load(const std::filesystem::path& path, std::string& err)
        {
            Unload();
#if defined(_WIN32)
            Handle = static_cast<void*>(LoadLibraryW(path.c_str()));
            if (!Handle)
            {
                err = "LoadLibrary failed for " + path.string();
                return false;
            }
#else
            Handle = dlopen(path.c_str(), RTLD_LAZY);
            if (!Handle)
            {
                const char* dl = dlerror();
                err = std::string("dlopen failed for ") + path.string() + (dl ? (std::string(": ") + dl) : "");
                return false;
            }
#endif
            LoadedPath = path.string();

            bool ok = true;
            ok = ok && Resolve(createIndex, "clang_createIndex", err);
            ok = ok && Resolve(disposeIndex, "clang_disposeIndex", err);
            ok = ok && Resolve(parseTranslationUnit2, "clang_parseTranslationUnit2", err);
            ok = ok && Resolve(disposeTranslationUnit, "clang_disposeTranslationUnit", err);
            ok = ok && Resolve(getNumDiagnostics, "clang_getNumDiagnostics", err);
            ok = ok && Resolve(getDiagnostic, "clang_getDiagnostic", err);
            ok = ok && Resolve(getDiagnosticSeverity, "clang_getDiagnosticSeverity", err);
            ok = ok && Resolve(disposeDiagnostic, "clang_disposeDiagnostic", err);
            ok = ok && Resolve(getTranslationUnitCursor, "clang_getTranslationUnitCursor", err);
            ok = ok && Resolve(visitChildren, "clang_visitChildren", err);
            ok = ok && Resolve(getCursorLocation, "clang_getCursorLocation", err);
            ok = ok && Resolve(getExpansionLocation, "clang_getExpansionLocation", err);
            ok = ok && Resolve(getFileName, "clang_getFileName", err);
            ok = ok && Resolve(getCString, "clang_getCString", err);
            ok = ok && Resolve(disposeString, "clang_disposeString", err);
            ok = ok && Resolve(getCursorReferenced, "clang_getCursorReferenced", err);
            ok = ok && Resolve(getCanonicalCursor, "clang_getCanonicalCursor", err);
            ok = ok && Resolve(getCursorDefinition, "clang_getCursorDefinition", err);
            ok = ok && Resolve(isCursorDefinition, "clang_isCursorDefinition", err);
            ok = ok && Resolve(Cursor_isNull, "clang_Cursor_isNull", err);
            ok = ok && Resolve(getCursorUSR, "clang_getCursorUSR", err);
            ok = ok && Resolve(getCursorSpelling, "clang_getCursorSpelling", err);
            ok = ok && Resolve(getCursorType, "clang_getCursorType", err);
            ok = ok && Resolve(getCursorResultType, "clang_getCursorResultType", err);
            ok = ok && Resolve(Cursor_getNumArguments, "clang_Cursor_getNumArguments", err);
            ok = ok && Resolve(Cursor_getArgument, "clang_Cursor_getArgument", err);
            ok = ok && Resolve(getEnumDeclIntegerType, "clang_getEnumDeclIntegerType", err);
            ok = ok && Resolve(getTypedefDeclUnderlyingType, "clang_getTypedefDeclUnderlyingType", err);
            ok = ok && Resolve(getCXXAccessSpecifier, "clang_getCXXAccessSpecifier", err);
            ok = ok && Resolve(getTypeSpelling, "clang_getTypeSpelling", err);
            ok = ok && Resolve(getCursorSemanticParent, "clang_getCursorSemanticParent", err);
            ok = ok && Resolve(Location_isInSystemHeader, "clang_Location_isInSystemHeader", err);
            ok = ok && Resolve(getCursorExtent, "clang_getCursorExtent", err);
            ok = ok && Resolve(Cursor_getTranslationUnit, "clang_Cursor_getTranslationUnit", err);
            ok = ok && Resolve(tokenize, "clang_tokenize", err);
            ok = ok && Resolve(disposeTokens, "clang_disposeTokens", err);
            ok = ok && Resolve(getTokenSpelling, "clang_getTokenSpelling", err);
            ok = ok && Resolve(CXXMethod_isStatic, "clang_CXXMethod_isStatic", err);
            if (!ok) Unload();
            return ok;
        }

        std::string TakeString(CXString s) const
        {
            const char* raw = getCString(s);
            std::string val = raw ? raw : "";
            disposeString(s);
            return val;
        }

        SourceLocInfo GetLocation(CXCursor cursor) const
        {
            SourceLocInfo info;
            const CXSourceLocation loc = getCursorLocation(cursor);
            unsigned offset = 0;
            getExpansionLocation(loc, &info.File, &info.Line, &info.Col, &offset);
            if (info.File) info.FileName = TakeString(getFileName(info.File));
            return info;
        }

        std::string GetNamespace(CXCursor cursor) const
        {
            std::vector<std::string> parts;
            CXCursor cur = getCursorSemanticParent(cursor);
            for (int depth = 0; depth < 32; ++depth)
            {
                if (Cursor_isNull(cur) || cur.kind == CXCursor_TranslationUnit) break;
                if (cur.kind == CXCursor_Namespace)
                {
                    std::string name = TakeString(getCursorSpelling(cur));
                    parts.push_back(name.empty() ? "(anon)" : std::move(name));
                }
                cur = getCursorSemanticParent(cur);
            }
            std::string out;
            for (auto it = parts.rbegin(); it != parts.rend(); ++it)
            {
                if (!out.empty()) out += "::";
                out += *it;
            }
            return out;
        }
    };

    inline bool FindLibClangPath(std::filesystem::path& outPath, std::string& err)
    {
        namespace fs = std::filesystem;
        std::error_code ec;

        if (const char* env = std::getenv("LIBCLANG_PATH"); env && *env)
        {
            fs::path p(env);
            if (fs::is_regular_file(p, ec))
            {
                outPath = p;
                return true;
            }
        }

        std::vector<fs::path> candidates;
#if defined(_WIN32)
        const char* pfEnv = std::getenv("ProgramFiles");
        const fs::path pf = (pfEnv && *pfEnv) ? fs::path(pfEnv) : fs::path("C:\\Program Files");
        candidates.push_back(pf / "LLVM" / "bin" / "libclang.dll");

        const fs::path vsRoot = pf / "Microsoft Visual Studio";
        if (fs::is_directory(vsRoot, ec))
        {
            for (const auto& year : fs::directory_iterator(vsRoot, ec))
            {
                if (!year.is_directory(ec)) continue;
                for (const auto& ed : fs::directory_iterator(year.path(), ec))
                {
                    if (!ed.is_directory(ec)) continue;
                    candidates.push_back(ed.path() / "VC" / "Tools" / "Llvm" / "x64" / "bin" / "libclang.dll");
                }
            }
        }
#elif defined(__APPLE__)
        candidates.push_back("/Library/Developer/CommandLineTools/usr/lib/libclang.dylib");
        candidates.push_back("/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/lib/libclang.dylib");
        candidates.push_back("/opt/homebrew/opt/llvm/lib/libclang.dylib");
#else
        candidates.push_back("/usr/lib/llvm-22/lib/libclang.so");
        candidates.push_back("/usr/lib/llvm-20/lib/libclang.so");
        candidates.push_back("/usr/lib/llvm-19/lib/libclang.so");
        candidates.push_back("/usr/lib/x86_64-linux-gnu/libclang.so");
#endif

        for (const auto& c : candidates)
        {
            if (fs::is_regular_file(c, ec))
            {
                outPath = c;
                return true;
            }
        }

        err = "Could not locate libclang. Set LIBCLANG_PATH to libclang.dll / libclang.dylib.";
        return false;
    }
}
