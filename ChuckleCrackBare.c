// ChuckleCrackBare.c — 无 SDK 依赖版（可在 Linux 上交叉编译成 arm64 iOS dylib）
// clang -target arm64-apple-ios16.0 -dynamiclib -nostdlib -fuse-ld=lld \
//   -Wl,-undefined,dynamic_lookup -Wl,-platform_version,ios,16.0,16.0 \
//   -Wl,-install_name,@executable_path/ChuckleCrack.dylib -o ChuckleCrack.dylib ChuckleCrackBare.c

typedef signed char BOOL;
typedef struct objc_object *id;
typedef struct objc_selector *SEL;
typedef struct objc_class *Class;
typedef void (*IMP)(void);

typedef unsigned long size_t;
typedef long ssize_t;
typedef long long int64_t;
typedef unsigned int uint32_t;

#include <stdarg.h>

/* ---- libc ---- */
extern void *malloc(size_t);
extern void free(void *);
extern int vsnprintf(char *, size_t, const char *, va_list);
extern int open(const char *, int, ...);
extern ssize_t write(int, const void *, size_t);
extern int close(int);
extern int pthread_create(unsigned long *, const void *, void *(*)(void *), void *);
extern int usleep(unsigned int);

/* ---- objc runtime ---- */
extern id objc_getClass(const char *);
extern SEL sel_registerName(const char *);
extern Class object_getClass(id);
extern const char *class_getName(Class);
extern void *class_getInstanceMethod(Class, SEL);
extern void *class_getClassMethod(Class, SEL);
extern IMP method_setImplementation(void *, IMP);
extern IMP class_replaceMethod(Class, SEL, IMP, const char *);
extern const char *method_getTypeEncoding(void *);
extern int objc_getClassList(Class *, int);
extern void **class_copyMethodList(Class, unsigned int *);
extern BOOL class_respondsToSelector(Class, SEL);
extern id objc_msgSend(id, SEL, ...);

#define SELNAME(x) sel_registerName(x)

static int g_fd = -1;
static void logline(const char *fmt, ...) {
    if (g_fd < 0) g_fd = open("/tmp/chuckle_crack.log", 0x601 /*O_WRONLY|O_CREAT|O_APPEND*/, 0644);
    if (g_fd < 0) return;
    char buf[512];
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf) - 2, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof(buf) - 2) n = sizeof(buf) - 2;
    buf[n++] = '\n';
    write(g_fd, buf, (size_t)n);
}

extern long time(long *);

static long long now_ms(void) {
    long t = time(0);
    if (t <= 0) t = 1767225600L;      /* 2026-01-01 兜底 */
    return (long long)t * 1000LL;
}

#define TEN_YEARS_MS (10LL * 365LL * 24LL * 3600LL * 1000LL)

static BOOL ret_no(id self, SEL _cmd) { (void)self; (void)_cmd; return 0; }
static BOOL ret_yes(id self, SEL _cmd) { (void)self; (void)_cmd; return 1; }
static id ret_nil(id self, SEL _cmd) { (void)self; (void)_cmd; return 0; }

static void fix_bean(id bean) {
    if (!bean) return;
    Class c = object_getClass(bean);
    if (!c) return;

    if (class_respondsToSelector(c, SELNAME("setIsExpire:")))
        ((void (*)(id, SEL, BOOL))objc_msgSend)(bean, SELNAME("setIsExpire:"), 0);
    if (class_respondsToSelector(c, SELNAME("setIsSandboxEnvironment:")))
        ((void (*)(id, SEL, BOOL))objc_msgSend)(bean, SELNAME("setIsSandboxEnvironment:"), 0);
    if (class_respondsToSelector(c, SELNAME("setActiveCount:")))
        ((void (*)(id, SEL, int))objc_msgSend)(bean, SELNAME("setActiveCount:"), 1);
    if (class_respondsToSelector(c, SELNAME("setServerTime:")))
        ((void (*)(id, SEL, long long))objc_msgSend)(bean, SELNAME("setServerTime:"), now_ms());

    if (class_respondsToSelector(c, SELNAME("devices"))) {
        id devs = ((id (*)(id, SEL))objc_msgSend)(bean, SELNAME("devices"));
        if (devs) {
            int n = ((int (*)(id, SEL))objc_msgSend)(devs, SELNAME("count"));
            for (int i = 0; i < n && i < 16; i++) {
                id d = ((id (*)(id, SEL, int))objc_msgSend)(devs, SELNAME("objectAtIndex:"), i);
                if (!d) continue;
                Class dc = object_getClass(d);
                if (dc && class_respondsToSelector(dc, SELNAME("setExpireTime:")))
                    ((void (*)(id, SEL, long long))objc_msgSend)(d, SELNAME("setExpireTime:"), now_ms() + TEN_YEARS_MS);
                if (dc && class_respondsToSelector(dc, SELNAME("setIsExpire:")))
                    ((void (*)(id, SEL, BOOL))objc_msgSend)(d, SELNAME("setIsExpire:"), 0);
            }
        }
    }
    logline("[chuckle] bean patched: %s", class_getName(c));
}

