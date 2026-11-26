#include "loopui/pch_platform.h"
#include "loopui/platform/crash/crash.h"
#include "loopui/platform/crash/crash_internal.h"

#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>

namespace Crash
{
    namespace
    {
        constexpr int c_signals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP };
        constexpr u64 c_addressMask = 0x00007FFFFFFFFFFFull;
        constexpr u32 c_maxImages = 1024;
        constexpr u32 c_maxImagePath = 512;

        struct CachedImage
        {
            u64 Base;
            u64 TextStart;
            u64 TextEnd;
            char Path[c_maxImagePath];
        };

        // Populated outside signal context so FindModule never touches dyld locks during a crash.
        CachedImage g_images[c_maxImages] = {};
        u32 g_imageCount = 0;
        bool g_dyldHookRegistered = false;

        void OnImageAdded(const struct mach_header* mh, intptr_t slide)
        {
            if (!mh || mh->magic != MH_MAGIC_64) return;

            const u64 base = (u64)(uintptr_t)mh;
            u64 textStart = 0;
            u64 textEnd = 0;

            const struct mach_header_64* header = (const struct mach_header_64*)mh;
            const u8* cursor = (const u8*)(header + 1);
            for (u32 i = 0; i < header->ncmds; ++i)
            {
                const struct load_command* cmd = (const struct load_command*)cursor;
                if (cmd->cmdsize < sizeof(struct load_command)) break;
                if (cmd->cmd == LC_SEGMENT_64 && cmd->cmdsize >= sizeof(struct segment_command_64))
                {
                    const struct segment_command_64* seg = (const struct segment_command_64*)cursor;
                    if (seg->vmsize > 0 && ((seg->initprot & VM_PROT_EXECUTE) != 0 || strncmp(seg->segname, "__TEXT", 16) == 0))
                    {
                        const u64 start = seg->vmaddr + (u64)slide;
                        const u64 end = start + seg->vmsize;
                        if (textStart == 0 || start < textStart) textStart = start;
                        if (end > textEnd) textEnd = end;
                    }
                }
                cursor += cmd->cmdsize;
            }
            if (textEnd <= textStart) return;

            Dl_info info = {};
            if (!dladdr(mh, &info) || !info.dli_fname) return;

            const u32 count = __atomic_load_n(&g_imageCount, __ATOMIC_RELAXED);
            for (u32 i = 0; i < count; ++i)
            {
                if (g_images[i].Base == base) return;
            }
            if (count >= c_maxImages) return;

            CachedImage& dst = g_images[count];
            dst.Base = base;
            dst.TextStart = textStart;
            dst.TextEnd = textEnd;
            strlcpy(dst.Path, info.dli_fname, sizeof(dst.Path));
            __atomic_store_n(&g_imageCount, count + 1, __ATOMIC_RELEASE);
        }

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
#if defined(__aarch64__)
                u64 syndrome = 0;
                if (context && context->uc_mcontext)
                {
                    pc = (u64)__darwin_arm_thread_state64_get_pc(context->uc_mcontext->__ss) & c_addressMask;
                    fp = (u64)__darwin_arm_thread_state64_get_fp(context->uc_mcontext->__ss);
                    lr = (u64)__darwin_arm_thread_state64_get_lr(context->uc_mcontext->__ss) & c_addressMask;
                    syndrome = context->uc_mcontext->__es.__esr;
                }
#elif defined(__x86_64__)
                if (context && context->uc_mcontext)
                {
                    pc = (u64)context->uc_mcontext->__ss.__rip;
                    fp = (u64)context->uc_mcontext->__ss.__rbp;
                }
#endif
                switch (signal)
                {
                    case SIGSEGV:
                    case SIGBUS:
                    {
                        fault.Kind = "access_violation";
                        fault.HasAddress = true;
                        fault.Address = info ? (u64)info->si_addr : 0;
#if defined(__aarch64__)
                        const u64 exceptionClass = syndrome >> 26;
                        if (exceptionClass == 0x20 || exceptionClass == 0x21) fault.Access = "execute";
                        else if (exceptionClass == 0x24 || exceptionClass == 0x25) fault.Access = (syndrome & 0x40) ? "write" : "read";
#endif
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
        if (!g_dyldHookRegistered)
        {
            g_dyldHookRegistered = true;
            _dyld_register_func_for_add_image(OnImageAdded);
        }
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
        // Warm thread-local thread ID outside signal context.
        (void)SCurrentThreadId();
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
        const u32 count = __atomic_load_n(&g_imageCount, __ATOMIC_ACQUIRE);
        for (u32 i = 0; i < count; ++i)
        {
            const CachedImage& image = g_images[i];
            if (address < image.TextStart || address >= image.TextEnd) continue;
            *base = image.Base;
            u32 n = 0;
            while (n + 1 < capacity && image.Path[n])
            {
                path[n] = image.Path[n];
                ++n;
            }
            if (capacity) path[n] = 0;
            return true;
        }
        return false;
    }

    void Internal::Terminate()
    {
        RestoreDefaults();
        __builtin_trap();
    }
}
