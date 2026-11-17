#include "loopui/pch_platform.h"
#include "loopui/platform/app_resources/app_resources_internal.h"

#import <Foundation/Foundation.h>

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

namespace
{
    struct ResourceState
    {
        CFDataRef Data = nullptr;
    };

    NSString* ToNSString(const SChar* text)
    {
        if (!text) return nil;
        u32 length = SStr_Length(text);
        return [NSString stringWithCharacters:reinterpret_cast<const unichar*>(text) length:length];
    }

    bool IsContainedPath(const char* root, const char* candidate)
    {
        size_t rootLength = ::strlen(root);
        if (rootLength == 0) return false;
        if (::strncmp(root, candidate, rootLength) != 0) return false;
        if (rootLength == 1 && root[0] == '/') return candidate[0] == '/';
        return candidate[rootLength] == '/';
    }

    AppResources::Error RealPathError()
    {
        return errno == ENOENT || errno == ENOTDIR ? AppResources::Error::NotFound : AppResources::Error::OpenFailed;
    }
}

AppResources::Error AppResources::Internal::OpenCanonical(const SChar* relativePath, View* outResource)
{
    if (!relativePath || !outResource) return Error::InvalidArgument;
    *outResource = {};

    @autoreleasepool
    {
        NSURL* resourceRoot = [[NSBundle mainBundle] resourceURL];
        NSString* relative = ToNSString(relativePath);
        if (!resourceRoot || !relative) return Error::OpenFailed;

        const char* rootFileSystemPath = [resourceRoot fileSystemRepresentation];
        if (!rootFileSystemPath) return Error::OpenFailed;

        char canonicalRoot[PATH_MAX] = {};
        if (!::realpath(rootFileSystemPath, canonicalRoot)) return RealPathError();

        NSURL* candidateURL = [resourceRoot URLByAppendingPathComponent:relative isDirectory:NO];
        const char* candidateFileSystemPath = [candidateURL fileSystemRepresentation];
        if (!candidateFileSystemPath) return Error::InvalidPath;

        char canonicalCandidate[PATH_MAX] = {};
        if (!::realpath(candidateFileSystemPath, canonicalCandidate)) return RealPathError();
        if (!IsContainedPath(canonicalRoot, canonicalCandidate)) return Error::InvalidPath;

        struct stat info = {};
        if (::stat(canonicalCandidate, &info) != 0) return RealPathError();
        if (!S_ISREG(info.st_mode)) return Error::NotFound;
        if (info.st_size <= 0) return Error::Empty;

        NSURL* canonicalURL = [NSURL fileURLWithFileSystemRepresentation:canonicalCandidate isDirectory:NO relativeToURL:nil];
        NSError* nativeError = nil;
        NSData* data = [NSData dataWithContentsOfURL:canonicalURL options:NSDataReadingMappedIfSafe error:&nativeError];
        if (!data)
        {
            return nativeError.code == NSFileReadNoSuchFileError ? Error::NotFound : Error::OpenFailed;
        }
        NSUInteger dataLength = data.length;
        if (dataLength == 0) return Error::Empty;
        if (dataLength > LONG_MAX) return Error::OpenFailed;

        ResourceState* state = (ResourceState*)::malloc(sizeof(ResourceState));
        if (!state) return Error::OpenFailed;

        CFDataRef retainedData = (__bridge CFDataRef)data;
        ::CFRetain(retainedData);
        state->Data = retainedData;

        outResource->Data = (const byte*)::CFDataGetBytePtr(retainedData);
        outResource->Size = (u64)dataLength;
        outResource->BackendState = state;
        if (!outResource->Data || outResource->Size == 0)
        {
            bool empty = outResource->Size == 0;
            ::CFRelease(state->Data);
            ::free(state);
            *outResource = {};
            return empty ? Error::Empty : Error::OpenFailed;
        }
        return Error::None;
    }
}

void AppResources::Internal::CloseBackend(View* resource)
{
    if (!resource || !resource->BackendState) return;

    ResourceState* state = (ResourceState*)resource->BackendState;
    if (state->Data) ::CFRelease(state->Data);
    ::free(state);
}
