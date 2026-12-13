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
extern int strncmp(const char *, const char *, unsigned long);
extern void free(void *);
extern int vsnprintf(char *, size_t, const char *, va_list);
extern int open(const char *, int, ...);
extern char *getenv(const char *);
extern ssize_t write(int, const void *, size_t);
extern int close(int);
extern int pthread_create(unsigned long *, const void *, void *(*)(void *), void *);
extern void *dispatch_get_main_queue(void);
extern void dispatch_async_f(void *, void *, void (*)(void *));
extern void dispatch_after_f(unsigned long long, void *, void *, void (*)(void *));
extern unsigned long long dispatch_time(unsigned long long, long long);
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
extern const char *sel_getName(SEL);
extern SEL method_getName(void *);
extern void **class_copyPropertyList(Class, unsigned int *);
extern const char *property_getName(void *);
extern unsigned int method_getNumberOfArguments(void *);

#define SELNAME(x) sel_registerName(x)

#define VER "v3.3-alert"
static int g_fd = -1;
static id g_goodStatus = 0;
static int g_hookCount = 0;
static void alert_work(void *ctx);
static id g_statusCls = 0;
static char g_path[512];

static void resolve_path(void) {
    char *home = getenv("HOME");
    if (!home) return;
    unsigned i = 0;
    for (; home[i] && i < 300; i++) g_path[i] = home[i];
    const char *tail = "/Documents/chuckle_crack.log";
    for (unsigned j = 0; tail[j] && i < sizeof(g_path) - 1; j++) g_path[i++] = tail[j];
    g_path[i] = 0;
}

