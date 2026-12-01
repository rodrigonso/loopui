#include "loopui/pch_platform.h"

#import <Foundation/Foundation.h>

#include "loopui/platform/http/http.h"
#include "loopui/platform/http/http_internal.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/runtime/runtime.h"

#if !__has_feature(objc_arc)
#error "The NSURLSession HTTP backend requires Objective-C ARC."
#endif

namespace Http
{
    namespace
    {
        bool OnNativeResponse(RequestId requestId, NSURLSessionDataTask* task, NSURLResponse* response);
        void OnNativeData(RequestId requestId, NSURLSessionDataTask* task, NSData* data);
        void OnNativeTaskComplete(RequestId requestId, NSURLSessionTask* task, NSError* error);
        void OnNativeSessionInvalid();
        void Complete(void* data);
    }
}

@interface LoopUIHTTPSession : NSObject <NSURLSessionDataDelegate>
@property(nonatomic, strong) NSURLSession* Session;
@property(nonatomic, strong) NSOperationQueue* CallbackQueue;
- (instancetype)initWithAppName:(NSString*)appName;
- (void)enqueue:(void (^)(void))block;
- (Http::RequestId)requestIdForTask:(NSURLSessionTask*)task;
@end

@implementation LoopUIHTTPSession

- (instancetype)initWithAppName:(NSString*)appName
{
    self = [super init];
    if (!self) return nil;

    _CallbackQueue = [[NSOperationQueue alloc] init];
    _CallbackQueue.name = @"com.loopui.http.callbacks";
    _CallbackQueue.qualityOfService = NSQualityOfServiceUserInitiated;
    _CallbackQueue.maxConcurrentOperationCount = 1;

    NSURLSessionConfiguration* configuration = [NSURLSessionConfiguration ephemeralSessionConfiguration];
    // A request fails once it goes 15 seconds without progress, as on Windows. A transfer that keeps
    // making progress has no limit, so the whole-transfer timeout stays at its default of days.
    configuration.timeoutIntervalForRequest = 15.0;
    configuration.HTTPMaximumConnectionsPerHost = 8;
    configuration.URLCache = nil;
    configuration.requestCachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
    if (appName.length > 0)
    {
        configuration.HTTPAdditionalHeaders = @{ @"User-Agent" : [appName stringByAppendingString:@"/1.0"] };
    }

    _Session = [NSURLSession sessionWithConfiguration:configuration delegate:self delegateQueue:_CallbackQueue];
    return _Session ? self : nil;
}

- (void)enqueue:(void (^)(void))block
{
    [_CallbackQueue addOperationWithBlock:block];
}

- (Http::RequestId)requestIdForTask:(NSURLSessionTask*)task
{
    long long value = task.taskDescription.longLongValue;
    return value > 0 && value <= UINT32_MAX ? (Http::RequestId)value : Http::InvalidRequestId;
}

- (void)URLSession:(NSURLSession*)session
              dataTask:(NSURLSessionDataTask*)dataTask
    didReceiveResponse:(NSURLResponse*)response
     completionHandler:(void (^)(NSURLSessionResponseDisposition disposition))completionHandler
{
    (void)session;
    Http::RequestId requestId = [self requestIdForTask:dataTask];
    bool allow = requestId != Http::InvalidRequestId && Http::OnNativeResponse(requestId, dataTask, response);
    completionHandler(allow ? NSURLSessionResponseAllow : NSURLSessionResponseCancel);
}

- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)dataTask didReceiveData:(NSData*)data
{
    (void)session;
    Http::RequestId requestId = [self requestIdForTask:dataTask];
    if (requestId != Http::InvalidRequestId)
    {
        Http::OnNativeData(requestId, dataTask, data);
    }
}

- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error
{
    (void)session;
    Http::RequestId requestId = [self requestIdForTask:task];
    if (requestId != Http::InvalidRequestId)
    {
        Http::OnNativeTaskComplete(requestId, task, error);
    }
}

// The session's last delegate message: no task callback follows it.
- (void)URLSession:(NSURLSession*)session didBecomeInvalidWithError:(NSError*)error
{
    (void)session;
    (void)error;
    Http::OnNativeSessionInvalid();
}

@end

namespace Http
{
    namespace
    {
        constexpr u32 c_maxRequestSlots = 8;
        constexpr size_t c_megabyte = 1024 * 1024;
        constexpr size_t c_requestArenaBytes = Internal::c_requestArenaReserveBytes;
        constexpr size_t c_maxRequestStorageBytes = Internal::c_maxRequestBytes;
        constexpr size_t c_maxResponseBodyBytes = Internal::c_maxResponseBodyBytes;
        constexpr size_t c_maxResponseHeaderBytes = 1 * c_megabyte;
        constexpr size_t c_parserArenaHeadroomBytes = 16 * c_megabyte;

        struct StoredHeader
        {
            SChar* Name;
            SChar* Value;
        };

        struct Entry
        {
            Response Public;
            SArena Arena;
            ParseFn ParseCallback;
            ResponseFn ResponseCallback;
            Runtime::EventQueue::Queue* Completions;

