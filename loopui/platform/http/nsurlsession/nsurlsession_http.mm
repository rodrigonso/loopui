#include "loopui/pch_platform.h"

#import <Foundation/Foundation.h>

#include "loopui/platform/http/http_internal.h"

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
        NSURLRequest* RedirectedRequest(NSURLRequest* original, NSURLRequest* request);
    }
}

@interface LoopUIHTTPSession : NSObject <NSURLSessionDataDelegate>
@property(nonatomic, strong) NSURLSession* Session;
@property(nonatomic, strong) NSOperationQueue* CallbackQueue;
- (instancetype)initWithUserAgent:(NSString*)userAgent;
- (Http::RequestId)requestIdForTask:(NSURLSessionTask*)task;
@end

@implementation LoopUIHTTPSession

- (instancetype)initWithUserAgent:(NSString*)userAgent
{
    self = [super init];
    if (!self) return nil;

    _CallbackQueue = [[NSOperationQueue alloc] init];
    _CallbackQueue.name = @"com.loopui.http.callbacks";
    _CallbackQueue.qualityOfService = NSQualityOfServiceUserInitiated;
    _CallbackQueue.maxConcurrentOperationCount = 1;

    NSURLSessionConfiguration* configuration = [NSURLSessionConfiguration ephemeralSessionConfiguration];
    configuration.timeoutIntervalForRequest = (NSTimeInterval)Http::Internal::c_timeoutMs / 1000.0;
    configuration.HTTPMaximumConnectionsPerHost = Http::Internal::c_maxRequestSlots;
    configuration.URLCache = nil;
    configuration.requestCachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
    configuration.HTTPAdditionalHeaders = @{ @"User-Agent" : userAgent };

    _Session = [NSURLSession sessionWithConfiguration:configuration delegate:self delegateQueue:_CallbackQueue];
    return _Session ? self : nil;
}

- (Http::RequestId)requestIdForTask:(NSURLSessionTask*)task
{
    long long value = task.taskDescription.longLongValue;
    return value > 0 && value <= UINT32_MAX ? Http::RequestId((u32)value) : Http::InvalidRequestId;
}

