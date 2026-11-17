#include "loopui/pch.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/core/time.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/logging/logger.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace
{
    FileSystem::File g_logFile = {};
    SLock g_logLock = {};

    void WriteToLog(const char* text, u32 length)
    {
        SLockAcquire(&g_logLock);

        if (g_logFile.IsValid())
        {
            FileSystem::Write(g_logFile, text, length);
        }

#ifdef _DEBUG
        Log::Internal::DebugOutput(text);
#endif

        SLockRelease(&g_logLock);
    }

    constexpr char TruncatedSuffix[] = "...[truncated]\n";
    constexpr SChar TruncatedSuffixW[] = S("...[truncated]\n");

    u32 CopyPrefix(char* buffer, u32 capacity, const char* prefix)
    {
        size_t length = strlen(prefix);
        if (length > capacity) length = capacity;
        memcpy(buffer, prefix, length);
        return (u32)length;
    }

    void LogMessage(const char* prefix, const char* fmt, va_list args)
    {
        char buffer[4096];
        u32 prefixLen = CopyPrefix(buffer, (u32)sizeof(buffer) - 2, prefix);
        int remaining = (int)(sizeof(buffer) - prefixLen - 2); // reserve space for \n\0
        int formattedLength = vsnprintf(buffer + prefixLen, remaining + 1, fmt, args);
        bool truncated = formattedLength < 0 || formattedLength > remaining;
        int msgLen = formattedLength < 0 ? 0 : (formattedLength > remaining ? remaining : formattedLength);
        u32 totalLen = prefixLen + (u32)msgLen;

        if (truncated)
        {
            constexpr u32 suffixLen = (u32)(sizeof(TruncatedSuffix) - 1);
            u32 writeAt = totalLen > suffixLen ? totalLen - suffixLen : 0;
            memcpy(buffer + writeAt, TruncatedSuffix, suffixLen);
            totalLen = writeAt + suffixLen;
        }
        else if (totalLen > 0 && buffer[totalLen - 1] != '\n')
        {
            buffer[totalLen++] = '\n';
            buffer[totalLen] = '\0';
        }

        WriteToLog(buffer, totalLen);
    }

    void LogMessageW(const char* prefix, const SChar* fmt, va_list args)
    {
        SChar wbuffer[2048];
        constexpr u32 wbufferCount = (u32)(sizeof(wbuffer) / sizeof(wbuffer[0]));
        u32 written = SStr_FormatV(wbuffer, wbufferCount, fmt, args);

        // SStr_FormatV truncates rather than failing, so a full buffer means the
        // message was clipped.
        bool truncated = written >= wbufferCount - 1;
        int msgLen = (int)written;

        if (truncated)
        {
            constexpr int suffixLen = (int)(sizeof(TruncatedSuffixW) / sizeof(TruncatedSuffixW[0]) - 1);
            int writeAt = msgLen > suffixLen ? msgLen - suffixLen : 0;
            memcpy(wbuffer + writeAt, TruncatedSuffixW, suffixLen * sizeof(SChar));
            msgLen = writeAt + suffixLen;
        }

        // Convert to narrow for file output
        char buffer[4096];
        u32 prefixLen = CopyPrefix(buffer, (u32)sizeof(buffer) - 2, prefix);
        int converted = (int)SStr_ToUtf8(wbuffer, (u32)msgLen, buffer + prefixLen, (u32)(sizeof(buffer) - prefixLen - 2));
        u32 totalLen = prefixLen + (u32)converted;

        if (!truncated && totalLen > 0 && buffer[totalLen - 1] != '\n')
        {
            buffer[totalLen++] = '\n';
            buffer[totalLen] = '\0';
        }

        WriteToLog(buffer, totalLen);
    }
} // namespace

void Log::Initialize(const SChar* appName, const SChar* appDataDirectory)
{
    if (!appDataDirectory || appDataDirectory[0] == u'\0') return;

    // Build a lowercase copy of appName for the filename prefix
    SChar lowerName[128];
    SStr_Copy(lowerName, appName);
    SStr_ToLowerAscii(lowerName);

    // Only the current session's log and the previous one are kept: <app>.log is rotated to
    // <app>.old.log, replacing the older one, before a fresh <app>.log is created.
    constexpr u32 c_fileNameCapacity = 160;
    SChar fileName[c_fileNameCapacity];
    SChar oldFileName[c_fileNameCapacity];
    if (SStr_Format(fileName, S("%s.log"), lowerName) >= c_fileNameCapacity) return;
    if (SStr_Format(oldFileName, S("%s.old.log"), lowerName) >= c_fileNameCapacity) return;

    SChar path[FileSystem::MaxPathLength];
    SChar oldPath[FileSystem::MaxPathLength];
    if (!FileSystem::JoinPath(appDataDirectory, fileName, path, FileSystem::MaxPathLength)) return;
    if (!FileSystem::JoinPath(appDataDirectory, oldFileName, oldPath, FileSystem::MaxPathLength)) return;

    // Fails harmlessly on first run. If another running instance still holds <app>.log, the
    // rename fails and so does CreateForWrite below, leaving that instance's log intact.
    FileSystem::RenameFile(path, oldPath);

    g_logFile = FileSystem::CreateForWrite(path);

    // Write UTF-8 BOM for easier viewing in editors
    if (g_logFile.IsValid())
    {
        const unsigned char bom[] = { 0xEF, 0xBB, 0xBF };
        FileSystem::Write(g_logFile, bom, sizeof(bom));
    }

    // The file name carries no time, so the log records when the session started.
    Time::DateTime now = Time::GetLocalDateTime();
    Info("Logger initialized %04d-%02d-%02d %02d:%02d:%02d", now.Year, now.Month, now.Day, now.Hour, now.Minute, now.Second);
}

void Log::Shutdown()
{
    Info("Logger shutting down");

    if (g_logFile.IsValid())
    {
        FileSystem::Flush(g_logFile);
        FileSystem::Close(&g_logFile);
    }
}

void Log::Info(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    LogMessage("[INFO] ", fmt, args);
    va_end(args);
}

void Log::Info(const SChar* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    LogMessageW("[INFO] ", fmt, args);
    va_end(args);
}

void Log::Warn(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    LogMessage("[WARN] ", fmt, args);
    va_end(args);
}

void Log::Warn(const SChar* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    LogMessageW("[WARN] ", fmt, args);
    va_end(args);
}

void Log::Error(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    LogMessage("[ERROR] ", fmt, args);
    va_end(args);
}

void Log::Error(const SChar* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    LogMessageW("[ERROR] ", fmt, args);
    va_end(args);
}
