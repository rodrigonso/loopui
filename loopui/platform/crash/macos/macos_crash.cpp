#include "loopui/pch_platform.h"
#include "loopui/platform/crash/crash.h"
#include "loopui/platform/crash/crash_internal.h"

#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>

// macOS: faults arrive as signals, handled on a stack of their own so that a thread which ran out
// of stack can still report. The stack is read by following frame pointers, which arm64 code
// always keeps, from the registers the signal interrupted.
namespace Crash
{
    namespace
    {
        constexpr int c_signals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP };
        // User addresses are 47 bits; the rest of a saved return address is not part of it.
        constexpr u64 c_addressMask = 0x00007FFFFFFFFFFFull;

        // The frames of the calling thread, from a frame record at fp. pc, when not zero, is the
        // innermost frame, and lr, when not zero, its caller, for a pc in code that has not yet
        // pushed a frame record. A frame pointer that leaves the thread's stack ends the walk.
        u32 Walk(u64 pc, u64 lr, u64 fp, u64* frames, u32 capacity)
        {
            const pthread_t self = pthread_self();
            const u64 top = (u64)pthread_get_stackaddr_np(self);
            const u64 bottom = top - (u64)pthread_get_stacksize_np(self);
            u32 count = 0;
            if (pc && count < capacity) frames[count++] = pc;
            if (lr && count < capacity) frames[count++] = lr - 1;
            while (count < capacity)
            {
                if (fp < bottom || fp + 16 > top || (fp & 7)) break;
                const u64* record = (const u64*)fp;
                const u64 next = record[0];
                const u64 caller = record[1] & c_addressMask;
                if (!caller) break;
                // Where the call returns to may belong to the next line: one byte back is inside
                // the call.
                frames[count++] = caller - 1;
                if (next <= fp) break;
                fp = next;
            }
            return count;
        }

        void RestoreDefaults()
        {
            struct sigaction action = {};
            action.sa_handler = SIG_DFL;
            sigemptyset(&action.sa_mask);
            for (int signal : c_signals) sigaction(signal, &action, nullptr);
        }

        void OnSignal(int signal, siginfo_t* info, void* raw)
        {
            // The default action ends the process as this signal once the handler returns: a
            // fault runs again and is not caught, and anything else is raised again below.
            RestoreDefaults();
            if (Internal::Enter())
            {
                const ucontext_t* context = (const ucontext_t*)raw;
                Internal::Fault fault = {};
                fault.HasCode = true;
                fault.Code = (u64)signal;
                u64 pc = 0;
                u64 lr = 0;
                u64 fp = 0;
                u64 syndrome = 0;
                if (context && context->uc_mcontext)
                {
                    pc = (u64)__darwin_arm_thread_state64_get_pc(context->uc_mcontext->__ss) & c_addressMask;
                    fp = (u64)__darwin_arm_thread_state64_get_fp(context->uc_mcontext->__ss);
                    lr = (u64)__darwin_arm_thread_state64_get_lr(context->uc_mcontext->__ss) & c_addressMask;
                    syndrome = context->uc_mcontext->__es.__esr;
                }
                switch (signal)
                {
                    case SIGSEGV:
                    case SIGBUS:
                    {
                        fault.Kind = "access_violation";
                        fault.HasAddress = true;
                        fault.Address = info ? (u64)info->si_addr : 0;
                        // The exception class says whether an instruction or data was touched,
                        // and for data, bit 6 says whether it was a write.
                        const u64 exceptionClass = syndrome >> 26;
                        if (exceptionClass == 0x20 || exceptionClass == 0x21) fault.Access = "execute";
                        else if (exceptionClass == 0x24 || exceptionClass == 0x25) fault.Access = (syndrome & 0x40) ? "write" : "read";
                        // A touch just past the end of the stack is the stack running out. Its
                        // address is only the guard page's, so like the Windows report it has none.
                        // It faults in a stack probe or a prologue, before the function has pushed
                        // a frame record, so its caller is the link register's.
                        const pthread_t self = pthread_self();
                        const u64 top = (u64)pthread_get_stackaddr_np(self);
                        const u64 bottom = top - (u64)pthread_get_stacksize_np(self);
                        if (fault.Address + 64 * 1024 >= bottom && fault.Address < bottom + 16 * 1024)
                        {
                            fault.Kind = "stack_overflow";
                            fault.HasAddress = false;
                            fault.Access = nullptr;
                        }
                        else lr = 0;
                        break;
                    }
                    case SIGILL: fault.Kind = "illegal_instruction"; lr = 0; break;
                    case SIGFPE: fault.Kind = "arithmetic"; lr = 0; break;
                    case SIGABRT: fault.Kind = "abort"; lr = 0; break;
                    default: fault.Kind = "trap"; lr = 0; break;
                }
                fault.FrameCount = Walk(pc, lr, fp, fault.Frames, Internal::MaxFrames);
                Internal::Report(fault);
            }
            raise(signal);
        }
    }

    void Internal::InstallHandlers()
    {
        struct sigaction action = {};
        action.sa_sigaction = OnSignal;
        action.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigemptyset(&action.sa_mask);
        for (int signal : c_signals) sigaction(signal, &action, nullptr);
    }

    void PrepareThread()
    {
        static thread_local bool prepared = false;
        if (prepared) return;
        prepared = true;
        // Lives as long as the thread, which for the threads that call this is as long as the
        // process.
        constexpr size_t size = 128 * 1024;
        void* memory = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (memory == MAP_FAILED) return;
        stack_t stack = {};
        stack.ss_sp = memory;
        stack.ss_size = size;
        sigaltstack(&stack, nullptr);
    }

    S_NOINLINE u32 Internal::CaptureStack(u64* frames, u32 capacity)
    {
        return Walk(0, 0, (u64)__builtin_frame_address(0), frames, capacity);
    }

    bool Internal::FindModule(u64 address, u64* base, char* path, u32 capacity)
    {
        Dl_info info = {};
        if (!dladdr((const void*)address, &info) || !info.dli_fbase || !info.dli_fname) return false;
        *base = (u64)info.dli_fbase;
        strlcpy(path, info.dli_fname, capacity);
        return true;
    }

    void Internal::Terminate()
    {
        // The report is written, so the trap goes to the system rather than back to OnSignal. A
        // debugger that is attached stops here.
        RestoreDefaults();
        __builtin_trap();
    }
}