            void* NativeTask;
            u32 CompletionClaimed;
            u32 EventPosted;
            u32 ResponseStarted;
            u32 Abandoned;
            u32 Parsing;

            SChar* Url;
            StoredHeader* RequestHeaders;
            u32 RequestHeaderCount;
            void* RequestBody;
            u32 RequestBodyLength;

            StoredHeader* ResponseHeaders;
            u32 ResponseHeaderCount;
        };

        struct HTTPSystem
        {
            SArena Arena;
            Entry Entries[c_maxRequestSlots];
            void* NativeSession;
            SChar AppName[128];
            u32 NextRequestId;
            u32 EntriesInUse;
            SLock Lock;
            SEvent ParseDone;
        };

        HTTPSystem* g_httpSystem = nullptr;

        // Outside the system's memory, which Shutdown frees once the session's delegate queue is
        // done with it.
        u32 g_shuttingDown = 0;
        dispatch_semaphore_t g_sessionInvalid = nil;

        bool IsShuttingDown() { return !g_httpSystem || SAtomicLoad(&g_shuttingDown) != 0; }

        void OnNativeSessionInvalid()
        {
            if (g_sessionInvalid) dispatch_semaphore_signal(g_sessionInvalid);
        }

        LoopUIHTTPSession* NativeSession()
        {
            HTTPSystem* system = g_httpSystem;
            return system && system->NativeSession ? (__bridge LoopUIHTTPSession*)system->NativeSession : nil;
        }

        NSString* NSStringFromSChar(const SChar* string)
        {
            if (!string) return nil;
            static_assert(sizeof(SChar) == sizeof(unichar));
            return [[NSString alloc] initWithCharacters:(const unichar*)string length:SStr_Length(string)];
        }

        SChar* CopyNSString(SArena* arena, NSString* string)
        {
            if (!string) return nullptr;

            const NSUInteger length = string.length;
            S_FAIL_IF(length > UINT32_MAX);
            const size_t characterCount = (size_t)length + 1;
            SChar* copy = (SChar*)SArena_Alloc(arena, characterCount * sizeof(SChar), alignof(SChar));
            S_FAIL_IF(copy == nullptr);

            if (length > 0)
            {
                [string getCharacters:(unichar*)copy range:NSMakeRange(0, length)];
            }
            copy[length] = u'\0';
            return copy;
        }

        SChar* CopySChar(SArena* arena, const SChar* source)
        {
            const u32 length = SStr_Length(source);
            S_FAIL_IF(length == UINT32_MAX);
            const u32 capacity = length + 1;
            SChar* copy = (SChar*)SArena_Alloc(arena, (size_t)capacity * sizeof(SChar), alignof(SChar));
            S_FAIL_IF(copy == nullptr);
            SStr_CopyCounted(copy, capacity, source, length);
            return copy;
        }

        bool IsHeaderNameCharacter(SChar character)
        {
            return (character >= u'a' && character <= u'z') || (character >= u'A' && character <= u'Z')
                   || (character >= u'0' && character <= u'9') || character == u'!' || character == u'#' || character == u'$'
                   || character == u'%' || character == u'&' || character == u'\'' || character == u'*' || character == u'+'
                   || character == u'-' || character == u'.' || character == u'^' || character == u'_' || character == u'`'
                   || character == u'|' || character == u'~';
        }

        bool TryAddSize(size_t* value, size_t addend)
        {
            if (addend > SIZE_MAX - *value) return false;
            *value += addend;
            return true;
        }

        bool TryAddAllocation(size_t* used, size_t bytes, size_t alignment)
        {
            const size_t alignmentMask = alignment - 1;
            if (*used > SIZE_MAX - alignmentMask) return false;
            const size_t aligned = (*used + alignmentMask) & ~alignmentMask;
            if (bytes > SIZE_MAX - aligned) return false;
            *used = aligned + bytes;
            return true;
        }

        bool TryAddSCharAllocation(size_t* used, u32 length)
        {
            const size_t characterCount = (size_t)length + 1;
            if (characterCount > SIZE_MAX / sizeof(SChar)) return false;
            return TryAddAllocation(used, characterCount * sizeof(SChar), alignof(SChar));
        }

        bool EstimateRequestStorage(const Request& request, size_t* outBytes)
        {
            size_t used = 0;
            if (!TryAddSCharAllocation(&used, SStr_Length(request.Url))) return false;

            if (request.HeaderCount > 0)
            {
                const size_t headerCount = request.HeaderCount;
                if (headerCount > SIZE_MAX / sizeof(StoredHeader)) return false;
                if (!TryAddAllocation(&used, headerCount * sizeof(StoredHeader), alignof(StoredHeader)))
                {
                    return false;
                }

                for (u32 i = 0; i < request.HeaderCount; i++)
                {
                    if (!TryAddSCharAllocation(&used, SStr_Length(request.Headers[i].Name))
                        || !TryAddSCharAllocation(&used, SStr_Length(request.Headers[i].Value)))
                    {
                        return false;
                    }
                }
            }

            if (request.BodyLengthBytes > 0 && !TryAddAllocation(&used, request.BodyLengthBytes, alignof(byte)))
            {
                return false;
            }

            *outBytes = used;
            return true;
        }

