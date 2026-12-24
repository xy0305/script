// PaidRoomUnlock — 91直播 (com.star.live911) 收费房解锁
// 原理：Flutter 3 的 Dart 逻辑被 AOT 编译进 App.framework/App 的 __text。
//       这里在启动后把几个 Dart 函数入口改成常量返回，直接绕过 _needPay /
//       试看倒计时过期判断。函数 RVA 由 tools/aot_offsets.py 从 blutter 输出生成。
#import <Foundation/Foundation.h>
#import <dispatch/dispatch.h>
#import <mach-o/dyld.h>
#import <mach/mach.h>
#import <mach/vm_map.h>
#import <substrate.h>
#include <string.h>
#include <stdint.h>

#if __has_include("offsets.h")
#include "offsets.h"
#else
typedef enum { AOT_PATCH_FALSE = 0, AOT_PATCH_TRUE = 1, AOT_PATCH_NOP = 2 } aot_patch_kind_t;
typedef struct { const char *name; unsigned int rva; aot_patch_kind_t kind; } aot_patch_t;
static const aot_patch_t g_aot_patches[] = { { NULL, 0, AOT_PATCH_NOP } };
#endif

// arm64: mov w0,#0; ret   /   mov w0,#1; ret   /   ret; nop
static const uint8_t kPatchFalse[8] = { 0x00, 0x00, 0x80, 0x52, 0xC0, 0x03, 0x5F, 0xD6 };
static const uint8_t kPatchTrue[8]  = { 0x20, 0x00, 0x80, 0x52, 0xC0, 0x03, 0x5F, 0xD6 };
static const uint8_t kPatchNop[8]   = { 0xC0, 0x03, 0x5F, 0xD6, 0x1F, 0x20, 0x03, 0xD5 };

static uintptr_t paidroom_find_app_base(void) {
    uint32_t count = _dyld_image_count();
    for (uint32_t i = 0; i < count; i++) {
        const char *name = _dyld_get_image_name(i);
        if (!name) continue;
        if (strstr(name, "App.framework/App")) {
            return (uintptr_t)_dyld_get_image_header(i);
        }
    }
    return 0;
}

static BOOL paidroom_patch_page(uintptr_t addr, const uint8_t *bytes) {
    vm_size_t page_size = 0;
    host_page_size(mach_task_self(), &page_size);
    if (page_size == 0) page_size = 0x4000;
    uintptr_t page = addr & ~((uintptr_t)page_size - 1);
    vm_size_t size = page_size;

    kern_return_t kr = vm_protect(mach_task_self(), page, size, FALSE,
                                  VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
    if (kr != KERN_SUCCESS) {
        kr = vm_protect(mach_task_self(), page, size, FALSE,
                        VM_PROT_READ | VM_PROT_WRITE);
    }
    if (kr != KERN_SUCCESS) {
        NSLog(@"[PaidRoomUnlock] vm_protect(0x%lx) failed: %d", (unsigned long)page, kr);
        return NO;
    }
    memcpy((void *)addr, bytes, 8);
    vm_protect(mach_task_self(), page, size, FALSE, VM_PROT_READ | VM_PROT_EXECUTE);
    __builtin___clear_cache((char *)addr, (char *)addr + 8);
    return YES;
}

static void paidroom_apply(void) {
    static BOOL done = NO;
    if (done) return;
    uintptr_t base = paidroom_find_app_base();
    if (!base) return;
    done = YES;
    NSLog(@"[PaidRoomUnlock] App.framework base = 0x%lx", (unsigned long)base);

    size_t n = sizeof(g_aot_patches) / sizeof(g_aot_patches[0]);
    for (size_t i = 0; i < n; i++) {
        const aot_patch_t *p = &g_aot_patches[i];
        if (!p->name || p->rva == 0) continue;
        uintptr_t addr = base + (uintptr_t)p->rva;
        const uint8_t *bytes = kPatchFalse;
        if (p->kind == AOT_PATCH_TRUE) bytes = kPatchTrue;
        else if (p->kind == AOT_PATCH_NOP) bytes = kPatchNop;
        BOOL ok = paidroom_patch_page(addr, bytes);
        NSLog(@"[PaidRoomUnlock] patch %s @ 0x%lx (rva 0x%x): %@",
              p->name, (unsigned long)addr, p->rva, ok ? @"OK" : @"FAILED");
    }
}

__attribute__((constructor)) static void paidroom_init(void) {
    // App.framework/App 由 Flutter 引擎在启动早期映射，稍等并在主队列上重试。
    dispatch_async(dispatch_get_main_queue(), ^{
        __block int tries = 0;
        dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0,
                                                         dispatch_get_main_queue());
        dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, 0),
                                  300ull * NSEC_PER_MSEC, 50ull * NSEC_PER_MSEC);
        dispatch_source_set_event_handler(timer, ^{
            if (paidroom_find_app_base() || ++tries > 100) {
                dispatch_source_cancel(timer);
                paidroom_apply();
            }
        });
        dispatch_resume(timer);
    });
}
