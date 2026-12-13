/* 最小 dylib：只证明"能不能加载"，不碰任何 App 对象。用来区分 代码崩溃 vs 签名/注入问题 */
typedef struct objc_object *id;
typedef struct objc_selector *SEL;
typedef struct objc_class *Class;
typedef void (*IMP)(void);
typedef unsigned long size_t;
typedef long ssize_t;
extern id objc_getClass(const char *);
extern id objc_msgSend(id, SEL, ...);
extern SEL sel_registerName(const char *);
extern int open(const char *, int, ...);
extern ssize_t write(int, const void *, size_t);
extern char *getenv(const char *);
extern void NSLog(id, ...);
extern void *dispatch_get_main_queue(void);
extern void dispatch_async_f(void *, void *, void (*)(void *));
extern unsigned long long dispatch_time(unsigned long long, long long);
extern void dispatch_after_f(unsigned long long, void *, void *, void (*)(void *));

static int fd = -1;
static char path[512];

static void wlog(const char *s) {
    if (fd < 0) {
        char *home = getenv("HOME");
        unsigned i = 0;
        if (home) {
            for (; home[i] && i < 300; i++) path[i] = home[i];
            const char *t = "/Documents/noop.log";
            for (unsigned j = 0; t[j] && i < sizeof(path) - 1; j++) path[i++] = t[j];
            path[i] = 0;
        }
        fd = path[0] ? open(path, 0x601, 0644) : -1;
        if (fd < 0) fd = open("/tmp/noop.log", 0x601, 0644);
    }
    if (fd >= 0) {
        unsigned n = 0;
        while (s[n]) n++;
        write(fd, s, n);
        write(fd, "\n", 1);
    }
}

static id nsstr(const char *u) {
    Class c = (Class)objc_getClass("NSString");
    return c ? ((id (*)(id, SEL, const char *))objc_msgSend)((id)c, sel_registerName("stringWithUTF8String:"), u) : 0;
}

static void alert(void *ctx) {
    (void)ctx;
    Class ac = (Class)objc_getClass("UIAlertController");
    Class app = (Class)objc_getClass("UIApplication");
    Class act = (Class)objc_getClass("UIAlertAction");
    if (!ac || !app || !act) return;
    id a = ((id (*)(id, SEL))objc_msgSend)((id)app, sel_registerName("sharedApplication"));
    id win = a ? ((id (*)(id, SEL))objc_msgSend)(a, sel_registerName("keyWindow")) : 0;
    id root = win ? ((id (*)(id, SEL))objc_msgSend)(win, sel_registerName("rootViewController")) : 0;
    if (!root) return;
    id c = ((id (*)(id, SEL, id, id, long))objc_msgSend)((id)ac, sel_registerName("alertControllerWithTitle:message:preferredStyle:"),
                                                        nsstr("ChuckleNoop"), nsstr("dylib loaded ok"), 1L);
    id ok = ((id (*)(id, SEL, id, long, id))objc_msgSend)((id)act, sel_registerName("actionWithTitle:style:handler:"),
                                                          nsstr("OK"), 0L, (id)0);
    if (!c || !ok) return;
    ((void (*)(id, SEL, id))objc_msgSend)(c, sel_registerName("addAction:"), ok);
    ((void (*)(id, SEL, id, int, id))objc_msgSend)(root, sel_registerName("presentViewController:animated:completion:"), c, 1, (id)0);
}

__attribute__((constructor)) static void entry(void) {
    wlog("noop dylib loaded");
    id f = nsstr("[CHUCKLE-NOOP] loaded");
    if (f) NSLog(f);
    dispatch_after_f(dispatch_time(0ULL, 8000000000LL), dispatch_get_main_queue(), 0, alert);
}
