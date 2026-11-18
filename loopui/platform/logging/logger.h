#pragma once
#include "loopui/core/types/schar.h"

namespace Log
{
    void Initialize(const SChar* appName, const SChar* appDataDirectory);
    void Shutdown();

    void Info(const char* fmt, ...);
    void Warn(const char* fmt, ...);
    void Error(const char* fmt, ...);

    namespace Internal
    {
        enum class Level : u8
        {
            Info,
            Warn,
            Error,
        };

        // Formats as SStr_Format does, checking each argument against its conversion.
        void WriteChecked(Level level, const SChar* fmt, const SFormatArg* args, u32 count, ...);

        template <typename... Args> inline void Write(Level level, const SChar* fmt, Args... args)
        {
            static_assert(((SStrInternal::FormatArgOf<Args>() != SFormatArg::Other) && ...),
                "Log takes numbers, pointers and strings. For an SString, pass SString_Cstr(s).");
            static constexpr SFormatArg c_args[sizeof...(Args) + 1] = {SStrInternal::FormatArgOf<Args>()..., SFormatArg::Other};
            WriteChecked(level, fmt, c_args, (u32)sizeof...(Args), args...);
        }

        // The platform's debug sink — OutputDebugString on Windows, os_log or stderr
        // elsewhere. Everything else about logging is portable. Internal to logger.cpp.
        void DebugOutput(const char* utf8Text);
    }

    // The SChar overloads take SStr_Format's conversions, and fail on an argument that doesn't
    // match its conversion: %s for a const SChar*, %hs for a UTF-8 const char*.
    template <typename... Args> inline void Info(const SChar* fmt, Args... args) { Internal::Write(Internal::Level::Info, fmt, args...); }
    template <typename... Args> inline void Warn(const SChar* fmt, Args... args) { Internal::Write(Internal::Level::Warn, fmt, args...); }
    template <typename... Args> inline void Error(const SChar* fmt, Args... args) { Internal::Write(Internal::Level::Error, fmt, args...); }
}
