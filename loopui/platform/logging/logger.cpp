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
    constexpr u32 c_pendingLogCapacity = 8192;

    FileSystem::File g_logFile = {};
    SLock g_logLock = {};
    SChar g_pendingPath[FileSystem::MaxPathLength] = {};
    SChar g_pendingOldPath[FileSystem::MaxPathLength] = {};
    char g_pendingBuffer[c_pendingLogCapacity] = {};
    u32 g_pendingLength = 0;
    bool g_pendingOpen = false;

    void OpenLogFileLocked()
    {
        if (!g_pendingOpen) return;
        g_pendingOpen = false;

        FileSystem::RenameFile(g_pendingPath, g_pendingOldPath);
        g_logFile = FileSystem::CreateForWrite(g_pendingPath);
        if (g_logFile.IsValid())
        {
            const unsigned char bom[] = { 0xEF, 0xBB, 0xBF };
            FileSystem::Write(g_logFile, bom, sizeof(bom));
            if (g_pendingLength > 0)
            {
                FileSystem::Write(g_logFile, g_pendingBuffer, g_pendingLength);
            }
        }
        g_pendingLength = 0;
    }

    void WriteToLog(const char* text, u32 length)
    {
        SLockAcquire(&g_logLock);

        if (g_pendingOpen)
        {
            if (length <= c_pendingLogCapacity - g_pendingLength)
            {
                memcpy(g_pendingBuffer + g_pendingLength, text, length);
                g_pendingLength += length;
            }
            else
            {
                OpenLogFileLocked();
                if (g_logFile.IsValid()) FileSystem::Write(g_logFile, text, length);
            }
        }
        else if (g_logFile.IsValid())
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
        int remaining = (int)(sizeof(buffer) - prefixLen - 2);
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
            buffer[totalLen] = '\0';
        }
        else if (totalLen > 0 && buffer[totalLen - 1] != '\n')
        {
            buffer[totalLen++] = '\n';
            buffer[totalLen] = '\0';
        }
        else
        {
            buffer[totalLen] = '\0';
        }

        WriteToLog(buffer, totalLen);
    }

    void LogMessageW(const char* prefix, const SChar* fmt, const SFormatArg* types, u32 typeCount, va_list args)
    {
        SChar wbuffer[2048];
        constexpr u32 wbufferCount = (u32)(sizeof(wbuffer) / sizeof(wbuffer[0]));
        u32 written = SStrInternal::FormatCheckedV(wbuffer, wbufferCount, fmt, types, typeCount, args);

        bool truncated = written >= wbufferCount - 1;
        int msgLen = (int)written;

        if (truncated)
        {
            constexpr int suffixLen = (int)(sizeof(TruncatedSuffixW) / sizeof(TruncatedSuffixW[0]) - 1);
            int writeAt = msgLen > suffixLen ? msgLen - suffixLen : 0;
            memcpy(wbuffer + writeAt, TruncatedSuffixW, suffixLen * sizeof(SChar));
            msgLen = writeAt + suffixLen;
        }

        char buffer[4096];
        u32 prefixLen = CopyPrefix(buffer, (u32)sizeof(buffer) - 2, prefix);
        int converted = (int)SStr_ToUtf8(wbuffer, (u32)msgLen, buffer + prefixLen, (u32)(sizeof(buffer) - prefixLen - 2));
        u32 totalLen = prefixLen + (u32)converted;

        if (!truncated && totalLen > 0 && buffer[totalLen - 1] != '\n')
        {
            buffer[totalLen++] = '\n';
        }
        buffer[totalLen] = '\0';

        WriteToLog(buffer, totalLen);
    }
}

void Log::Initialize(const SChar* appName, const SChar* appDataDirectory)
{
    if (!appDataDirectory || appDataDirectory[0] == u'\0') return;

    SChar lowerName[128];
    SStr_Copy(lowerName, appName && appName[0] ? appName : S("app"));
    SStr_ToLowerAscii(lowerName);

    constexpr u32 c_fileNameCapacity = 160;
    SChar fileName[c_fileNameCapacity];
    SChar oldFileName[c_fileNameCapacity];
    if (SStr_Format(fileName, S("%s.log"), lowerName) >= c_fileNameCapacity) return;
    if (SStr_Format(oldFileName, S("%s.old.log"), lowerName) >= c_fileNameCapacity) return;

    SChar path[FileSystem::MaxPathLength];
    SChar oldPath[FileSystem::MaxPathLength];
    if (!FileSystem::JoinPath(appDataDirectory, fileName, path, FileSystem::MaxPathLength)) return;
    if (!FileSystem::JoinPath(appDataDirectory, oldFileName, oldPath, FileSystem::MaxPathLength)) return;

    SLockAcquire(&g_logLock);
    SStr_Copy(g_pendingPath, path);
    SStr_Copy(g_pendingOldPath, oldPath);
    g_pendingLength = 0;
    g_pendingOpen = true;
    SLockRelease(&g_logLock);

    Time::DateTime now = Time::Internal::GetSystemLocalDateTime();
    Info("Logger initialized %04d-%02d-%02d %02d:%02d:%02d", now.Year, now.Month, now.Day, now.Hour, now.Minute, now.Second);
}

void Log::Internal::FlushDeferred()
{
    SLockAcquire(&g_logLock);
    OpenLogFileLocked();
    SLockRelease(&g_logLock);
}

void Log::Shutdown()
{
    Info("Logger shutting down");

    SLockAcquire(&g_logLock);
    OpenLogFileLocked();
    if (g_logFile.IsValid())
    {
        FileSystem::Flush(g_logFile);
        FileSystem::Close(&g_logFile);
    }
    SLockRelease(&g_logLock);
}

void Log::Info(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    LogMessage("[INFO] ", fmt, args);
    va_end(args);
}

void Log::Warn(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    LogMessage("[WARN] ", fmt, args);
    va_end(args);
}

void Log::Error(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    LogMessage("[ERROR] ", fmt, args);
    va_end(args);
}

void Log::Internal::WriteCrash(const char* text, u32 length)
{
    if (!text || length == 0) return;
    if (!g_logFile.IsValid() && g_pendingOpen) OpenLogFileLocked();
    if (g_logFile.IsValid())
    {
        FileSystem::Write(g_logFile, text, length);
        FileSystem::Flush(g_logFile);
    }
}

void Log::Internal::WriteChecked(Level level, const SChar* fmt, const SFormatArg* types, u32 typeCount, ...)
{
    const char* prefix = level == Level::Error ? "[ERROR] " : level == Level::Warn ? "[WARN] " : "[INFO] ";
    va_list args;
    va_start(args, typeCount);
    LogMessageW(prefix, fmt, types, typeCount, args);
    va_end(args);
}