        bool ValidateRequest(const Request& request)
        {
            if (!request.Url || request.Url[0] == u'\0') return false;
            if (!Internal::MethodName(request.Method)) return false;
            if (request.HeaderCount > 0 && !request.Headers) return false;
            if (request.BodyLengthBytes > 0 && !request.Body) return false;
            if (request.Method == Method::Get && request.BodyLengthBytes > 0) return false;

            for (u32 i = 0; i < request.HeaderCount; i++)
            {
                const Header& header = request.Headers[i];
                if (!header.Name || !header.Value || header.Name[0] == u'\0') return false;

                for (const SChar* character = header.Name; *character; character++)
                {
                    if (!IsHeaderNameCharacter(*character)) return false;
                }

                for (const SChar* character = header.Value; *character; character++)
                {
                    if (*character == u'\r' || *character == u'\n') return false;
                }
            }

            if (request.PreallocateResponseBytes > c_maxResponseBodyBytes) return false;

            size_t requestStorageBytes = 0;
            if (!EstimateRequestStorage(request, &requestStorageBytes) || requestStorageBytes > c_maxRequestStorageBytes)
            {
                return false;
            }

            size_t requiredCapacity = requestStorageBytes;
            if (!TryAddSize(&requiredCapacity, request.PreallocateResponseBytes)
                || !TryAddSize(&requiredCapacity, c_parserArenaHeadroomBytes) || requiredCapacity > c_requestArenaBytes)
            {
                return false;
            }

            @autoreleasepool
            {
                @try
                {
                    NSString* urlString = NSStringFromSChar(request.Url);
                    if (!urlString) return false;

                    NSURLComponents* components = [NSURLComponents componentsWithString:urlString];
                    NSString* scheme = components.scheme.lowercaseString;
                    if (!components || !([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"])
                        || components.host.length == 0 || components.user.length != 0 || components.password.length != 0)
                    {
                        return false;
                    }

                    NSURL* url = components.URL;
                    if (!url || !url.absoluteURL) return false;
                }
                @catch (NSException* exception)
                {
                    (void)exception;
                    return false;
                }
            }
            return true;
        }

        Entry* FindEntryForIdLocked(RequestId requestId)
        {
            HTTPSystem* system = g_httpSystem;
            for (u32 i = 0; i < c_maxRequestSlots; i++)
            {
                if (system->Entries[i].Public.Id == requestId)
                {
                    return &system->Entries[i];
                }
            }
            return nullptr;
        }

        Entry* FindEntryForTaskLocked(RequestId requestId, NSURLSessionTask* task)
        {
            Entry* entry = FindEntryForIdLocked(requestId);
            if (!entry || !entry->NativeTask) return nullptr;
            return (__bridge NSURLSessionTask*)entry->NativeTask == task ? entry : nullptr;
        }

        Entry* FindEntryForResponseLocked(Response* response)
        {
            HTTPSystem* system = g_httpSystem;
            for (u32 i = 0; i < c_maxRequestSlots; i++)
            {
                Entry* entry = &system->Entries[i];
                if (entry->Public.Id != InvalidRequestId && &entry->Public == response)
                {
                    return entry;
                }
            }
            return nullptr;
        }

        bool RequestIdInUseLocked(RequestId requestId) { return FindEntryForIdLocked(requestId) != nullptr; }

        RequestId NextRequestIdLocked(HTTPSystem* system)
        {
            do
            {
                RequestId requestId = system->NextRequestId++;
                if (system->NextRequestId == InvalidRequestId)
                {
                    system->NextRequestId = 1;
                }
                if (requestId != InvalidRequestId && !RequestIdInUseLocked(requestId))
                {
                    return requestId;
                }
            } while (true);
        }

        Entry* AcquireEntry()
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || IsShuttingDown()) return nullptr;

            SLockAcquire(&system->Lock);
            if (system->EntriesInUse >= c_maxRequestSlots || IsShuttingDown())
            {
                SLockRelease(&system->Lock);
                return nullptr;
            }

            for (u32 i = 0; i < c_maxRequestSlots; i++)
            {
                Entry* entry = &system->Entries[i];
                if (entry->Public.Id != InvalidRequestId) continue;

                SArena preservedArena = entry->Arena;
                memset(entry, 0, sizeof(*entry));
                entry->Arena = preservedArena;
                if (!entry->Arena.Base)
                {
                    entry->Arena = SArena_MakeWithReserve(c_requestArenaBytes, "http request");
                }

                entry->Public.Id = NextRequestIdLocked(system);
                entry->Public.Arena = &entry->Arena;
                system->EntriesInUse++;
                SLockRelease(&system->Lock);
                return entry;
            }

            SLockRelease(&system->Lock);
            return nullptr;
        }

        Entry* ClaimCompletion(RequestId requestId)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system) return nullptr;

