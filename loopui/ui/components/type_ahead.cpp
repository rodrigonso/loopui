#include "loopui/pch.h"
#include "loopui/ui/components/type_ahead.h"
#include "loopui/runtime/runtime.h"

namespace UI::TypeAhead
{
    namespace
    {
        constexpr u64 c_resetUs = 1000000;

        SChar Fold(SChar c) { return c >= u'A' && c <= u'Z' ? (SChar)(c - u'A' + u'a') : c; }

        bool StartsWith(SString label, const SChar* prefix, u32 length)
        {
            const u32 labelLength = SString_IsEmpty(label) ? 0 : SString_Length(label);
            if (labelLength < length) return false;
            const SChar* chars = SString_Cstr(label);
            for (u32 i = 0; i < length; i++)
            {
                if (Fold(chars[i]) != Fold(prefix[i])) return false;
            }
            return true;
        }
    }

    bool Feed(State* state, SString typed)
    {
        const u32 typedLength = SString_IsEmpty(typed) ? 0 : SString_Length(typed);
        if (!state || typedLength == 0) return false;

        const u64 now = Runtime::GetFrameTimeUs();
        if (state->Length > 0 && now - state->LastUs > c_resetUs) state->Length = 0;

        bool appended = false;
        const SChar* chars = SString_Cstr(typed);
        for (u32 i = 0; i < typedLength; i++)
        {
            const SChar c = chars[i];
            if (c < u' ' || (c == u' ' && state->Length == 0)) continue;
            if (state->Length + 1 >= sizeof(state->Buffer) / sizeof(state->Buffer[0])) break;
            state->Buffer[state->Length++] = c;
            appended = true;
        }
        if (appended) state->LastUs = now;
        return appended;
    }

    i64 Find(const State& state, i64 count, i64 current, LabelFn labelAt, void* context)
    {
        if (state.Length == 0 || count <= 0 || !labelAt) return -1;

        bool repeated = true;
        for (u32 i = 1; i < state.Length; i++) repeated &= Fold(state.Buffer[i]) == Fold(state.Buffer[0]);
        const u32 length = repeated ? 1 : state.Length;
        const i64 start = repeated ? current + 1 : max(current, (i64)0);

        for (i64 step = 0; step < count; step++)
        {
            const i64 index = ((start + step) % count + count) % count;
            if (StartsWith(labelAt(index, context), state.Buffer, length)) return index;
        }
        return -1;
    }

    void Reset(State* state)
    {
        if (state) state->Length = 0;
    }

    bool IsActive(const State& state) { return state.Length > 0 && Runtime::GetFrameTimeUs() - state.LastUs <= c_resetUs; }
}
