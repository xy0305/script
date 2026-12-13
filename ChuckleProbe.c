/* ChuckleProbe.c — 分阶段观测/打补丁，一个源文件两种编译：
 *   -DMODE_PATCH  观测 + 改账单（fix_bean）
 *   不定义         纯观测（只记录调用次数，绝不修改任何对象）
 * 刻意不做：弹窗、全量 dump、调用 Kotlin 类方法、造对象、NSLog(%s 传 NSString)。
 */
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

extern void *malloc(size_t);
extern void free(void *);
extern int vsnprintf(char *, size_t, const char *, va_list);
extern int open(const char *, int, ...);
extern ssize_t write(int, const void *, size_t);
extern char *getenv(const char *);
extern int pthread_create(unsigned long *, const void *, void *(*)(void *), void *);
extern int usleep(unsigned int);
extern long time(long *);
extern int strncmp(const char *, const char *, unsigned long);
extern int snprintf(char *, size_t, const char *, ...);

extern id objc_getClass(const char *);
extern SEL sel_registerName(const char *);
extern Class object_getClass(id);
extern const char *class_getName(Class);
extern void *class_getInstanceMethod(Class, SEL);
extern IMP method_setImplementation(void *, IMP);
extern const char *method_getTypeEncoding(void *);
extern BOOL class_respondsToSelector(Class, SEL);
extern id objc_msgSend(id, SEL, ...);
extern void NSLog(id, ...);
extern void *dispatch_get_main_queue(void);
extern void dispatch_async_f(void *, void *, void (*)(void *));
extern unsigned long long dispatch_time(unsigned long long, long long);
extern void dispatch_after_f(unsigned long long, void *, void *, void (*)(void *));

#define SELNAME(x) sel_registerName(x)
#define TEN_YEARS_MS (10LL * 365LL * 24LL * 3600LL * 1000LL)

static int g_fd = -1;
static char g_log[512];
static int g_hBean, g_hSet, g_hStatus, g_hRefresh, g_hVal;

static void logline(const char *text) {
    if (g_fd < 0) {
        char *home = getenv("HOME");
        unsigned i = 0;
        if (home) {
            for (; home[i] && i < 300; i++) g_log[i] = home[i];
            const char *t = "/Documents/chuckle_probe.log";
            for (unsigned j = 0; t[j] && i < sizeof(g_log) - 1; j++) g_log[i++] = t[j];
            g_log[i] = 0;
        }
        g_fd = g_log[0] ? open(g_log, 0x601, 0644) : -1;
        if (g_fd < 0) g_fd = open("/tmp/chuckle_probe.log", 0x601, 0644);
    }
    if (g_fd < 0) return;
    unsigned n = 0;
    while (text[n]) n++;
    write(g_fd, text, n);
    write(g_fd, "\n", 1);
}

static id nsstr(const char *u) {
    Class c = (Class)objc_getClass("NSString");
    if (!c) return 0;
    return ((id (*)(id, SEL, const char *))objc_msgSend)((id)c, SELNAME("stringWithUTF8String:"), u);
}

static void nlog(const char *text) {
    id f = nsstr("[CHUCKLE] %@");
    id v = nsstr(text);
    if (f && v) NSLog(f, v);
}

