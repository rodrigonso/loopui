#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

namespace Ipc
{
    constexpr u32 MaxEndpointLength = 64;
    enum class Result { Success, Waiting, NotFound, AlreadyExists, Timeout, Disconnected, Error };
    struct Connection { void* Value = nullptr; };

    Result Listen(const SChar* endpoint);
    void StopListening();
    Result Accept(Connection* connection, u32 timeoutMs);
    Result Connect(const SChar* endpoint, Connection* connection, u32 timeoutMs);
    Result ReadSome(Connection connection, void* bytes, u32 capacity, u32* count, u32 timeoutMs);
    Result Write(Connection connection, const void* bytes, u32 length, u32 timeoutMs);
    void Close(Connection* connection);
    u64 PeerId(Connection connection);
    bool PeerExecutable(u64 pid, SChar* path, u32 capacity);
    bool RandomBytes(u8* bytes, u32 count);

    struct MappedFile
    {
        void* View = nullptr;
        u64 Size = 0;
        void* FileHandle = nullptr;
        void* MapHandle = nullptr;
    };
    bool OpenMappedFile(const SChar* path, u64 size, bool create, bool writable, MappedFile* out);
    void CloseMappedFile(MappedFile* file);
}
