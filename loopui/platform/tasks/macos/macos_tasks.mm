#include "loopui/pch_platform.h"

#import <Foundation/Foundation.h>
#import <dispatch/dispatch.h>

#include "loopui/platform/tasks/dispatch_internal.h"

#if !__has_feature(objc_arc)
#error "The macOS tasks backend requires Objective-C ARC."
#endif

static Tasks::Backend::FireFn g_fire = nullptr;

@interface LoopUITaskNative : NSObject
@property(nonatomic, strong) dispatch_source_t Source;
@property(nonatomic, strong) dispatch_group_t CancellationGroup;
- (instancetype)initWithIndex:(u32)index generation:(u32)generation delayMs:(u32)delayMs;
- (void)start;
- (void)cancel;
- (void)waitForCancellation;
@end

@implementation LoopUITaskNative
{
    u32 _Index;
    u32 _Generation;
}

- (instancetype)initWithIndex:(u32)index generation:(u32)generation delayMs:(u32)delayMs
{
    self = [super init];
    if (!self) return nil;

    _Index = index;
    _Generation = generation;
    _CancellationGroup = dispatch_group_create();
    if (!_CancellationGroup) return nil;

    if (delayMs == 0) return self;

    dispatch_queue_t queue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
    _Source = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, queue);
    if (!_Source) return nil;

    dispatch_group_enter(_CancellationGroup);

    __weak LoopUITaskNative* weakSelf = self;
    dispatch_source_set_event_handler(_Source, ^{
        LoopUITaskNative* strongSelf = weakSelf;
        if (!strongSelf) return;

        dispatch_source_cancel(strongSelf.Source);
        g_fire(index, generation);
    });

    dispatch_group_t cancellationGroup = _CancellationGroup;
    dispatch_source_set_cancel_handler(_Source, ^{
        dispatch_group_leave(cancellationGroup);
    });

    const u64 delayNs = (u64)delayMs * (u64)NSEC_PER_MSEC;
    dispatch_source_set_timer(_Source, dispatch_time(DISPATCH_TIME_NOW, (i64)delayNs), DISPATCH_TIME_FOREVER, (u64)NSEC_PER_MSEC);
    return self;
}

- (void)start
{
    if (_Source)
    {
        dispatch_activate(_Source);
        return;
    }

    const u32 index = _Index;
    const u32 generation = _Generation;
    dispatch_queue_t queue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
    dispatch_group_async(_CancellationGroup, queue, ^{
        g_fire(index, generation);
    });
}

- (void)cancel
{
    if (_Source) dispatch_source_cancel(_Source);
}

- (void)waitForCancellation
{
    dispatch_group_wait(_CancellationGroup, DISPATCH_TIME_FOREVER);
}

@end

namespace Tasks::Backend
{
    void Initialize(SArena*, u32, FireFn fire) { g_fire = fire; }
    void Shutdown() {}

    void* Schedule(u32 index, u32 generation, u32 delayMs)
    {
        @autoreleasepool
        {
            LoopUITaskNative* native = [[LoopUITaskNative alloc] initWithIndex:index generation:generation delayMs:delayMs];
            if (!native) return nullptr;
            [native start];
            return (__bridge_retained void*)native;
        }
    }

    void* Retain(void* native)
    {
        if (!native) return nullptr;
        LoopUITaskNative* obj = (__bridge LoopUITaskNative*)native;
        return (__bridge_retained void*)obj;
    }

    void Release(void* native)
    {
        if (!native) return;
        @autoreleasepool
        {
            LoopUITaskNative* obj = (__bridge_transfer LoopUITaskNative*)native;
            (void)obj;
        }
    }

    void Disarm(void* native)
    {
        if (native) [(__bridge LoopUITaskNative*)native cancel];
    }

    void Wait(void* native)
    {
        if (native) [(__bridge LoopUITaskNative*)native waitForCancellation];
    }
}