static void fix_bean(id bean) {
    if (!bean) return;
    Class c = object_getClass(bean);
    if (!c) return;
    long t = time(0);
    long long now = (t > 0 ? (long long)t : 1767225600LL) * 1000LL;

    if (class_respondsToSelector(c, SELNAME("setIsExpire:")))
        ((void (*)(id, SEL, BOOL))objc_msgSend)(bean, SELNAME("setIsExpire:"), 0);
    if (class_respondsToSelector(c, SELNAME("setActiveCount:")))
        ((void (*)(id, SEL, int))objc_msgSend)(bean, SELNAME("setActiveCount:"), 1);
    if (class_respondsToSelector(c, SELNAME("setServerTime:")))
        ((void (*)(id, SEL, long long))objc_msgSend)(bean, SELNAME("setServerTime:"), now);

    if (class_respondsToSelector(c, SELNAME("devices"))) {
        id devs = ((id (*)(id, SEL))objc_msgSend)(bean, SELNAME("devices"));
        if (devs) {
            int n = ((int (*)(id, SEL))objc_msgSend)(devs, SELNAME("count"));
            for (int i = 0; i < n && i < 8; i++) {
                id d = ((id (*)(id, SEL, int))objc_msgSend)(devs, SELNAME("objectAtIndex:"), i);
                if (!d) continue;
                Class dc = object_getClass(d);
                if (dc && class_respondsToSelector(dc, SELNAME("setExpireTime:")))
                    ((void (*)(id, SEL, long long))objc_msgSend)(d, SELNAME("setExpireTime:"), now + TEN_YEARS_MS);
            }
        }
    }
}

static IMP o_set, o_handle, o_resp, o_refresh, o_status, o_val, o_suite, o_groupURL;

static id h_groupURL(id self, SEL _cmd, id ident) {
    char home[400];
    char *h = getenv("HOME");
    id fallback = ((id (*)(id, SEL, id))o_groupURL)(self, _cmd, ident);
    if (fallback) return fallback;
    if (!h) return 0;
    unsigned i = 0;
    for (; h[i] && i < sizeof(home) - 12; i++) home[i] = h[i];
    const char *tail = "/Library";
    for (unsigned j = 0; tail[j]; j++) home[i++] = tail[j];
    home[i] = 0;
    Class urlCls = (Class)objc_getClass("NSURL");
    if (!urlCls) return 0;
    id path = ((id (*)(id, SEL, const char *))objc_msgSend)((id)objc_getClass("NSString"),
                SELNAME("stringWithUTF8String:"), home);
    if (!path) return 0;
    logline("group container nil -> fallback Library path");
    return ((id (*)(id, SEL, id))objc_msgSend)((id)urlCls, SELNAME("fileURLWithPath:"), path);
}

/* App Group 没权限时 initWithSuiteName: 会返回 nil，App 里若直接拿它读偏好就可能崩；
   这里兜底成 standardUserDefaults */
static id h_suite(id self, SEL _cmd, id name) {
    id r = ((id (*)(id, SEL, id))o_suite)(self, _cmd, name);
    if (!r) {
        logline("suite defaults returned nil -> standardUserDefaults");
        Class ud = (Class)objc_getClass("NSUserDefaults");
        if (ud) r = ((id (*)(id, SEL))objc_msgSend)((id)ud, SELNAME("standardUserDefaults"));
    }
    return r;
}

static void h_set(id self, SEL _cmd, id bean) {
    g_hSet++;
    logline("hit setSubscriptionsBean:");
#ifdef MODE_PATCH
    fix_bean(bean);
#endif
    ((void (*)(id, SEL, id))o_set)(self, _cmd, bean);
}

static void h_handle(id self, SEL _cmd, id bean, BOOL silent) {
    g_hBean++;
    logline("hit handleAppPurchaseSubscriptionsBean:silent:");
#ifdef MODE_PATCH
    fix_bean(bean);
#endif
    ((void (*)(id, SEL, id, BOOL))o_handle)(self, _cmd, bean, silent);
}

static void h_resp(id self, SEL _cmd, BOOL silent, id resp) {
    g_hRefresh++;
    logline("hit handleSubscriptionResponseSilent:response:");
    ((void (*)(id, SEL, BOOL, id))o_resp)(self, _cmd, silent, resp);
#ifdef MODE_PATCH
    fix_bean(((id (*)(id, SEL))objc_msgSend)(self, SELNAME("subscriptionsBean")));
#endif
}

static void h_status(id self, SEL _cmd, id st) {
    g_hStatus++;
    logline(st ? "hit setPurchaseStatus:" : "hit setPurchaseStatus: nil");
    ((void (*)(id, SEL, id))o_status)(self, _cmd, st);
}