            Entry* claimed = nullptr;
            SLockAcquire(&system->Lock);
            Entry* entry = FindEntryForIdLocked(requestId);
            if (entry && entry->CompletionClaimed == 0 && !IsShuttingDown())
            {
                entry->CompletionClaimed = 1;
                claimed = entry;
            }
            SLockRelease(&system->Lock);
            return claimed;
        }

        bool TryAddNSStringAllocation(size_t* used, NSString* string)
        {
            if (!string) return true;

            const NSUInteger length = string.length;
            if (length > UINT32_MAX) return false;
            return TryAddSCharAllocation(used, (u32)length);
        }

        bool ResponseHeadersFit(Entry* entry, NSHTTPURLResponse* response)
        {
            size_t used = entry->Arena.Used;
            const size_t headerStart = used;
            NSDictionary* fields = response.allHeaderFields;
            const NSUInteger count = fields.count;
            if (count > UINT32_MAX || count > SIZE_MAX / sizeof(StoredHeader))
            {
                return false;
            }

            if (count > 0 && !TryAddAllocation(&used, count * sizeof(StoredHeader), alignof(StoredHeader)))
            {
                return false;
            }

            for (id key in fields)
            {
                id value = fields[key];
                NSString* name = [key isKindOfClass:[NSString class]] ? (NSString*)key : [key description];
                NSString* stringValue = [value isKindOfClass:[NSString class]] ? (NSString*)value : [value description];
                if (!name || !stringValue) continue;

                if (!TryAddNSStringAllocation(&used, name) || !TryAddNSStringAllocation(&used, stringValue))
                {
                    return false;
                }
            }

            if (used < headerStart || used - headerStart > c_maxResponseHeaderBytes)
            {
                return false;
            }

            size_t required = used;
            if (!TryAddSize(&required, c_parserArenaHeadroomBytes)) return false;
            return required <= entry->Arena.Reserved;
        }

        bool ResponseChunkFits(Entry* entry, NSUInteger chunkLength)
        {
            const u64 bodyLength = entry->Public.BodyLengthBytes;
            if (bodyLength > c_maxResponseBodyBytes || chunkLength > c_maxResponseBodyBytes - bodyLength)
            {
                return false;
            }

            size_t used = entry->Arena.Used;
            if (chunkLength > 0 && !TryAddAllocation(&used, chunkLength, alignof(byte)))
            {
                return false;
            }

            if (!TryAddSize(&used, c_parserArenaHeadroomBytes)) return false;
            return used <= entry->Arena.Reserved;
        }

        void CopyResponseHeaders(Entry* entry, NSHTTPURLResponse* response)
        {
            NSDictionary* fields = response.allHeaderFields;
            const NSUInteger count = fields.count;
            if (count == 0) return;

            S_FAIL_IF(count > UINT32_MAX);
            StoredHeader* headers = (StoredHeader*)SArena_Alloc(&entry->Arena, count * sizeof(StoredHeader), alignof(StoredHeader));
            S_FAIL_IF(headers == nullptr);

            u32 written = 0;
            for (id key in fields)
            {
                id value = fields[key];
                NSString* name = [key isKindOfClass:[NSString class]] ? (NSString*)key : [key description];
                NSString* stringValue = [value isKindOfClass:[NSString class]] ? (NSString*)value : [value description];
                if (!name || !stringValue) continue;

                headers[written].Name = CopyNSString(&entry->Arena, name);
                headers[written].Value = CopyNSString(&entry->Arena, stringValue);
                written++;
            }

            entry->ResponseHeaders = headers;
            entry->ResponseHeaderCount = written;
        }

        void SetDataLengthError(Entry* entry)
        {
            entry->Public.Error = Error::InvalidResponse;
            entry->Public.Platform.Domain = CopyNSString(&entry->Arena, NSURLErrorDomain);
            entry->Public.Platform.Code = (i64)NSURLErrorDataLengthExceedsMaximum;
        }

        void ApplyNativeError(Entry* entry, NSError* error)
        {
            entry->Public.Platform.Domain = CopyNSString(&entry->Arena, error.domain);
            entry->Public.Platform.Code = (i64)error.code;
            if ([error.domain isEqualToString:NSURLErrorDomain] && error.code == NSURLErrorCancelled)
            {
                entry->Public.Error = Error::Cancelled;
            }
            else if ([error.domain isEqualToString:NSURLErrorDomain] && error.code == NSURLErrorDataLengthExceedsMaximum)
            {
                entry->Public.Error = Error::InvalidResponse;
            }
            else
            {
                entry->Public.Error = Error::Transport;
            }
        }

        void* ReleaseEntry(Entry* entry);
        void ReleaseNativeTask(void* handle);

        void FinishClaimedCompletion(RequestId requestId)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || IsShuttingDown()) return;

            ParseFn parseCallback = nullptr;
            Entry* entry = nullptr;
            bool live = false;

            SLockAcquire(&system->Lock);
            entry = FindEntryForIdLocked(requestId);
            if (entry && entry->CompletionClaimed != 0 && entry->EventPosted == 0 && entry->Abandoned == 0)
            {
                parseCallback = entry->ParseCallback;
                if (parseCallback) entry->Parsing = 1;
                live = true;
            }
            SLockRelease(&system->Lock);
            if (!entry || IsShuttingDown()) return;

            if (live) Internal::LogFailure(entry->Public, entry->Url);
            if (parseCallback)
            {
                parseCallback(&entry->Public);
                SLockAcquire(&system->Lock);
                entry = FindEntryForIdLocked(requestId);
                if (entry) entry->Parsing = 0;
                SLockRelease(&system->Lock);
                SEventSignal(&system->ParseDone);
            }
            if (IsShuttingDown()) return;

            bool release = false;
            SLockAcquire(&system->Lock);
            entry = FindEntryForIdLocked(requestId);
            if (entry && entry->CompletionClaimed != 0 && entry->EventPosted == 0 && !IsShuttingDown())
            {
                if (entry->Abandoned != 0) release = true;
                else
                {
                    entry->EventPosted = 1;
                    Runtime::EventQueue::Call(entry->Completions, Complete, (void*)(uintptr_t)requestId);
                }
            }
            SLockRelease(&system->Lock);

            if (release) ReleaseNativeTask(ReleaseEntry(entry));
        }

        bool OnNativeResponse(RequestId requestId, NSURLSessionDataTask* task, NSURLResponse* response)
        {
            @autoreleasepool
            {
                HTTPSystem* system = g_httpSystem;
                if (!system || IsShuttingDown()) return false;

                bool allow = false;
                bool complete = false;

                SLockAcquire(&system->Lock);
                Entry* entry = FindEntryForTaskLocked(requestId, task);
                if (entry && entry->CompletionClaimed == 0 && !IsShuttingDown())
                {
                    NSHTTPURLResponse* httpResponse =
                        [response isKindOfClass:[NSHTTPURLResponse class]] ? (NSHTTPURLResponse*)response : nil;
                    const NSInteger statusCode = httpResponse ? httpResponse.statusCode : -1;

                    if (!httpResponse || statusCode < 0 || (u64)statusCode > UINT32_MAX || entry->ResponseStarted != 0)
                    {
                        entry->CompletionClaimed = 1;
                        entry->Public.Error = Error::InvalidResponse;
                        complete = true;
                    }
                    else if (!ResponseHeadersFit(entry, httpResponse))
                    {
                        entry->CompletionClaimed = 1;
                        SetDataLengthError(entry);
                        complete = true;
                    }
                    else
                    {
                        entry->ResponseStarted = 1;
                        entry->Public.StatusCode = (u32)statusCode;
                        if (entry->Public.StatusCode < 200 || entry->Public.StatusCode >= 300)
                        {
                            entry->Public.Error = Error::HttpStatus;
                        }
                        CopyResponseHeaders(entry, httpResponse);

                        const long long expectedLength = response.expectedContentLength;
                        if (expectedLength > 0 && (u64)expectedLength > c_maxResponseBodyBytes)
                        {
                            entry->CompletionClaimed = 1;
                            SetDataLengthError(entry);
                            complete = true;
                        }
                        else
                        {
                            allow = true;
                        }
                    }
                }
                SLockRelease(&system->Lock);

                if (complete)
                {
                    [task cancel];
                    FinishClaimedCompletion(requestId);
                }
                return allow;
            }
        }

        void OnNativeData(RequestId requestId, NSURLSessionDataTask* task, NSData* data)
        {
            @autoreleasepool
            {
                HTTPSystem* system = g_httpSystem;
                if (!system || IsShuttingDown()) return;

                bool complete = false;
                SLockAcquire(&system->Lock);
                Entry* entry = FindEntryForTaskLocked(requestId, task);
                if (entry && entry->CompletionClaimed == 0 && !IsShuttingDown())
                {
                    const NSUInteger length = data.length;
                    if (entry->ResponseStarted == 0)
                    {
                        entry->CompletionClaimed = 1;
                        entry->Public.Error = Error::InvalidResponse;
                        complete = true;
                    }
                    else if (!ResponseChunkFits(entry, length))
                    {
                        entry->CompletionClaimed = 1;
                        SetDataLengthError(entry);
                        complete = true;
                    }
                    else if (length > 0)
                    {
                        void* chunk = SArena_Alloc(&entry->Arena, length, alignof(byte));
                        S_FAIL_IF(chunk == nullptr);
                        memcpy(chunk, data.bytes, length);
                        if (!entry->Public.Body)
                        {
                            entry->Public.Body = (const u8*)chunk;
                        }
                        entry->Public.BodyLengthBytes += (u64)length;
                    }
                }
                SLockRelease(&system->Lock);

                if (complete)
                {
                    [task cancel];
                    FinishClaimedCompletion(requestId);
                }
            }
        }

        void OnNativeTaskComplete(RequestId requestId, NSURLSessionTask* task, NSError* error)
        {
            @autoreleasepool
            {
                HTTPSystem* system = g_httpSystem;
                if (!system || IsShuttingDown()) return;

                bool complete = false;
                SLockAcquire(&system->Lock);
                Entry* entry = FindEntryForTaskLocked(requestId, task);
                if (entry && entry->CompletionClaimed == 0 && !IsShuttingDown())
                {
                    entry->CompletionClaimed = 1;
                    if (error)
                    {
                        ApplyNativeError(entry, error);
                    }
                    else if (entry->ResponseStarted == 0)
                    {
                        entry->Public.Error = Error::InvalidResponse;
                    }
                    complete = true;
                }
                SLockRelease(&system->Lock);

                if (complete)
                {
                    FinishClaimedCompletion(requestId);
                }
            }
        }

        void QueueSyntheticCompletion(RequestId requestId, Error error, NSString* domain, i64 code)
        {
            LoopUIHTTPSession* session = NativeSession();
            S_FAIL_IF(session == nil && !IsShuttingDown());
            if (!session) return;

            [session enqueue:^{
                @autoreleasepool
                {
                    Entry* entry = ClaimCompletion(requestId);
                    if (!entry) return;

                    entry->Public.Error = error;
                    entry->Public.Platform.Domain = domain ? CopyNSString(&entry->Arena, domain) : nullptr;
                    entry->Public.Platform.Code = code;
                    FinishClaimedCompletion(requestId);
                }
            }];
        }

        void QueueCancelledCompletion(RequestId requestId)
        {
            LoopUIHTTPSession* session = NativeSession();
            S_FAIL_IF(session == nil && !IsShuttingDown());
            if (!session) return;
            [session enqueue:^{
                FinishClaimedCompletion(requestId);
            }];
        }

        void* ReleaseEntry(Entry* entry)
        {
            HTTPSystem* system = g_httpSystem;
            void* nativeTask = nullptr;

            SLockAcquire(&system->Lock);
            nativeTask = entry->NativeTask;
            entry->NativeTask = nullptr;
            entry->Public.Id = InvalidRequestId;
            SArena_ResetAndDecommit(&entry->Arena);
            if (system->EntriesInUse > 0)
            {
                system->EntriesInUse--;
            }
            SLockRelease(&system->Lock);
            return nativeTask;
        }

        void ReleaseNativeTask(void* handle)
        {
            if (!handle) return;
            NSURLSessionDataTask* task = (__bridge_transfer NSURLSessionDataTask*)handle;
            (void)task;
        }

        void CopyRequestData(Entry* entry, const Request& request)
        {
            entry->Public.UserData = request.UserData;
            entry->ParseCallback = request.ParseCallback;
            entry->ResponseCallback = request.ResponseCallback;
            entry->Url = CopySChar(&entry->Arena, request.Url);

            if (request.HeaderCount > 0)
            {
                entry->RequestHeaders =
                    (StoredHeader*)SArena_Alloc(&entry->Arena, request.HeaderCount * sizeof(StoredHeader), alignof(StoredHeader));
                S_FAIL_IF(entry->RequestHeaders == nullptr);
                entry->RequestHeaderCount = request.HeaderCount;

                for (u32 i = 0; i < request.HeaderCount; i++)
                {
                    entry->RequestHeaders[i].Name = CopySChar(&entry->Arena, request.Headers[i].Name);
                    entry->RequestHeaders[i].Value = CopySChar(&entry->Arena, request.Headers[i].Value);
                }
            }

            if (request.BodyLengthBytes > 0)
            {
                entry->RequestBody = SArena_Alloc(&entry->Arena, request.BodyLengthBytes, alignof(byte));
                S_FAIL_IF(entry->RequestBody == nullptr);
                memcpy(entry->RequestBody, request.Body, request.BodyLengthBytes);
                entry->RequestBodyLength = request.BodyLengthBytes;
            }

            if (request.PreallocateResponseBytes > 0)
            {
                SArena_BeginWrite(&entry->Arena, request.PreallocateResponseBytes);
                SArena_EndWrite(&entry->Arena, 0);
            }
        }

        NSMutableURLRequest* BuildNativeRequest(Entry* entry, Method method)
        {
            NSString* urlString = NSStringFromSChar(entry->Url);
            NSURL* url = [NSURL URLWithString:urlString];
            if (!url) return nil;

            NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:url
                                                                   cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                               timeoutInterval:15.0];
            request.HTTPMethod = NSStringFromSChar(Internal::MethodName(method));

            for (u32 i = 0; i < entry->RequestHeaderCount; i++)
            {
                StoredHeader* header = &entry->RequestHeaders[i];
                [request addValue:NSStringFromSChar(header->Value) forHTTPHeaderField:NSStringFromSChar(header->Name)];
            }

            if (entry->RequestBodyLength > 0)
            {
                request.HTTPBody = [NSData dataWithBytes:entry->RequestBody length:entry->RequestBodyLength];
            }
            return request;
        }
        LoopUIHTTPSession* EnsureSession()
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || IsShuttingDown()) return nil;

            SLockAcquire(&system->Lock);
            if (!system->NativeSession && !IsShuttingDown())
            {
                g_sessionInvalid = dispatch_semaphore_create(0);
                @autoreleasepool
                {
                    LoopUIHTTPSession* session = [[LoopUIHTTPSession alloc] initWithAppName:NSStringFromSChar(system->AppName)];
                    S_FAIL_IF(session == nil);
                    system->NativeSession = (__bridge_retained void*)session;
                }
            }
            LoopUIHTTPSession* result =
                system->NativeSession && !IsShuttingDown() ? (__bridge LoopUIHTTPSession*)system->NativeSession : nil;
            SLockRelease(&system->Lock);
            return result;
        }
    }

    void Initialize(const SChar* appName)
    {
        S_FAIL_IF(g_httpSystem, S("HTTP is already initialized"));
        SArena arena = SArena_MakeSmall("http");
        HTTPSystem* system = SArena_PushAndZeroStruct(&arena, HTTPSystem);
        system->Arena = arena;
        system->NextRequestId = 1;
        SStr_Copy(system->AppName, appName && appName[0] ? appName : S("LoopUI"));
        SAtomicStore(&g_shuttingDown, 0);
        g_sessionInvalid = nil;
        g_httpSystem = system;
    }

    RequestId Start(const Request& request)
    {
        if (!ValidateRequest(request)) return InvalidRequestId;
        Runtime::EventQueue::Queue* completions = Runtime::EventQueue::Current();
        S_FAIL_IF(!completions, S("Requests are started from a context's frame thread"));
        LoopUIHTTPSession* session = EnsureSession();
        if (!session) return InvalidRequestId;

        Entry* entry = AcquireEntry();
        if (!entry) return InvalidRequestId;

        const RequestId requestId = entry->Public.Id;
        entry->Completions = completions;
        CopyRequestData(entry, request);

        @autoreleasepool
        {
            @try
            {
                NSMutableURLRequest* nativeRequest = BuildNativeRequest(entry, request.Method);
                if (!nativeRequest)
                {
                    QueueSyntheticCompletion(requestId, Error::Transport, NSURLErrorDomain, NSURLErrorBadURL);
                    return requestId;
                }

                NSURLSessionDataTask* task = [session.Session dataTaskWithRequest:nativeRequest];
                if (!task)
                {
                    QueueSyntheticCompletion(requestId, Error::Transport, NSURLErrorDomain, NSURLErrorUnknown);
                    return requestId;
                }
                task.taskDescription = [NSString stringWithFormat:@"%u", requestId];

                HTTPSystem* system = g_httpSystem;
                bool installed = false;
                SLockAcquire(&system->Lock);
                Entry* current = FindEntryForIdLocked(requestId);
                if (current && current->CompletionClaimed == 0)
                {
                    current->NativeTask = (__bridge_retained void*)task;
                    installed = true;
                }
                SLockRelease(&system->Lock);

                if (installed)
                {
                    [task resume];
                }
                else
                {
                    [task cancel];
                }
            }
            @catch (NSException* exception)
            {
                (void)exception;
                QueueSyntheticCompletion(requestId, Error::Transport, NSURLErrorDomain, NSURLErrorUnknown);
            }
        }

        return requestId;
    }

    void Cancel(RequestId requestId)
    {
        if (requestId == InvalidRequestId) return;

        HTTPSystem* system = g_httpSystem;
        if (!system || IsShuttingDown()) return;

        NSURLSessionDataTask* nativeTask = nil;
        bool claimed = false;

        SLockAcquire(&system->Lock);
        Entry* entry = FindEntryForIdLocked(requestId);
        if (entry && entry->CompletionClaimed == 0)
        {
            entry->CompletionClaimed = 1;
            entry->Public.Error = Error::Cancelled;
            entry->Public.Platform = {};
            if (entry->NativeTask)
            {
                nativeTask = (__bridge NSURLSessionDataTask*)entry->NativeTask;
            }
            claimed = true;
        }
        SLockRelease(&system->Lock);

        if (!claimed) return;

        [nativeTask cancel];
        QueueCancelledCompletion(requestId);
    }

    const SChar* GetResponseHeader(Response* response, const SChar* name)
    {
        if (!response || !name || name[0] == u'\0') return nullptr;

        HTTPSystem* system = g_httpSystem;
        if (!system) return nullptr;

        const SChar* result = nullptr;
        SLockAcquire(&system->Lock);
        Entry* entry = FindEntryForResponseLocked(response);
        if (entry)
        {
            for (u32 i = 0; i < entry->ResponseHeaderCount; i++)
            {
                StoredHeader* header = &entry->ResponseHeaders[i];
                if (SStr_CompareIgnoreCaseAscii(header->Name, name) == 0)
                {
                    result = header->Value;
                    break;
                }
            }
        }
        SLockRelease(&system->Lock);
        return result;
    }

    namespace
    {
        void Complete(void* data)
        {
            const RequestId requestId = (RequestId)(uintptr_t)data;
            HTTPSystem* system = g_httpSystem;
            if (!system) return;

            Entry* entry = nullptr;
            ResponseFn responseCallback = nullptr;
            bool invokeCallback = false;

            SLockAcquire(&system->Lock);
            entry = FindEntryForIdLocked(requestId);
            if (entry && entry->CompletionClaimed != 0 && entry->EventPosted == 1)
            {
                entry->EventPosted = 2;
                responseCallback = entry->ResponseCallback;
                invokeCallback = !IsShuttingDown();
            }
            else
            {
                entry = nullptr;
            }
            SLockRelease(&system->Lock);
            if (!entry) return;

            if (invokeCallback && responseCallback)
            {
                responseCallback(&entry->Public);
            }

            ReleaseNativeTask(ReleaseEntry(entry));
        }
    }

    u32 InFlight(Runtime::EventQueue::Queue* queue)
    {
        HTTPSystem* system = g_httpSystem;
        if (!system) return 0;
        u32 count = 0;
        SLockAcquire(&system->Lock);
        for (const Entry& entry : system->Entries)
        {
            if (entry.Public.Id != InvalidRequestId && entry.Completions == queue) count++;
        }
        SLockRelease(&system->Lock);
        return count;
    }

    void Internal::ReleaseQueue(Runtime::EventQueue::Queue* queue)
    {
        HTTPSystem* system = g_httpSystem;
        if (!system || IsShuttingDown()) return;

        Entry* queued[c_maxRequestSlots] = {};
        NSURLSessionDataTask* tasks[c_maxRequestSlots] = {};
        RequestId cancelled[c_maxRequestSlots] = {};
        u32 queuedCount = 0, taskCount = 0, cancelledCount = 0;
        SLockAcquire(&system->Lock);
        for (Entry& entry : system->Entries)
        {
            if (entry.Public.Id == InvalidRequestId || entry.Completions != queue) continue;
            entry.Abandoned = 1;
            if (entry.EventPosted == 1) queued[queuedCount++] = &entry;
            else if (entry.CompletionClaimed == 0)
            {
                entry.CompletionClaimed = 1;
                entry.Public.Error = Error::Cancelled;
                if (entry.NativeTask) tasks[taskCount++] = (__bridge NSURLSessionDataTask*)entry.NativeTask;
                cancelled[cancelledCount++] = entry.Public.Id;
            }
        }
        SLockRelease(&system->Lock);

        for (u32 i = 0; i < taskCount; i++) [tasks[i] cancel];
        for (u32 i = 0; i < cancelledCount; i++) QueueCancelledCompletion(cancelled[i]);
        for (u32 i = 0; i < queuedCount; i++) ReleaseNativeTask(ReleaseEntry(queued[i]));

        for (;;)
        {
            bool parsing = false;
            SLockAcquire(&system->Lock);
            for (const Entry& entry : system->Entries)
            {
                if (entry.Public.Id != InvalidRequestId && entry.Completions == queue && entry.Parsing != 0)
                {
                    parsing = true;
                    break;
                }
            }
            SLockRelease(&system->Lock);
            if (!parsing) break;
            SEventWaitFor(&system->ParseDone, 1);
        }
    }

    void Shutdown()
    {
        HTTPSystem* system = g_httpSystem;
        if (!system || SAtomicExchange(&g_shuttingDown, 1) != 0) return;

        NSURLSessionDataTask* tasks[c_maxRequestSlots] = {};
        u32 taskCount = 0;

        SLockAcquire(&system->Lock);
        LoopUIHTTPSession* nativeSession = NativeSession();
        if (nativeSession)
        {
            for (u32 i = 0; i < c_maxRequestSlots; i++)
            {
                Entry* entry = &system->Entries[i];
                if (entry->Public.Id != InvalidRequestId && entry->NativeTask)
                {
                    tasks[taskCount++] = (__bridge NSURLSessionDataTask*)entry->NativeTask;
                }
            }
        }
        SLockRelease(&system->Lock);

        if (nativeSession)
        {
            for (u32 i = 0; i < taskCount; i++)
            {
                [tasks[i] cancel];
            }
            [nativeSession.Session invalidateAndCancel];

            // The delegate queue is serial and the session becomes invalid only after every task's
            // last callback, so once it has, nothing is left to reach the system. If it never does,
            // the system's memory is left for the process's exit.
            constexpr i64 c_drainTimeoutNs = 2 * (i64)NSEC_PER_SEC;
            if (dispatch_semaphore_wait(g_sessionInvalid, dispatch_time(DISPATCH_TIME_NOW, c_drainTimeoutNs)) != 0)
            {
                Log::Warn(S("HTTP: requests were still running at shutdown; their memory is left in place"));
                return;
            }
            [nativeSession.CallbackQueue waitUntilAllOperationsAreFinished];

            for (Entry& entry : system->Entries)
            {
                ReleaseNativeTask(entry.NativeTask);
                entry.NativeTask = nullptr;
                SArena_Release(&entry.Arena);
            }
            (void)CFBridgingRelease(system->NativeSession);
            system->NativeSession = nullptr;
        }

        g_httpSystem = nullptr;
        g_sessionInvalid = nil;
        SArena arena = system->Arena;
        SArena_Release(&arena);
    }
}
