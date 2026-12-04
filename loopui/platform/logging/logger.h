#pragma once
#include "loopui/core/compiler.h"
#include "loopui/core/types/schar.h"

namespace Log
{
    void Initialize(const SChar* appName, const SChar* appDataDirectory);
    void Shutdown();

    void Info(const char* fmt, ...) S_PRINTF_FORMAT(1, 2);
    void Warn(const char* fmt, ...) S_PRINTF_FORMAT(1, 2);
    void Error(const char* fmt, ...) S_PRINTF_FORMAT(1, 2);

    namespace Internal
    {
        void FlushDeferred();
        enum class Level : u8
        {
            Info,
            Warn,
            Error,
        };

        void WriteChecked(Level level, const SChar* fmt, const SFormatArg* args, u32 count, ...);

        template <typename... Args> inline void Write(Level level, const SChar* fmt, Args... args)
        {
            static_assert(((SStrInternal::FormatArgOf<Args>() != SFormatArg::Other) && ...),
                "Log takes numbers, pointers and strings. For an SString, pass SString_Cstr(s).");
            static constexpr SFormatArg c_args[sizeof...(Args) + 1] = {SStrInternal::FormatArgOf<Args>()..., SFormatArg::Other};
            WriteChecked(level, fmt, c_args, (u32)sizeof...(Args), args...);
        }

        void DebugOutput(const char* utf8Text);
        // Lock-free, async-signal-safe write used by crash reporting.
        void WriteCrash(const char* text, u32 length);
    }

    template <typename... Args> inline void Info(const SChar* fmt, Args... args) { Internal::Write(Internal::Level::Info, fmt, args...); }
    template <typename... Args> inline void Warn(const SChar* fmt, Args... args) { Internal::Write(Internal::Level::Warn, fmt, args...); }
    template <typename... Args> inline void Error(const SChar* fmt, Args... args) { Internal::Write(Internal::Level::Error, fmt, args...); }
}