static void h_val(id self, SEL _cmd, BOOL silent, id tid, BOOL test, id cb) {
    g_hVal++;
    logline("hit validateAPPurchase:");
    ((void (*)(id, SEL, BOOL, id, BOOL, id))o_val)(self, _cmd, silent, tid, test, cb);
}

static void hook(Class c, const char *selname, IMP fn, IMP *orig) {
    SEL s = SELNAME(selname);
    void *m = class_getInstanceMethod(c, s);
    if (!m) { logline("miss method"); return; }
    *orig = method_setImplementation(m, fn);
    logline("hooked");
}

static const char *MODE_NAME =
#ifdef MODE_PATCH
    "patch";
#else
    "probe";
#endif

static void paste_summary(void *ctx) {
    (void)ctx;
    Class pb = (Class)objc_getClass("UIPasteboard");
    if (!pb) return;
    char buf[256];
    snprintf(buf, sizeof(buf),
             "[chuckle %s] bean=%d set=%d status=%d resp=%d val=%d",
             MODE_NAME, g_hBean, g_hSet, g_hStatus, g_hRefresh, g_hVal);
    id board = ((id (*)(id, SEL))objc_msgSend)((id)pb, SELNAME("generalPasteboard"));
    if (!board) return;
    id s = nsstr(buf);
    if (!s) return;
    ((void (*)(id, SEL, id))objc_msgSend)(board, SELNAME("setString:"), s);
    logline(buf);
    nlog(buf);
}

static void *worker(void *arg) {
    (void)arg;
    usleep(3000000);
    logline("worker started, waiting for kotlin classes");

    for (int i = 0; i < 600; i++) {
        Class bean = (Class)objc_getClass("ChuckleAppSubscriptionsBean");
        Class mgr = (Class)objc_getClass("ChuckleAppPurchaseManager");
        if (bean && mgr) {
            logline("classes found, installing");
            nlog("classes found");
            hook(mgr, "setSubscriptionsBean:", (IMP)(void (*)(void))h_set, &o_set);
            hook(mgr, "handleAppPurchaseSubscriptionsBean:silent:", (IMP)(void (*)(void))h_handle, &o_handle);
            hook(mgr, "handleSubscriptionResponseSilent:response:", (IMP)(void (*)(void))h_resp, &o_resp);
            hook(mgr, "setPurchaseStatus:", (IMP)(void (*)(void))h_status, &o_status);
            hook(mgr, "validateAPPurchaseSilent:transactionId:isTest:completionHandler:", (IMP)(void (*)(void))h_val, &o_val);
            logline("install done");
            nlog("install done");
            dispatch_after_f(dispatch_time(0ULL, 15000000000LL), dispatch_get_main_queue(), 0, paste_summary);
            return 0;
        }
        usleep(100000);
    }
    logline("classes never appeared");
    nlog("classes never appeared");
    return 0;
}

static void install_container_guards(void) {
    Class ud = (Class)objc_getClass("NSUserDefaults");
    if (ud) {
        void *m = class_getInstanceMethod(ud, SELNAME("initWithSuiteName:"));
        if (m) {
            o_suite = method_setImplementation(m, (IMP)(void (*)(void))h_suite);
            logline("early hook: -[NSUserDefaults initWithSuiteName:]");
        }
    }
    Class fm = (Class)objc_getClass("NSFileManager");
    if (fm) {
        SEL s = SELNAME("containerURLForSecurityApplicationGroupIdentifier:");
        void *m = class_getInstanceMethod(fm, s);
        if (m) {
            o_groupURL = method_setImplementation(m, (IMP)(void (*)(void))h_groupURL);
            logline("early hook: -[NSFileManager containerURLForSecurityApplicationGroupIdentifier:]");
        }
    }
}

__attribute__((constructor)) static void entry(void) {
    char line[64];
    snprintf(line, sizeof(line), "loaded: %s", MODE_NAME);
    logline(line);
    install_container_guards();
    unsigned long th;
    pthread_create(&th, 0, worker, 0);
}
