#include "loopui/pch_platform.h"
#include "loopui/platform/crash/crash.h"
#include "loopui/platform/crash/crash_internal.h"

#include <crtdbg.h>
#include <intrin.h>
#include <signal.h>
#include <stdlib.h>

// Windows: faults arrive as structured exceptions no handler took, and the stack is read from the
// thread's context with the unwind tables, the way the system's own unwinder reads it. That needs
// no debugging library in the app, and it works from the context of a fault as well as from here.
namespace Crash
{
    namespace
    {
        wchar_t g_widePath[1024];

#if defined(_M_X64)
        u64 ProgramCounter(const CONTEXT& context) { return context.Rip; }
#elif defined(_M_ARM64)
        u64 ProgramCounter(const CONTEXT& context) { return context.Pc; }
#else
#error "LoopUI's crash reports need a stack walker for this architecture."
#endif

        // The frames of a thread stopped at context. A stack too damaged to read ends the walk.
        u32 Walk(CONTEXT context, u64* frames, u32 capacity)
        {
            u32 count = 0;
            __try
            {
                while (count < capacity)
                {
                    const u64 pc = ProgramCounter(context);
                    if (!pc && count) break;
                    // A caller's address is where its call returns to, which may belong to the
                    // next line: one byte back is inside the call.
                    frames[count] = count && pc ? pc - 1 : pc;
                    ++count;

                    DWORD64 imageBase = 0;
#if defined(_M_ARM64)
                    // A call that never returns can end its function, leaving the return address
                    // in the next one.
                    const u64 lookup = count > 1 ? pc - 4 : pc;
#else
                    const u64 lookup = pc;
#endif
                    PRUNTIME_FUNCTION function = pc ? ::RtlLookupFunctionEntry(lookup, &imageBase, nullptr) : nullptr;
                    if (function)
                    {
                        void* handlerData = nullptr;
                        DWORD64 establisher = 0;
                        ::RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, lookup, function, &context, &handlerData, &establisher, nullptr);
                        continue;
                    }
                    // No unwind data: a leaf function, or a call through a bad pointer. The
                    // caller is where the return address says.
#if defined(_M_X64)
                    context.Rip = *(const u64*)context.Rsp;
                    context.Rsp += 8;
#else
                    if (context.Pc == context.Lr) break;
                    context.Pc = context.Lr;
#endif
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
            }
            return count;
        }

        LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS* info)
        {
            if (!Internal::Enter()) return EXCEPTION_EXECUTE_HANDLER;

            const EXCEPTION_RECORD& record = *info->ExceptionRecord;
            Internal::Fault fault = {};
            fault.HasCode = true;
            fault.Code = record.ExceptionCode;
            switch (record.ExceptionCode)
            {
                case EXCEPTION_ACCESS_VIOLATION:
                case EXCEPTION_IN_PAGE_ERROR:
                    fault.Kind = "access_violation";
                    if (record.NumberParameters >= 2)
                    {
                        const ULONG_PTR access = record.ExceptionInformation[0];
                        fault.Access = access == 0 ? "read" : access == 1 ? "write" : access == 8 ? "execute" : nullptr;
                        fault.HasAddress = true;
                        fault.Address = record.ExceptionInformation[1];
                    }
                    break;
                case EXCEPTION_STACK_OVERFLOW: fault.Kind = "stack_overflow"; break;
                case EXCEPTION_ILLEGAL_INSTRUCTION:
                case EXCEPTION_PRIV_INSTRUCTION: fault.Kind = "illegal_instruction"; break;
                case EXCEPTION_INT_DIVIDE_BY_ZERO:
                case EXCEPTION_INT_OVERFLOW:
                case EXCEPTION_FLT_DIVIDE_BY_ZERO:
                case EXCEPTION_FLT_INVALID_OPERATION:
                case EXCEPTION_FLT_OVERFLOW: fault.Kind = "arithmetic"; break;
                case EXCEPTION_BREAKPOINT: fault.Kind = "trap"; break;
                default: fault.Kind = "exception"; break;
            }
            fault.FrameCount = Walk(*info->ContextRecord, fault.Frames, Internal::MaxFrames);
            Internal::Report(fault);
            // Ends the process with the exception's code, and without the system's crash dialog.
            return EXCEPTION_EXECUTE_HANDLER;
        }

        [[noreturn]] void Abort(const SChar* message, const char* text = nullptr)
        {
            Internal::Fault fault = {};
            fault.Kind = "abort";
            fault.Message = message;
            fault.Text = text;
            Internal::Die(fault);
        }

        void OnInvalidParameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
        {
            Abort(S("The C runtime was passed an invalid argument."));
        }

        void OnPureCall() { Abort(S("A pure virtual function was called.")); }

        void OnAbort(int) { Abort(S("abort() was called.")); }

#if defined(_DEBUG)
        // The debug runtime's own checks, which would otherwise ask a person what to do.
        int OnRuntimeReport(int type, char* message, int*)
        {
            if (type == _CRT_WARN) return FALSE;
            Abort(nullptr, message);
        }
#endif
    }

    void Internal::InstallHandlers()
    {
        ::SetUnhandledExceptionFilter(OnUnhandledException);
        _set_invalid_parameter_handler(OnInvalidParameter);
        _set_purecall_handler(OnPureCall);
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        signal(SIGABRT, OnAbort);
        // assert() reports to standard error and aborts, rather than opening a dialog.
        _set_error_mode(_OUT_TO_STDERR);
#if defined(_DEBUG)
        _CrtSetReportHook2(_CRT_RPTHOOK_INSTALL, OnRuntimeReport);
#endif
    }

    void PrepareThread()
    {
        // Room for the report after the stack has run out.
        ULONG bytes = 96 * 1024;
        ::SetThreadStackGuarantee(&bytes);
    }

    S_NOINLINE u32 Internal::CaptureStack(u64* frames, u32 capacity)
    {
        CONTEXT context;
        ::RtlCaptureContext(&context);
        return Walk(context, frames, capacity);
    }

    bool Internal::FindModule(u64 address, u64* base, char* path, u32 capacity)
    {
        void* image = nullptr;
        if (!::RtlPcToFileHeader((void*)address, &image) || !image) return false;
        const DWORD length = ::GetModuleFileNameW((HMODULE)image, g_widePath, (DWORD)(sizeof(g_widePath) / sizeof(g_widePath[0])));
        if (!length || length >= sizeof(g_widePath) / sizeof(g_widePath[0])) return false;
        const int written = ::WideCharToMultiByte(CP_UTF8, 0, g_widePath, (int)length, path, (int)capacity - 1, nullptr, nullptr);
        if (written <= 0) return false;
        path[written] = 0;
        *base = (u64)image;
        return true;
    }

    void Internal::Terminate()
    {
        if (::IsDebuggerPresent()) __debugbreak();
        // A fail-fast: no unwinding, no exit handlers, and no filter that could swallow it.
        __fastfail(FAST_FAIL_FATAL_APP_EXIT);
    }
}