- (void)URLSession:(NSURLSession*)session
                          task:(NSURLSessionTask*)task
    willPerformHTTPRedirection:(NSHTTPURLResponse*)response
                    newRequest:(NSURLRequest*)request
             completionHandler:(void (^)(NSURLRequest* request))completionHandler
{
    (void)session;
    (void)response;
    completionHandler(Http::RedirectedRequest(task.originalRequest, request));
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
        constexpr size_t c_megabyte = 1024 * 1024;
        constexpr size_t c_maxResponseHeaderBytes = 1 * c_megabyte;
        constexpr size_t c_parserArenaHeadroomBytes = 16 * c_megabyte;

        struct NativeSlot
        {
            void* NativeTask;
            bool ResponseStarted;
        };

        void* g_nativeSession = nullptr;
        NativeSlot g_native[Internal::c_maxRequestSlots] = {};
        dispatch_group_t g_pending = nil;

        void OnNativeSessionInvalid()
        {
            dispatch_group_leave(g_pending);
        }

        LoopUIHTTPSession* NativeSession()
        {
            return g_nativeSession ? (__bridge LoopUIHTTPSession*)g_nativeSession : nil;
        }

        NSString* NSStringFromSChar(const SChar* string)
        {
            if (!string) return nil;
            static_assert(sizeof(SChar) == sizeof(unichar));
            return [[NSString alloc] initWithCharacters:(const unichar*)string length:SStr_Length(string)];
        }

        NSInteger PortOf(NSURL* url)
        {
            if (url.port) return url.port.integerValue;
            return [url.scheme.lowercaseString isEqualToString:@"https"] ? 443 : 80;
        }

        bool SameOrigin(NSURL* a, NSURL* b)
        {
            return a.host && b.host && [a.host caseInsensitiveCompare:b.host] == NSOrderedSame
                && [a.scheme caseInsensitiveCompare:b.scheme] == NSOrderedSame && PortOf(a) == PortOf(b);
        }

        NSURLRequest* RedirectedRequest(NSURLRequest* original, NSURLRequest* request)
        {
            const bool sameOrigin = SameOrigin(original.URL, request.URL);
            NSMutableURLRequest* redirected = [request mutableCopy];
            for (const SChar* name : Internal::c_credentialHeaders)
            {
                NSString* field = NSStringFromSChar(name);
                if (!sameOrigin) [redirected setValue:nil forHTTPHeaderField:field];
                else if (![request valueForHTTPHeaderField:field])
                    [redirected setValue:[original valueForHTTPHeaderField:field] forHTTPHeaderField:field];
            }
            return redirected;
        }

        SChar* CopyNSString(SArena* arena, NSString* string)
        {
            if (!string) return nullptr;

            const NSUInteger length = string.length;
            S_FAIL_IF(length > UINT32_MAX);
            const size_t characterCount = (size_t)length + 1;
            SChar* copy = SArena_PushArrayRaw<SChar>(arena, characterCount);
            S_FAIL_IF(copy == nullptr);

            if (length > 0)
            {
                [string getCharacters:(unichar*)copy range:NSMakeRange(0, length)];
            }
            copy[length] = u'\0';
            return copy;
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

        bool TryAddNSStringAllocation(size_t* used, NSString* string)
        {
            if (!string) return true;
            const NSUInteger length = string.length;
            if (length > UINT32_MAX) return false;
            const size_t characterCount = (size_t)length + 1;
            if (characterCount > SIZE_MAX / sizeof(SChar)) return false;
            return TryAddAllocation(used, characterCount * sizeof(SChar), alignof(SChar));
        }

        Internal::Slot* FindSlotForTaskLocked(RequestId requestId, NSURLSessionTask* task)
        {
            Internal::Slot* slot = Internal::FindSlotByIdLocked(requestId);
            if (!slot || !slot->Pending() || Internal::IsShuttingDown()) return nullptr;
            void* nativeTask = g_native[slot->Index].NativeTask;
            if (!nativeTask) return nullptr;
            return (__bridge NSURLSessionTask*)nativeTask == task ? slot : nullptr;
        }

        bool ResponseHeadersFit(Internal::Slot* slot, NSHTTPURLResponse* response)
        {
            size_t used = slot->Arena->Used;
            const size_t headerStart = used;
            NSDictionary* fields = response.allHeaderFields;
            const NSUInteger count = fields.count;
            if (count > UINT32_MAX || count > SIZE_MAX / sizeof(Header)) return false;

            if (count > 0 && !TryAddAllocation(&used, count * sizeof(Header), alignof(Header)))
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

            if (used < headerStart || used - headerStart > c_maxResponseHeaderBytes) return false;

            size_t required = used;
            if (!TryAddSize(&required, c_parserArenaHeadroomBytes)) return false;
            return required <= slot->Arena->Reserved;
        }

        bool ResponseChunkFits(Internal::Slot* slot, NSUInteger chunkLength)
        {
            const u64 bodyLength = slot->Public.BodyLengthBytes;
            if (bodyLength > Internal::c_maxResponseBodyBytes || chunkLength > Internal::c_maxResponseBodyBytes - bodyLength)
            {
                return false;
            }

            size_t used = slot->Arena->Used;
            if (chunkLength > 0 && !TryAddAllocation(&used, chunkLength, alignof(byte))) return false;
            if (!TryAddSize(&used, c_parserArenaHeadroomBytes)) return false;
            return used <= slot->Arena->Reserved;
        }

        void CopyResponseHeaders(Internal::Slot* slot, NSHTTPURLResponse* response)
        {
            NSDictionary* fields = response.allHeaderFields;
            const NSUInteger count = fields.count;
            if (count == 0) return;

            S_FAIL_IF(count > UINT32_MAX);
            Header* headers = SArena_PushArrayRaw<Header>(slot->Arena, count);

            u32 written = 0;
            for (id key in fields)
            {
                id value = fields[key];
                NSString* name = [key isKindOfClass:[NSString class]] ? (NSString*)key : [key description];
                NSString* stringValue = [value isKindOfClass:[NSString class]] ? (NSString*)value : [value description];
                if (!name || !stringValue) continue;

                headers[written].Name = CopyNSString(slot->Arena, name);
                headers[written].Value = CopyNSString(slot->Arena, stringValue);
                written++;
            }

            slot->ResponseHeaders = headers;
            slot->ResponseHeaderCount = written;
        }

        void SetDataLengthErrorLocked(Internal::Slot* slot)
        {
            Internal::ClaimCompletionLocked(slot, Error::InvalidResponse, CopyNSString(slot->Arena, NSURLErrorDomain),
                (i64)NSURLErrorDataLengthExceedsMaximum);
        }

        void ApplyNativeErrorLocked(Internal::Slot* slot, NSError* error)
        {
            Error kind = Error::Transport;
            if ([error.domain isEqualToString:NSURLErrorDomain] && error.code == NSURLErrorCancelled)
            {
                kind = Error::Cancelled;
            }
            else if ([error.domain isEqualToString:NSURLErrorDomain] && error.code == NSURLErrorDataLengthExceedsMaximum)
            {
                kind = Error::InvalidResponse;
            }
            Internal::ClaimCompletionLocked(slot, kind, CopyNSString(slot->Arena, error.domain), (i64)error.code);
        }

        void FailStart(RequestId requestId, i64 code)
        {
            SLock* lock = Internal::SystemLock();
            SLockAcquire(lock);
            auto* slot = Internal::FindSlotByIdLocked(requestId);
            const bool claimed = slot && slot->Pending() &&
                Internal::ClaimCompletionLocked(slot, Error::Transport, CopyNSString(slot->Arena, NSURLErrorDomain), code);
            SLockRelease(lock);
            if (claimed) Backend::QueueContinuation(requestId);
        }

        bool OnNativeResponse(RequestId requestId, NSURLSessionDataTask* task, NSURLResponse* response)
        {
            @autoreleasepool
            {
                if (Internal::IsShuttingDown()) return false;

                bool allow = false;
                bool complete = false;

                SLock* lock = Internal::SystemLock();
                SLockAcquire(lock);
                Internal::Slot* slot = FindSlotForTaskLocked(requestId, task);
                if (slot)
                {
                    NativeSlot& native = g_native[slot->Index];
                    NSHTTPURLResponse* httpResponse =
                        [response isKindOfClass:[NSHTTPURLResponse class]] ? (NSHTTPURLResponse*)response : nil;
                    const NSInteger statusCode = httpResponse ? httpResponse.statusCode : -1;

                    if (!httpResponse || statusCode < 0 || (u64)statusCode > UINT32_MAX || native.ResponseStarted)
                    {
                        Internal::ClaimCompletionLocked(slot, Error::InvalidResponse);
                        complete = true;
                    }
                    else if (!ResponseHeadersFit(slot, httpResponse))
                    {
                        SetDataLengthErrorLocked(slot);
                        complete = true;
                    }
                    else
                    {
                        native.ResponseStarted = true;
                        Internal::SetHttpStatusLocked(slot, (u32)statusCode);
                        CopyResponseHeaders(slot, httpResponse);

                        const long long expectedLength = response.expectedContentLength;
                        if (expectedLength > 0 && (u64)expectedLength > Internal::c_maxResponseBodyBytes)
                        {
                            SetDataLengthErrorLocked(slot);
                            complete = true;
                        }
                        else
                        {
                            allow = true;
                        }
                    }
                }
                SLockRelease(lock);

                if (complete)
                {
                    [task cancel];
                    Backend::QueueContinuation(requestId);
                }
                return allow;
            }
        }

        void OnNativeData(RequestId requestId, NSURLSessionDataTask* task, NSData* data)
        {
            @autoreleasepool
            {
                if (Internal::IsShuttingDown()) return;

                bool complete = false;
                SLock* lock = Internal::SystemLock();
                SLockAcquire(lock);
                Internal::Slot* slot = FindSlotForTaskLocked(requestId, task);
                if (slot)
                {
                    const NSUInteger length = data.length;
                    if (!g_native[slot->Index].ResponseStarted)
                    {
                        Internal::ClaimCompletionLocked(slot, Error::InvalidResponse);
                        complete = true;
                    }
                    else if (!ResponseChunkFits(slot, length))
                    {
                        SetDataLengthErrorLocked(slot);
                        complete = true;
                    }
                    else if (length > 0)
                    {
                        const auto* chunk = SArena_PushCopy(slot->Arena, (const u8*)data.bytes, length);
                        if (!slot->Public.Body) slot->Public.Body = chunk;
                        slot->Public.BodyLengthBytes += (u64)length;
                    }
                }
                SLockRelease(lock);

                if (complete)
                {
                    [task cancel];
                    Backend::QueueContinuation(requestId);
                }
            }
        }

        void OnNativeTaskComplete(RequestId requestId, NSURLSessionTask* task, NSError* error)
        {
            @autoreleasepool
            {
                if (Internal::IsShuttingDown()) return;

                bool complete = false;
                SLock* lock = Internal::SystemLock();
                SLockAcquire(lock);
                Internal::Slot* slot = FindSlotForTaskLocked(requestId, task);
                if (slot)
                {
                    if (error) ApplyNativeErrorLocked(slot, error);
                    else Internal::ClaimCompletionLocked(slot, g_native[slot->Index].ResponseStarted ? Error::None : Error::InvalidResponse);
                    complete = true;
                }
                SLockRelease(lock);

                if (complete) Backend::QueueContinuation(requestId);
            }
        }

        NSMutableURLRequest* BuildNativeRequest(Internal::Slot* slot, const Internal::PreparedRequest& request)
        {
            NSString* urlString = NSStringFromSChar(slot->Url);
            NSURL* url = [NSURL URLWithString:urlString];
            if (!url) return nil;

            NSMutableURLRequest* nativeRequest = [NSMutableURLRequest requestWithURL:url
                                                                         cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                                     timeoutInterval:(NSTimeInterval)Internal::c_timeoutMs / 1000.0];
            nativeRequest.HTTPMethod = NSStringFromSChar(request.Verb);

            for (u32 i = 0; i < request.HeaderCount; i++)
            {
                const Header& header = request.Headers[i];
                [nativeRequest addValue:NSStringFromSChar(header.Value) forHTTPHeaderField:NSStringFromSChar(header.Name)];
            }

            if (request.BodyLengthBytes) nativeRequest.HTTPBody = [NSData dataWithBytes:request.Body length:request.BodyLengthBytes];
            return nativeRequest;
        }
    }

    namespace Backend
    {
        void Initialize()
        {
            g_nativeSession = nullptr;
            memset(g_native, 0, sizeof(g_native));
            g_pending = dispatch_group_create();
            S_FAIL_IF(!g_pending);
        }

        void QueueContinuation(RequestId requestId)
        {
            if (Internal::IsShuttingDown()) return;
            dispatch_group_async(g_pending, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                @autoreleasepool
                {
                    Internal::RunContinuation(requestId);
                }
            });
        }

        bool ValidateUrl(const SChar* url)
        {
            @autoreleasepool
            {
                @try
                {
                    NSString* urlString = NSStringFromSChar(url);
                    if (!urlString) return false;

                    NSURLComponents* components = [NSURLComponents componentsWithString:urlString];
                    NSString* scheme = components.scheme.lowercaseString;
                    if (!components || !([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"])
                        || components.host.length == 0 || components.user.length != 0 || components.password.length != 0)
                    {
                        return false;
                    }

                    NSURL* parsed = components.URL;
                    return parsed != nil && parsed.absoluteURL != nil;
                }
                @catch (NSException* exception)
                {
                    (void)exception;
                    return false;
                }
            }
        }

        void EnsureSessionLocked(const SChar* userAgent)
        {
            if (g_nativeSession) return;
            dispatch_group_enter(g_pending);
            @autoreleasepool
            {
                LoopUIHTTPSession* session = [[LoopUIHTTPSession alloc] initWithUserAgent:NSStringFromSChar(userAgent)];
                S_FAIL_IF(session == nil);
                g_nativeSession = (__bridge_retained void*)session;
            }
        }

        void Start(Internal::Slot* slot, const Internal::PreparedRequest& request)
        {
            g_native[slot->Index] = {};
            request.ReserveResponse(slot->Arena);
            const RequestId requestId = slot->Public.Id;
            LoopUIHTTPSession* session = NativeSession();

            @autoreleasepool
            {
                @try
                {
                    NSMutableURLRequest* nativeRequest = BuildNativeRequest(slot, request);
                    if (!nativeRequest)
                    {
                        FailStart(requestId, NSURLErrorBadURL);
                        return;
                    }

                    NSURLSessionDataTask* task = [session.Session dataTaskWithRequest:nativeRequest];
                    if (!task)
                    {
                        FailStart(requestId, NSURLErrorUnknown);
                        return;
                    }
                    task.taskDescription = [NSString stringWithFormat:@"%u", requestId.Value];

                    bool installed = false;
                    SLock* lock = Internal::SystemLock();
                    SLockAcquire(lock);
                    Internal::Slot* current = Internal::FindSlotByIdLocked(requestId);
                    if (current && current->Pending())
                    {
                        g_native[current->Index].NativeTask = (__bridge_retained void*)task;
                        installed = true;
                    }
                    SLockRelease(lock);

                    if (installed) [task resume];
                    else [task cancel];
                }
                @catch (NSException* exception)
                {
                    (void)exception;
                    FailStart(requestId, NSURLErrorUnknown);
                }
            }
        }

        CancelOp PrepareCancelLocked(Internal::Slot* slot)
        {
            CancelOp op = {};
            Internal::ClaimCompletionLocked(slot);
            if (void* nativeTask = g_native[slot->Index].NativeTask)
            {
                NSURLSessionDataTask* task = (__bridge NSURLSessionDataTask*)nativeTask;
                op.Handle = (__bridge_retained void*)task;
            }
            op.Id = slot->Public.Id;
            return op;
        }

        void FinishCancel(CancelOp op)
        {
            if (op.Handle)
            {
                NSURLSessionDataTask* task = (__bridge_transfer NSURLSessionDataTask*)op.Handle;
                [task cancel];
            }
            if (op.Id) QueueContinuation(op.Id);
        }

        DetachedNative DetachSlotLocked(u32 slotIndex)
        {
            DetachedNative detached = { g_native[slotIndex].NativeTask, nullptr };
            g_native[slotIndex] = {};
            return detached;
        }

        void DestroyDetached(DetachedNative detached)
        {
            if (detached.A)
            {
                NSURLSessionDataTask* task = (__bridge_transfer NSURLSessionDataTask*)detached.A;
                (void)task;
            }
        }

        const SChar* GetResponseHeader(Internal::Slot* slot, const SChar* name)
        {
            return slot->FindResponseHeader(name);
        }

        bool Shutdown()
        {
            LoopUIHTTPSession* nativeSession = NativeSession();
            [nativeSession.Session invalidateAndCancel];
            const auto deadline = dispatch_time(DISPATCH_TIME_NOW, (i64)Internal::c_drainTimeoutMs * NSEC_PER_MSEC);
            if (dispatch_group_wait(g_pending, deadline) != 0) return false;
            [nativeSession.CallbackQueue waitUntilAllOperationsAreFinished];
            g_pending = nil;
            if (!nativeSession) return true;

            for (u32 i = 0; i < Internal::c_maxRequestSlots; i++)
                DestroyDetached(DetachSlotLocked(i));
            (void)CFBridgingRelease(g_nativeSession);
            g_nativeSession = nullptr;
            return true;
        }
    }
}
