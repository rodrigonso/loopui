#pragma once
#include "loopui/core/types/basictypes.h"

namespace Crash
{
    [[noreturn]] void Fail(const SChar* message, const char* expression, const char* file, int line);

    namespace Internal
    {
        constexpr const SChar* Message() { return nullptr; }
        constexpr const SChar* Message(const SChar* message) { return message; }
    }
}

#define S_FAIL_IF(condition, ...)                                                                                                          \
    do                                                                                                                                     \
    {                                                                                                                                      \
        if (condition) [[unlikely]] ::Crash::Fail(::Crash::Internal::Message(__VA_ARGS__), #condition, __FILE_NAME__, __LINE__);           \
    } while (0)

#define S_FAIL(...) ::Crash::Fail(::Crash::Internal::Message(__VA_ARGS__), nullptr, __FILE_NAME__, __LINE__)