static void logline(const char *fmt, ...) {
    if (g_fd < 0) {
        if (!g_path[0]) resolve_path();
        g_fd = g_path[0] ? open(g_path, 0x601, 0644) : -1;
        if (g_fd < 0) g_fd = open("/tmp/chuckle_crack.log", 0x601, 0644);
    }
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

static int strstr_(const char *h, const char *n) {
    if (!*n) return 1;
    for (; *h; h++) {
        const char *a = h, *b = n;
        while (*a && *b && *a == *b) { a++; b++; }
        if (!*b) return 1;
    }
    return 0;
}
static int strchr_(const char *s, int c) {
    for (; *s; s++) if (*s == c) return 1;
    return 0;
}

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
        /* 空设备列表时补一个假设备，UI 的“本机已激活”靠它 */
        id cur = ((id (*)(id, SEL))objc_msgSend)(bean, SELNAME("devices"));
        int curN = cur ? ((int (*)(id, SEL))objc_msgSend)(cur, SELNAME("count")) : 0;
        if (curN == 0) {
            Class dc = (Class)objc_getClass("ChuckleAppPurchaseDevice");
            if (!dc) dc = (Class)objc_getClass("ChuckleAppDeviceBean");
            if (dc) {
                id dev = ((id (*)(id, SEL))objc_msgSend)((id)dc, SELNAME("alloc"));
                dev = ((id (*)(id, SEL))objc_msgSend)(dev, SELNAME("init"));
                if (dev) {
                    Class dcm = object_getClass(dev);
                    if (class_respondsToSelector(dcm, SELNAME("setExpireTime:")))
                        ((void (*)(id, SEL, long long))objc_msgSend)(dev, SELNAME("setExpireTime:"), now_ms() + TEN_YEARS_MS);
                    if (class_respondsToSelector(dcm, SELNAME("setIsExpire:")))
                        ((void (*)(id, SEL, BOOL))objc_msgSend)(dev, SELNAME("setIsExpire:"), 0);
                    if (class_respondsToSelector(dcm, SELNAME("setDeviceId:")))
                        ((void (*)(id, SEL, id))objc_msgSend)(dev, SELNAME("setDeviceId:"), (id)0);
                    Class arrCls = (Class)objc_getClass("NSArray");
                    if (arrCls && class_respondsToSelector(arrCls, SELNAME("arrayWithObject:"))) {
                        id arr = ((id (*)(id, SEL, id))objc_msgSend)((id)arrCls, SELNAME("arrayWithObject:"), dev);
                        if (arr && class_respondsToSelector(c, SELNAME("setDevices:")))
                            ((void (*)(id, SEL, id))objc_msgSend)(bean, SELNAME("setDevices:"), arr);
                        logline("[chuckle] fake device injected");
                    }
                }
            }
        }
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
static id h_return_good(id self, SEL _cmd) { (void)self; (void)_cmd; return g_goodStatus; }

static void h_status(id self, SEL _cmd, id st) {
    logline("[chuckle] purchaseStatus <- %s", st ? class_getName(object_getClass(st)) : "nil");
    if (g_goodStatus && st != g_goodStatus) {
        logline("[chuckle] purchaseStatus => forced to %s", class_getName(object_getClass(g_goodStatus)));
        st = g_goodStatus;
    }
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
    g_hookCount++;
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

static int has_kw(const char *n) {
    static const char *kw[] = {"Purchase","Subscri","Premium","Entitle","Billing","Vip","Paywall","Store"};
    for (unsigned i = 0; i < sizeof(kw)/sizeof(kw[0]); i++)
        if (strstr_(n, kw[i])) return 1;
    return 0;
}

static void dump_class(Class c) {
    const char *n = class_getName(c);
    if (!n) return;
    logline("== %s", n);
    unsigned int mc = 0;
    void **ms = class_copyMethodList(c, &mc);
    for (unsigned i = 0; i < mc; i++) {
        SEL s = method_getName(ms[i]);
        logline("  -%-46s %s", sel_getName(s), method_getTypeEncoding(ms[i]));
    }
    free(ms);
    Class meta = object_getClass((id)c);
    ms = class_copyMethodList(meta, &mc);
    for (unsigned i = 0; i < mc; i++) {
        SEL s = method_getName(ms[i]);
        logline("  +%-46s %s", sel_getName(s), method_getTypeEncoding(ms[i]));
    }
    free(ms);
    unsigned int pc = 0;
    void **props = class_copyPropertyList(c, &pc);
    for (unsigned i = 0; i < pc; i++) logline("  @property %s", property_getName(props[i]));
    free(props);
}

/* 所有零参布尔读：Expire/Sandbox/Trial/Hidden 类给 NO，其它给 YES */
static void force_bools(Class c) {
    unsigned int mc = 0;
    void **ms = class_copyMethodList(c, &mc);
    for (unsigned i = 0; i < mc; i++) {
        SEL s = method_getName(ms[i]);
        const char *sn = sel_getName(s);
        if (!sn || strchr_(sn, ':')) continue;
        if (strncmp(sn, "is", 2) != 0 && strncmp(sn, "has", 3) != 0) continue;
        const char *t = method_getTypeEncoding(ms[i]);
        if (!t) continue;
        while (*t && (*t == 'r' || *t == 'n' || *t == 'N' || *t == 'o' || *t == 'O' || *t == 'V')) t++;
        if (!(*t == 'B' || *t == 'c' || *t == 'C')) continue;
        int neg = strstr_(sn, "Expire") || strstr_(sn, "Sandbox") || strstr_(sn, "Trial") ||
                  strstr_(sn, "Hidden") || strstr_(sn, "Empty") || strstr_(sn, "Invalid");
        method_setImplementation(ms[i], (IMP)(void (*)(void))(neg ? ret_no : ret_yes));
        logline("  ~~ force %s.%s = %d", class_getName(c), sn, neg ? 0 : 1);
    }
    free(ms);
}

/* 扫描类的零参类方法，找"成功/已激活"那种枚举项，缓存起来 */
static void pick_good_entries(Class cls) {
    Class meta = object_getClass((id)cls);
    unsigned int mc = 0;
    void **ms = class_copyMethodList(meta, &mc);
    for (unsigned i = 0; i < mc; i++) {
        SEL sel = method_getName(ms[i]);
        const char *sn = sel_getName(sel);
        if (!sn || strchr_(sn, ':')) continue;
        if (strstr_(sn, "alloc") || strstr_(sn, "new") || strstr_(sn, "copy") ||
            strstr_(sn, "init") || strstr_(sn, "class") || strstr_(sn, "description") ||
            strstr_(sn, "debug")) continue;
        const char *t = method_getTypeEncoding(ms[i]);
        if (!t || *t != '@') continue;
        id obj = ((id (*)(id, SEL))objc_msgSend)((id)cls, sel);
        if (!obj) continue;
        logline("  entry +[%s %s] -> %s", class_getName(cls), sn, class_getName(object_getClass(obj)));
        if (!g_goodStatus &&
            (strstr_(sn, "success") || strstr_(sn, "active") || strstr_(sn, "activat") ||
             strstr_(sn, "purchased") || strstr_(sn, "valid") || strstr_(sn, "premium"))) {
            g_goodStatus = obj;
            logline("  ** picked good status: %s", sn);
        }
    }
    free(ms);
}

static void dump_defaults(void) {
    Class udc = (Class)objc_getClass("NSUserDefaults");
    if (!udc) return;
    id ud = ((id (*)(id, SEL))objc_msgSend)((id)udc, SELNAME("standardUserDefaults"));
    if (!ud) return;
    id dict = ((id (*)(id, SEL))objc_msgSend)(ud, SELNAME("dictionaryRepresentation"));
    if (!dict) return;
    id keys = ((id (*)(id, SEL))objc_msgSend)(dict, SELNAME("allKeys"));
    int n = keys ? ((int (*)(id, SEL))objc_msgSend)(keys, SELNAME("count")) : 0;
    logline("[chuckle] defaults keys=%d", n);
    for (int i = 0; i < n && i < 400; i++) {
        id k = ((id (*)(id, SEL, int))objc_msgSend)(keys, SELNAME("objectAtIndex:"), i);
        if (!k) continue;
        const char *ks = ((const char *(*)(id, SEL))objc_msgSend)(k, SELNAME("UTF8String"));
        if (!ks) continue;
        if (!(strstr_(ks, "purchase") || strstr_(ks, "premium") || strstr_(ks, "subscri") ||
              strstr_(ks, "vip") || strstr_(ks, "activat") || strstr_(ks, "prime"))) continue;
        const char *vs = "nil";
        id v = ((id (*)(id, SEL, id))objc_msgSend)(dict, SELNAME("objectForKey:"), k);
        if (v) {
            id desc = ((id (*)(id, SEL))objc_msgSend)(v, SELNAME("description"));
            if (desc) {
                const char *tmp = ((const char *(*)(id, SEL))objc_msgSend)(desc, SELNAME("UTF8String"));
                if (tmp) vs = tmp;
            }
        }
        logline("  [ud] %s = %s", ks, vs);
    }
}

static void scan_all(void) {
    int count = objc_getClassList(0, 0);
    if (count <= 0) return;
    Class *all = (Class *)malloc(sizeof(Class) * (unsigned long)count);
    if (!all) return;
    count = objc_getClassList(all, count);
    for (int i = 0; i < count; i++) {
        const char *n = class_getName(all[i]);
        if (!n) continue;
        if (!has_kw(n)) continue;
        if (strncmp(n, "ChuckleApp", 10) != 0 && strncmp(n, "Chuckle", 7) != 0) continue;
        dump_class(all[i]);
    }
    free(all);
}

static void install(Class bean, Class mgr) {
    logline("[chuckle] %s installing on %s / %s", VER, class_getName(bean), class_getName(mgr));
    hook_instance(mgr, "setSubscriptionsBean:", (IMP)(void (*)(void))h_setBean, &o_setBean);
    hook_instance(mgr, "handleAppPurchaseSubscriptionsBean:silent:", (IMP)(void (*)(void))h_handle, &o_handle);
    hook_instance(mgr, "handleSubscriptionResponseSilent:response:", (IMP)(void (*)(void))h_resp, &o_resp);
    hook_instance(mgr, "refreshPurchaseStatus", (IMP)(void (*)(void))h_refresh, &o_refresh);
    hook_instance(mgr, "setPurchaseStatus:", (IMP)(void (*)(void))h_status, &o_status);
    hook_instance(mgr, "validateAPPurchaseSilent:transactionId:isTest:completionHandler:", (IMP)(void (*)(void))h_val, &o_val);

    dump_defaults();
    scan_all();
    Class stCls = (Class)objc_getClass("ChuckleAppPurchaseStatus");
    if (stCls) { g_statusCls = (id)stCls; pick_good_entries(stCls); }
    force_bools(bean);
    force_bools(mgr);

    if (g_goodStatus) {
        SEL gs[2] = {SELNAME("purchaseStatus"), SELNAME("commonPurchaseStatus")};
        for (int k = 0; k < 2; k++) {
            void *m2 = class_getInstanceMethod(mgr, gs[k]);
            if (!m2) continue;
            const char *t2 = method_getTypeEncoding(m2);
            if (!t2 || *t2 != '@') { logline("  getter %s not object", sel_getName(gs[k])); continue; }
            method_setImplementation(m2, (IMP)(void (*)(void))h_return_good);
            logline("  force getter %s -> %s", sel_getName(gs[k]), class_getName(object_getClass(g_goodStatus)));
        }
    }

    hook_bool(bean, "isExpire", 0);
    hook_bool(bean, "isExpireByLocaleTime", 0);
    hook_bool(bean, "isAdvanceUser", 1);
    hook_bool(bean, "isSandboxEnvironment", 0);
    logline("[chuckle] ===== installed =====");
    dispatch_after_f(dispatch_time(0ULL, 8000000000LL), dispatch_get_main_queue(), 0, alert_work);
}

static id nsstr(const char *utf8) {
    Class s = (Class)objc_getClass("NSString");
    if (!s) return 0;
    return ((id (*)(id, SEL, const char *))objc_msgSend)((id)s, SELNAME("stringWithUTF8String:"), utf8);
}

static void alert_work(void *ctx) {
    (void)ctx;
    Class acCls = (Class)objc_getClass("UIAlertController");
    Class appCls = (Class)objc_getClass("UIApplication");
    Class actCls = (Class)objc_getClass("UIAlertAction");
    if (!acCls || !appCls || !actCls) return;
    id app = ((id (*)(id, SEL))objc_msgSend)((id)appCls, SELNAME("sharedApplication"));
    if (!app) return;
    id win = ((id (*)(id, SEL))objc_msgSend)(app, SELNAME("keyWindow"));
    id root = win ? ((id (*)(id, SEL))objc_msgSend)(win, SELNAME("rootViewController")) : 0;

    char msg[600];
    unsigned p = 0;
    const char *a = "ChuckleCrack ";
    for (unsigned i = 0; a[i] && p < sizeof(msg) - 1; i++) msg[p++] = a[i];
    for (unsigned i = 0; VER[i] && p < sizeof(msg) - 1; i++) msg[p++] = VER[i];
    const char *b = " 已加载\nhooks=";
    for (unsigned i = 0; b[i] && p < sizeof(msg) - 1; i++) msg[p++] = b[i];
    if (g_hookCount >= 10) msg[p++] = (char)('0' + (g_hookCount / 10) % 10);
    msg[p++] = (char)('0' + g_hookCount % 10);
    const char *c2 = "\nstatus: ";
    for (unsigned i = 0; c2[i] && p < sizeof(msg) - 1; i++) msg[p++] = c2[i];
    const char *st = g_goodStatus ? "good" : "none";
    for (unsigned i = 0; st[i] && p < sizeof(msg) - 1; i++) msg[p++] = st[i];
    const char *c3 = "\nlog: Documents/chuckle_crack.log";
    for (unsigned i = 0; c3[i] && p < sizeof(msg) - 1; i++) msg[p++] = c3[i];
    msg[p] = 0;

    id alert = ((id (*)(id, SEL, id, id, long))objc_msgSend)((id)acCls,
        SELNAME("alertControllerWithTitle:message:preferredStyle:"), nsstr("ChuckleCrack"), nsstr(msg), 1L);
    id ok = ((id (*)(id, SEL, id, long, id))objc_msgSend)((id)actCls,
        SELNAME("actionWithTitle:style:handler:"), nsstr("OK"), 0L, (id)0);
    if (!alert || !ok) return;
    ((void (*)(id, SEL, id))objc_msgSend)(alert, SELNAME("addAction:"), ok);
    ((void (*)(id, SEL, id, BOOL, id))objc_msgSend)(root, SELNAME("presentViewController:animated:completion:"), alert, 1, (id)0);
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
