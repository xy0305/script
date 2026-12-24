// PaidRoomUnlock — bare C 版（不依赖 Foundation / Theos / SDK 头文件）
// 交叉编译：clang -target arm64-apple-ios13.0 -dynamiclib -nostdlib -fuse-ld=lld \
//             -Wl,-undefined,dynamic_lookup -Wl,-platform_version,ios,13.0,13.0
// 作用：定位 JYZB.app/Frameworks/App.framework/App 镜像，按 offsets.h 的 RVA
//       改写 Dart AOT 函数入口（_needPay / 试看倒计时）。
/* 交叉编译时没有 iOS SDK 头文件：只用编译器内建类型 */
typedef __UINT8_TYPE__ uint8_t;
typedef __UINT32_TYPE__ uint32_t;
typedef unsigned long uintptr_t;
typedef __SIZE_TYPE__ size_t;

#if __has_include("offsets.h")
#include "offsets.h"
#else
typedef enum { AOT_PATCH_FALSE = 0, AOT_PATCH_TRUE = 1, AOT_PATCH_NOP = 2 } aot_patch_kind_t;
typedef struct { const char *name; unsigned int rva; aot_patch_kind_t kind; } aot_patch_t;
static const aot_patch_t g_aot_patches[] = { { 0, 0, AOT_PATCH_NOP } };
#endif

/* libSystem / dyld 符号，运行时由 _dyld 解析 */
typedef unsigned int mach_port_t;
typedef unsigned long vm_address_t;
extern mach_port_t mach_task_self_;
extern int vm_protect(mach_port_t target_task, vm_address_t address,
                      unsigned long size, int set_maximum, int new_protection);
extern unsigned int _dyld_image_count(void);
extern const char *_dyld_get_image_name(unsigned int index);
extern const void *_dyld_get_image_header(unsigned int index);
extern int pthread_create(void *thread, const void *attr, void *(*start_routine)(void *), void *arg);
extern int usleep(unsigned int usec);
extern long write(int fd, const void *buf, unsigned long count);
extern unsigned long strlen(const char *s);
extern char *strstr(const char *haystack, const char *needle);
extern void *memcpy(void *dst, const void *src, unsigned long n);

#define VM_PROT_READ   0x1
#define VM_PROT_WRITE  0x2
#define VM_PROT_EXECUTE 0x4
#define VM_PROT_COPY   0x10
#define IOS_PAGE_SIZE  0x4000u

static const unsigned char kPatchFalse[8] = { 0x00, 0x00, 0x80, 0x52, 0xC0, 0x03, 0x5F, 0xD6 };
static const unsigned char kPatchTrue[8]  = { 0x20, 0x00, 0x80, 0x52, 0xC0, 0x03, 0x5F, 0xD6 };
static const unsigned char kPatchNop[8]   = { 0xC0, 0x03, 0x5F, 0xD6, 0x1F, 0x20, 0x03, 0xD5 };

static void plog(const char *a, const char *b, const char *c) {
    if (a) write(2, a, strlen(a));
    if (b) write(2, b, strlen(b));
    if (c) write(2, c, strlen(c));
}

static uintptr_t find_app_base(void) {
    unsigned int n = _dyld_image_count();
    for (unsigned int i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "App.framework/App")) {
            return (uintptr_t)_dyld_get_image_header(i);
        }
    }
    return 0;
}

static int patch_at(uintptr_t addr, const unsigned char *bytes) {
    uintptr_t page = addr & ~(uintptr_t)(IOS_PAGE_SIZE - 1);
    int kr = vm_protect(mach_task_self_, page, IOS_PAGE_SIZE, 0,
                        VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
    if (kr != 0) {
        kr = vm_protect(mach_task_self_, page, IOS_PAGE_SIZE, 0,
                        VM_PROT_READ | VM_PROT_WRITE);
    }
    if (kr != 0) return -1;
    memcpy((void *)addr, bytes, 8);
    vm_protect(mach_task_self_, page, IOS_PAGE_SIZE, 0,
               VM_PROT_READ | VM_PROT_EXECUTE);
    __builtin___clear_cache((char *)addr, (char *)addr + 8);
    return 0;
}

static void apply_all(uintptr_t base) {
    unsigned long n = sizeof(g_aot_patches) / sizeof(g_aot_patches[0]);
    for (unsigned long i = 0; i < n; i++) {
        const aot_patch_t *p = &g_aot_patches[i];
        if (!p->name || p->rva == 0) continue;
        const unsigned char *bytes = kPatchFalse;
        if (p->kind == AOT_PATCH_TRUE) bytes = kPatchTrue;
        else if (p->kind == AOT_PATCH_NOP) bytes = kPatchNop;
        int rc = patch_at(base + (uintptr_t)p->rva, bytes);
        plog("[PaidRoomUnlock] patch ", p->name, rc == 0 ? " OK\n" : " FAILED\n");
    }
}

static void *worker(void *arg) {
    (void)arg;
    for (int i = 0; i < 600; i++) {           /* 最多等 60s 让 Flutter 映射 App.framework */
        uintptr_t base = find_app_base();
        if (base) {
            plog("[PaidRoomUnlock] App.framework base found\n", 0, 0);
            apply_all(base);
            return 0;
        }
        usleep(100000);
    }
    plog("[PaidRoomUnlock] App.framework not found\n", 0, 0);
    return 0;
}

__attribute__((constructor)) static void paidroom_ctor(void) {
    void *th = 0;
    pthread_create(&th, 0, worker, 0);
}