/* ---- hooks ---- */
static IMP o_setBean, o_handle, o_resp, o_refresh, o_status, o_val;

static void h_setBean(id self, SEL _cmd, id bean) {
    fix_bean(bean);
    ((void (*)(id, SEL, id))o_setBean)(self, _cmd, bean);
}
static void h_handle(id self, SEL _cmd, id bean, BOOL silent) {
    fix_bean(bean);
    ((void (*)(id, SEL, id, BOOL))o_handle)(self, _cmd, bean, silent);
}
static void h_resp(id self, SEL _cmd, BOOL silent, id resp) {
    ((void (*)(id, SEL, BOOL, id))o_resp)(self, _cmd, silent, resp);
    fix_bean(((id (*)(id, SEL))objc_msgSend)(self, SELNAME("subscriptionsBean")));
}
static void h_refresh(id self, SEL _cmd) {
    ((void (*)(id, SEL))o_refresh)(self, _cmd);
    fix_bean(((id (*)(id, SEL))objc_msgSend)(self, SELNAME("subscriptionsBean")));
}
static void h_status(id self, SEL _cmd, id st) {
    logline("[chuckle] purchaseStatus <- %s", st ? class_getName(object_getClass(st)) : "nil");
    ((void (*)(id, SEL, id))o_status)(self, _cmd, st);
}
static void h_val(id self, SEL _cmd, BOOL silent, id tid, BOOL test, id cb) {
    ((void (*)(id, SEL, BOOL, id, BOOL, id))o_val)(self, _cmd, silent, tid, test, cb);
    fix_bean(((id (*)(id, SEL))objc_msgSend)(self, SELNAME("subscriptionsBean")));
}

static void hook_instance(Class c, const char *selname, IMP fn, IMP *orig) {
    SEL s = SELNAME(selname);
    void *m = class_getInstanceMethod(c, s);
    if (!m) { logline("[chuckle] miss -%s", selname); return; }
    const char *types = method_getTypeEncoding(m);
    IMP prev = method_setImplementation(m, fn);
    if (orig) *orig = prev;
    logline("[chuckle] hook -%s ok", selname);
}

static void hook_bool(Class c, const char *selname, BOOL value) {
    SEL s = SELNAME(selname);
    void *m = class_getInstanceMethod(c, s);
    if (!m) return;
    const char *t = method_getTypeEncoding(m);
    if (!t) return;
    while (*t && (*t == 'r' || *t == 'n' || *t == 'N' || *t == 'o' || *t == 'O' || *t == 'V')) t++;
    if (!(*t == 'B' || *t == 'c' || *t == 'C')) { logline("[chuckle] skip non-bool %s", selname); return; }
    method_setImplementation(m, (IMP)(void (*)(void))(value ? ret_yes : ret_no));
    logline("[chuckle] force %s = %d", selname, (int)value);
}

static void install(Class bean, Class mgr) {
    hook_instance(mgr, "setSubscriptionsBean:", (IMP)(void (*)(void))h_setBean, &o_setBean);
    hook_instance(mgr, "handleAppPurchaseSubscriptionsBean:silent:", (IMP)(void (*)(void))h_handle, &o_handle);
    hook_instance(mgr, "handleSubscriptionResponseSilent:response:", (IMP)(void (*)(void))h_resp, &o_resp);
    hook_instance(mgr, "refreshPurchaseStatus", (IMP)(void (*)(void))h_refresh, &o_refresh);
    hook_instance(mgr, "setPurchaseStatus:", (IMP)(void (*)(void))h_status, &o_status);
    hook_instance(mgr, "validateAPPurchaseSilent:transactionId:isTest:completionHandler:", (IMP)(void (*)(void))h_val, &o_val);

    hook_bool(bean, "isExpire", 0);
    hook_bool(bean, "isExpireByLocaleTime", 0);
    hook_bool(bean, "isAdvanceUser", 1);
    hook_bool(bean, "isSandboxEnvironment", 0);
    logline("[chuckle] ===== installed =====");
}

static void *poll_thread(void *arg) {
    (void)arg;
    for (int i = 0; i < 900; i++) {
        Class bean = (Class)objc_getClass("ChuckleAppSubscriptionsBean");
        Class mgr = (Class)objc_getClass("ChuckleAppPurchaseManager");
        if (bean && mgr) { install(bean, mgr); return 0; }
        usleep(100000);
    }
    logline("[chuckle] classes never appeared");
    return 0;
}

__attribute__((constructor)) static void entry(void) {
    /* iCloud / 容器兜底：entitlements 不全时防止 SDK 抛异常 */
    Class ubiq = (Class)objc_getClass("NSUbiquitousKeyValueStore");
    if (ubiq) class_replaceMethod(object_getClass((id)ubiq), SELNAME("defaultStore"), (IMP)(void (*)(void))ret_nil, "@@:");
    Class fm = (Class)objc_getClass("NSFileManager");
    if (fm) class_replaceMethod(fm, SELNAME("URLForUbiquityContainerIdentifier:"), (IMP)(void (*)(void))ret_nil, "@@:@");

    unsigned long th;
    pthread_create(&th, 0, poll_thread, 0);
}
