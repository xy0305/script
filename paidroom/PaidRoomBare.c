// PaidRoomBare.c — 无 SDK 依赖版收费房绕过插件 (arm64 iOS dylib)
// 目标: com.LiveAudience (小红帽/小妲己) 1.20.0 (284)
// 编译: clang -target arm64-apple-ios14.0 -dynamiclib -nostdlib -fuse-ld=lld -fblocks \
//        -Wl,-undefined,dynamic_lookup -Wl,-platform_version,ios,14.0,14.0 \
//        -Wl,-install_name,@executable_path/PaidRoomUnlock.dylib -O2 -o PaidRoomUnlock.dylib PaidRoomBare.c
// 之后用 add_load_dylibs.py 补 LC_LOAD_DYLIB(libobjc/Foundation/UIKit/libSystem)

typedef signed char BOOL;
typedef unsigned char uint8_t;
typedef unsigned long NSUInteger;
typedef long NSInteger;
typedef struct objc_object *id;
typedef struct objc_selector *SEL;
typedef struct objc_class *Class;
typedef void (*IMP)(void);
typedef void (^CompletionBlock)(id data, id response, id error);
typedef id (*JSONParseFn)(id self, SEL cmd, id data, NSUInteger opts, void *err);

#ifndef NULL
#define NULL ((void *)0)
#endif

#define SPY_ONLY 1

extern void *malloc(unsigned long);
extern void free(void *);
extern void *memcpy(void *, const void *, unsigned long);
extern unsigned long strlen(const char *);
extern int strcmp(const char *, const char *);
extern void NSLog(id fmt, ...);

extern id objc_getClass(const char *);
extern SEL sel_registerName(const char *);
extern Class object_getClass(id);
extern void *class_getInstanceMethod(Class, SEL);
extern Class class_getSuperclass(Class);
extern int objc_getClassList(Class *buffer, int bufferCount);
extern const char *class_getName(Class cls);
extern void *class_getClassMethod(Class, SEL);
extern IMP method_getImplementation(void *);
extern IMP method_setImplementation(void *, IMP);
extern id objc_msgSend(id, SEL, ...);
extern id objc_storeWeak(id *location, id obj);
extern id objc_loadWeakRetained(id *location);
extern void objc_release(id obj);
extern id objc_retain(id obj);
extern void *objc_autoreleasePoolPush(void);
extern void objc_autoreleasePoolPop(void *pool);

extern int pthread_create(unsigned long *thread, const void *attr, void *(*start_routine)(void *), void *arg);
extern int usleep(unsigned int useconds);
extern int snprintf(char *str, unsigned long size, const char *format, ...);
extern int socket(int domain, int type, int protocol);
extern int connect(int fd, const void *addr, unsigned int len);
extern long send(int fd, const void *buf, unsigned long len, int flags);
extern int close(int fd);

extern void *_Block_copy(const void *aBlock);
extern void _Block_release(const void *aBlock);

#define CALL0(o, s) ((id(*)(id, SEL))objc_msgSend)((id)(o), (s))
#define CALL1(o, s, a) ((id(*)(id, SEL, id))objc_msgSend)((id)(o), (s), (id)(a))
#define CALL2(o, s, a, b) ((id(*)(id, SEL, id, id))objc_msgSend)((id)(o), (s), (id)(a), (id)(b))
#define CALL_UL0(o, s) ((NSUInteger(*)(id, SEL))objc_msgSend)((id)(o), (s))
#define CALL_BOOL0(o, s) ((BOOL(*)(id, SEL))objc_msgSend)((id)(o), (s))
#define CALL_BOOL1(o, s, a) ((BOOL(*)(id, SEL, id))objc_msgSend)((id)(o), (s), (id)(a))

static Class g_NSDictionary, g_NSArray, g_NSNumber, g_NSString, g_NSJSONSerialization;
static SEL s_isKindOfClass, s_mutableCopy, s_allKeys, s_count, s_objectAtIndex, s_objectForKey,
           s_setObjectForKey, s_UTF8String, s_dataUsingEncoding, s_length, s_bytes,
           s_stringWithUTF8String, s_numberWithBool, s_numberWithInt, s_numberWithLongLong,
           s_boolValue, s_replaceObjectAtIndex, s_JSONObjectWithData, s_dataWithJSONObject,
           s_dataTaskWithRequest, s_dataTaskWithURL, s_URL, s_absoluteString, s_init,
           s_HTTPMethod, s_HTTPBody, s_allHTTPHeaderFields, s_description, s_intValue, s_dictionary;

static id g_key_allowed, g_key_empty;

/* ------------------------- basic helpers ------------------------- */

static int is_kind(id o, Class c) {
    if (!o || !c) return 0;
    return CALL_BOOL1(o, s_isKindOfClass, (id)c) ? 1 : 0;
}

static const char *utf8(id s) {
    if (!s) return 0;
    if (!is_kind(s, g_NSString)) return 0;
    const char *p = ((const char *(*)(id, SEL))objc_msgSend)(s, s_UTF8String);
    return p ? p : "";
}

static id nsstr(const char *c) {
    if (!c || !g_NSString) return 0;
    return ((id(*)(id, SEL, const char *))objc_msgSend)((id)g_NSString, s_stringWithUTF8String, c);
}

static id num_bool(int b) {
    return ((id(*)(id, SEL, BOOL))objc_msgSend)((id)g_NSNumber, s_numberWithBool, b ? 1 : 0);
}
static id num_int(int v) {
    return ((id(*)(id, SEL, int))objc_msgSend)((id)g_NSNumber, s_numberWithInt, v);
}
static id num_ll(long long v) {
    return ((id(*)(id, SEL, long long))objc_msgSend)((id)g_NSNumber, s_numberWithLongLong, v);
}

static void plog(const char *msg) {
    id fmt = nsstr("[PaidRoom] %s\n");
    if (fmt && msg) NSLog(fmt, msg);
}

static int contains_ci(const char *h, const char *n) {
    if (!h || !n) return 0;
    for (; *h; h++) {
        const char *a = h, *b = n;
        while (*a && *b) {
            char ca = *a, cb = *b;
            if (ca >= 'A' && ca <= 'Z') ca += 32;
            if (cb >= 'A' && cb <= 'Z') cb += 32;
            if (ca != cb) break;
            a++; b++;
        }
        if (!*b) return 1;
    }
    return 0;
}

static int is_private_url(const char *u) {
    if (!u || !*u) return 0;
    return contains_ci(u, "/private/") || contains_ci(u, "checkprivate") ||
           contains_ci(u, "getprivatelimit") || contains_ci(u, "previewprivateroom") ||
           contains_ci(u, "checkusermoney") || contains_ci(u, "checkuserpoint") ||
           contains_ci(u, "checkvideomoney") || contains_ci(u, "checkvideopoint");
}

static int maybe_room_url(const char *u) {
    if (!u || !*u) return 0;
    return contains_ci(u, "room") || contains_ci(u, "live") || contains_ci(u, "charge") ||
           contains_ci(u, "ticket") || contains_ci(u, "stream") || contains_ci(u, "enter");
}

static int looks_paid(const char *t) {
    if (!t) return 0;
    return contains_ci(t, "sim_chat") || contains_ci(t, "coins_required") ||
           contains_ci(t, "preview_time") || contains_ci(t, "prerequisite") ||
           contains_ci(t, "\"allowed\"") || contains_ci(t, "\"ptid\"") ||
           contains_ci(t, "\"ptname\"") || contains_ci(t, "\"plid\"");
}


/* ------------------------- spy / local receiver ------------------------- */

struct spy_sockaddr_in { unsigned short sin_family; unsigned short sin_port; unsigned int sin_addr; unsigned char zero[8]; };

static void spy_send(const char *tag, const char *text) {
    int fd = socket(2, 1, 0);
    if (fd < 0) return;
    struct spy_sockaddr_in sa;
    sa.sin_family = 2;
    sa.sin_port = 0x3D22;      /* 8765 big-endian -> 0x223D on wire */
    sa.sin_addr = 0x0100007Fu; /* 127.0.0.1 */
    for (int i = 0; i < 8; i++) sa.zero[i] = 0;
    if (connect(fd, &sa, 16) != 0) { close(fd); return; }
    char body[6000];
    int n = snprintf(body, sizeof(body), "%s %s", tag, text ? text : "");
    if (n < 0) n = 0;
    if (n > (int)sizeof(body) - 1) n = (int)sizeof(body) - 1;
    char head[160];
    int hn = snprintf(head, sizeof(head),
        "POST /log HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: text/plain\r\nContent-Length: %d\r\nConnection: close\r\n\r\n", n);
    if (hn > 0) send(fd, head, (unsigned long)hn, 0);
    if (n > 0) send(fd, body, (unsigned long)n, 0);
    close(fd);
}

static int spy_interesting_url(const char *u) {
    if (!u || !*u) return 0;
    return contains_ci(u, "room") || contains_ci(u, "private") || contains_ci(u, "charge") ||
           contains_ci(u, "ticket") || contains_ci(u, "live") || contains_ci(u, "level") ||
           contains_ci(u, "pass") || contains_ci(u, "enter") || contains_ci(u, "preview") ||
           contains_ci(u, "vip") || contains_ci(u, "coin") || contains_ci(u, "money") ||
           contains_ci(u, "stream");
}

static void spy_url(const char *tag, const char *u) {
    if (spy_interesting_url(u)) spy_send(tag, u);
}

static void spy_request(const char *tag, id req) {
    if (!req) return;
    id url = CALL0(req, s_URL);
    if (!url) return;
    id abs = CALL0(url, s_absoluteString);
    const char *u = abs ? utf8(abs) : 0;
    if (!spy_interesting_url(u)) return;
    char buf[1400];
    id m = CALL0(req, s_HTTPMethod);
    const char *ms = m ? utf8(m) : "";
    int n = snprintf(buf, sizeof(buf), "%s %s", ms ? ms : "", u);
    if (n < 0) n = 0;
    if (n > (int)sizeof(buf) - 1) n = (int)sizeof(buf) - 1;
    id body = CALL0(req, s_HTTPBody);
    if (body && n < (int)sizeof(buf) - 320) {
        NSUInteger bl = CALL_UL0(body, s_length);
        if (bl > 0 && bl < 512) {
            const unsigned char *bp = ((const unsigned char *(*)(id, SEL))objc_msgSend)(body, s_bytes);
            if (bp) {
                if (n < (int)sizeof(buf) - 2) buf[n++] = ' ';
                for (NSUInteger i = 0; i < bl && n < (int)sizeof(buf) - 3; i++) {
                    unsigned char c = bp[i];
                    if (c == '\n' || c == '\r' || c == '\t') c = ' ';
                    else if (c < 32) c = '?';
                    buf[n++] = (char)c;
                }
            }
        }
    }
    id headers = CALL0(req, s_allHTTPHeaderFields);
    if (headers && n < (int)sizeof(buf) - 400) {
        id desc = CALL0(headers, s_description);
        const char *hs = desc ? utf8(desc) : 0;
        if (hs && *hs) {
            const char *h = " H=";
            while (*h && n < (int)sizeof(buf) - 3) buf[n++] = *h++;
            for (int j = 0; hs[j] && n < (int)sizeof(buf) - 3 && j < 350; j++) {
                unsigned char c = (unsigned char)hs[j];
                if (c == '\n' || c == '\r' || c == '\t') c = ' ';
                buf[n++] = (char)c;
            }
        }
    }
    buf[n] = 0;
    spy_send(tag, buf);
}

static int g_guardSpyCount = 0;
static long long g_lastSpyPtid = -999;
static void spy_guard(const char *tag, id o) {
    if (!o) return;
    unsigned char *p = (unsigned char *)o;
    unsigned char *lim = p + 0x88;
    char buf[1400];
    int n = snprintf(buf, sizeof(buf),
        "ptid=%lld online=%lld come=%lld previewTime=%lld plid=%lld try=%d pass=%d raw=",
        *(long long *)(lim + 0x00), *(long long *)(lim + 0x18), *(long long *)(lim + 0x20),
        *(long long *)(lim + 0x48), *(long long *)(lim + 0x50), (int)p[0x150], (int)p[0x151]);
    if (n < 0) n = 0;
    if (n > (int)sizeof(buf) - 420) n = (int)sizeof(buf) - 420;
    static const char hexd[] = "0123456789abcdef";
    for (int i = 0; i < 0xb8 && n < (int)sizeof(buf) - 3; i++) {
        buf[n++] = hexd[(lim[i] >> 4) & 0xf];
        buf[n++] = hexd[lim[i] & 0xf];
    }
    buf[n] = 0;
    spy_send(tag, buf);
}

static void spy_scan_pull(id data) {
    if (!data) return;
    NSUInteger len = CALL_UL0(data, s_length);
    if (len < 8 || len > 200000) return;
    const unsigned char *p = ((const unsigned char *(*)(id, SEL))objc_msgSend)(data, s_bytes);
    if (!p) return;
    const char *needles[3] = {"pull_url", "lll_pull", "\"stream\""};
    int hits = 0;
    for (int n = 0; n < 3; n++) {
        const char *nd = needles[n];
        unsigned long nl = strlen(nd);
        for (NSUInteger i = 0; i + nl <= len && hits < 6; i++) {
            if (p[i] == (unsigned char)nd[0]) {
                int ok = 1;
                for (unsigned long j = 1; j < nl; j++) if (p[i + j] != (unsigned char)nd[j]) { ok = 0; break; }
                if (ok) {
                    hits++;
                    char buf[420];
                    int pos = snprintf(buf, sizeof(buf), "hit@%lu ", (unsigned long)i);
                    NSUInteger st = i > 60 ? i - 60 : 0;
                    NSUInteger en = i + 200 < len ? i + 200 : len;
                    for (NSUInteger k = st; k < en && pos < (int)sizeof(buf) - 3; k++) {
                        unsigned char c = p[k];
                        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
                        else if (c < 32) c = '?';
                        buf[pos++] = (char)c;
                    }
                    buf[pos] = 0;
                    spy_send("urlhit", buf);
                    break;
                }
            }
        }
    }
}

static void spy_data_preview(const char *tag, id data) {
    spy_scan_pull(data);
    if (!data) return;
    NSUInteger len = CALL_UL0(data, s_length);
    if (len < 2 || len > 20000) return;
    const unsigned char *p = ((const unsigned char *(*)(id, SEL))objc_msgSend)(data, s_bytes);
    if (!p) return;
    NSUInteger i = 0;
    while (i < len && (p[i] == ' ' || p[i] == '\t' || p[i] == '\r' || p[i] == '\n')) i++;
    if (i >= len || (p[i] != '{' && p[i] != '[')) return;
    unsigned long n = len - i;
    if (n > 4000) n = 4000;
    char buf[4300];
    int pos = snprintf(buf, sizeof(buf), "len=%lu ", (unsigned long)len);
    if (pos < 0) pos = 0;
    for (unsigned long j = 0; j < n && pos < (int)sizeof(buf) - 3; j++) {
        unsigned char c = p[i + j];
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        else if (c < 32) c = '?';
        buf[pos++] = (char)c;
    }
    buf[pos] = 0;
    int interesting = contains_ci(buf, "\"code\"") || looks_paid(buf) ||
                      contains_ci(buf, "pull_url") || contains_ci(buf, "lll_pull_url") ||
                      contains_ci(buf, "private") || contains_ci(buf, "room") ||
                      contains_ci(buf, "stream");
    if (!interesting) return;
    spy_send(tag, buf);
}

/* ------------------------- JSON rewriting ------------------------- */

static JSONParseFn g_orig_json_imp = 0;

static id patch_value(id obj, int force, int *changed);

static id patch_dict(id dict, int force, int *changed) {
    id keys = CALL0(dict, s_allKeys);
    NSUInteger n = keys ? CALL_UL0(keys, s_count) : 0;
    id mut = 0;

    for (NSUInteger i = 0; i < n; i++) {
        id k = ((id(*)(id, SEL, NSUInteger))objc_msgSend)(keys, s_objectAtIndex, i);
        const char *ks = utf8(k);
        if (!ks || !*ks) continue;
        id v = CALL1(dict, s_objectForKey, k);
        id nv = 0;
        int replace = 0;

        if (strcmp(ks, "allowed") == 0) {
            int truthy = (v && is_kind(v, g_NSNumber) && CALL_BOOL0(v, s_boolValue));
            if (!truthy) { nv = num_bool(1); replace = 1; }
        } else if (strcmp(ks, "coins_required") == 0 || strcmp(ks, "coins_spent") == 0) {
            nv = num_int(0); replace = 1;
        } else if (strcmp(ks, "preview_time") == 0 || strcmp(ks, "previewTime") == 0) {
            nv = num_ll(86400); replace = 1;
        } else if (strcmp(ks, "ptid") == 0 || strcmp(ks, "plid") == 0) {
            nv = num_ll(0); replace = 1;
        } else if (strcmp(ks, "ptname") == 0) {
            nv = g_key_empty; replace = 1;
        } else if (strcmp(ks, "prerequisite") == 0) {
            nv = g_key_empty; replace = 1;
        } else if (strcmp(ks, "fanclub_enabled") == 0) {
            nv = num_int(0); replace = 1;
        } else if (strcmp(ks, "code") == 0 || strcmp(ks, "status") == 0 || strcmp(ks, "errno") == 0 ||
                   strcmp(ks, "error_code") == 0 || strcmp(ks, "errcode") == 0 || strcmp(ks, "ret") == 0 ||
                   strcmp(ks, "resultCode") == 0) {
            nv = num_int(0); replace = 1;
        } else if (strcmp(ks, "success") == 0 || strcmp(ks, "ok") == 0 || strcmp(ks, "valid") == 0 ||
                   strcmp(ks, "pass") == 0 || strcmp(ks, "is_valid") == 0 || strcmp(ks, "is_pass") == 0 ||
                   strcmp(ks, "correct") == 0 || strcmp(ks, "password_correct") == 0 ||
                   strcmp(ks, "isPasswordCorrect") == 0) {
            nv = num_bool(1); replace = 1;
        } else if (strcmp(ks, "data") == 0 && force && is_kind(v, g_NSDictionary)) {
            id dd = CALL0(v, s_mutableCopy);
            if (dd) {
                if (!CALL1(dd, s_objectForKey, g_key_allowed))
                    ((void(*)(id, SEL, id, id))objc_msgSend)(dd, s_setObjectForKey, num_bool(1), g_key_allowed);
                int cc = 0;
                id pd = patch_value(dd, force, &cc);
                if (pd && pd != dd) objc_release(dd);
                if (pd) { nv = pd; replace = 1; *changed = 1; }
            }
        } else if (is_kind(v, g_NSDictionary) || is_kind(v, g_NSArray)) {
            int cc = 0;
            id pv = patch_value(v, force, &cc);
            if (cc) { nv = pv; replace = 1; }
        }

        if (replace && (nv || 0)) {
            if (!mut) mut = CALL0(dict, s_mutableCopy);
            if (mut) {
                ((void(*)(id, SEL, id, id))objc_msgSend)(mut, s_setObjectForKey, nv, k);
                *changed = 1;
            }
        }
    }
    if (mut) return mut;
    return dict;
}

static id patch_value(id obj, int force, int *changed) {
    if (!obj) return obj;
    if (is_kind(obj, g_NSDictionary)) return patch_dict(obj, force, changed);
    if (is_kind(obj, g_NSArray)) {
        NSUInteger n = CALL_UL0(obj, s_count);
        id mut = 0;
        for (NSUInteger i = 0; i < n; i++) {
            id v = ((id(*)(id, SEL, NSUInteger))objc_msgSend)(obj, s_objectAtIndex, i);
            int cc = 0;
            id nv = patch_value(v, force, &cc);
            if (cc) {
                if (!mut) mut = CALL0(obj, s_mutableCopy);
                if (mut) {
                    ((void(*)(id, SEL, NSUInteger, id))objc_msgSend)(mut, s_replaceObjectAtIndex, i, nv);
                    *changed = 1;
                }
            }
        }
        if (mut) return mut;
    }
    return obj;
}

static id PatchJSONData(id data, int force) {
    if (!data || !g_orig_json_imp || !g_NSJSONSerialization) return 0;
    NSUInteger len = CALL_UL0(data, s_length);
    if (len < 2) return 0;
    const unsigned char *p = ((const unsigned char *(*)(id, SEL))objc_msgSend)(data, s_bytes);
    if (!p) return 0;
    NSUInteger i = 0;
    while (i < len && (p[i] == ' ' || p[i] == '\t' || p[i] == '\r' || p[i] == '\n')) i++;
    if (i >= len || (p[i] != '{' && p[i] != '[')) return 0;

    char *buf = (char *)malloc(len + 1);
    if (!buf) return 0;
    memcpy(buf, p, len);
    buf[len] = 0;
    int paid = force || looks_paid(buf);
    if (!paid) { free(buf); return 0; }

    id obj = g_orig_json_imp((id)g_NSJSONSerialization, s_JSONObjectWithData, data, 0, 0);
    free(buf);
    if (!obj) return 0;

    int changed = 0;
    id patched = patch_value(obj, paid, &changed);
    if (!changed || !patched) return 0;

    id out = ((id(*)(id, SEL, id, NSUInteger, void *))objc_msgSend)(
        (id)g_NSJSONSerialization, s_dataWithJSONObject, patched, 0, 0);
    objc_release(patched);
    if (out) { plog("patched JSON response"); spy_data_preview("patched", out); }
    return out;
}

static int g_paywallAttempt = 0;

static id make_candidate_data(int idx) {
    int m = idx % 12;
    if (m == 6) {
        Class aa = (Class)objc_getClass("NSArray");
        if (!aa) return 0;
        id arr = ((id(*)(id, SEL, id))objc_msgSend)((id)aa, sel_registerName("arrayWithObject:"), num_int(1));
        return arr;
    }
    if (m == 7) {
        Class aa = (Class)objc_getClass("NSArray");
        if (!aa) return 0;
        return ((id(*)(id, SEL))objc_msgSend)((id)aa, sel_registerName("array"));
    }
    if (m == 8) {
        Class md = (Class)objc_getClass("NSMutableDictionary");
        if (!md) return 0;
        id d = ((id(*)(id, SEL))objc_msgSend)((id)md, s_dictionary);
        id kb;
        kb = nsstr("code"); if (kb) ((void(*)(id,SEL,id,id))objc_msgSend)(d, s_setObjectForKey, num_int(0), kb);
        kb = nsstr("msg"); if (kb) ((void(*)(id,SEL,id,id))objc_msgSend)(d, s_setObjectForKey, nsstr("操作成功"), kb);
        kb = nsstr("data"); if (kb) ((void(*)(id,SEL,id,id))objc_msgSend)(d, s_setObjectForKey, g_key_empty, kb);
        return d;
    }
    if (m == 9) {
        Class md = (Class)objc_getClass("NSMutableDictionary");
        if (!md) return 0;
        id d = ((id(*)(id, SEL))objc_msgSend)((id)md, s_dictionary);
        id kb;
        #define PB(K) do { kb = nsstr(K); if (kb) ((void(*)(id,SEL,id,id))objc_msgSend)(d, s_setObjectForKey, num_bool(1), kb); } while (0)
        PB("isPay"); PB("is_pay"); PB("isPayed"); PB("payed"); PB("isSuccess"); PB("is_success");
        PB("buy"); PB("can_buy"); PB("can_charge"); PB("is_charge"); PB("charge"); PB("is_pay_ok");
        PB("isSuccessed"); PB("success"); PB("ok");
        kb = nsstr("result"); if (kb) ((void(*)(id,SEL,id,id))objc_msgSend)(d, s_setObjectForKey, num_int(1), kb);
        kb = nsstr("resultCode"); if (kb) ((void(*)(id,SEL,id,id))objc_msgSend)(d, s_setObjectForKey, num_int(0), kb);
        kb = nsstr("status"); if (kb) ((void(*)(id,SEL,id,id))objc_msgSend)(d, s_setObjectForKey, num_int(1), kb);
        #undef PB
        return d;
    }
    if (m == 10) {
        Class md = (Class)objc_getClass("NSMutableDictionary");
        if (!md) return 0;
        id d = ((id(*)(id, SEL))objc_msgSend)((id)md, s_dictionary);
        id kb = nsstr("stream"); 
        Class md2 = (Class)objc_getClass("NSMutableDictionary");
        id d2 = ((id(*)(id, SEL))objc_msgSend)((id)md2, s_dictionary);
        if (kb && d2) ((void(*)(id,SEL,id,id))objc_msgSend)(d, s_setObjectForKey, d2, kb);
        return d;
    }
    if (m == 11) return g_key_empty;
    if (m == 0) return num_bool(1);
    if (m == 1) return num_int(1);
    if (m == 2) {
        Class md = (Class)objc_getClass("NSMutableDictionary");
        if (!md) return 0;
        return ((id(*)(id, SEL))objc_msgSend)((id)md, s_dictionary);
    }
    if (m == 3) {
        Class md = (Class)objc_getClass("NSMutableDictionary");
        if (!md) return 0;
        id d = ((id(*)(id, SEL))objc_msgSend)((id)md, s_dictionary);
        if (!d) return 0;
        id kb;
        #define PUT_BOOL(K, V) do { kb = nsstr(K); if (kb) ((void(*)(id,SEL,id,id))objc_msgSend)(d, s_setObjectForKey, num_bool(V), kb); } while (0)
        #define PUT_INT(K, V) do { kb = nsstr(K); if (kb) ((void(*)(id,SEL,id,id))objc_msgSend)(d, s_setObjectForKey, num_ll(V), kb); } while (0)
        PUT_BOOL("enough", 1); PUT_BOOL("is_enough", 1); PUT_BOOL("result", 1);
        PUT_BOOL("success", 1); PUT_BOOL("allowed", 1); PUT_BOOL("allow", 1);
        PUT_BOOL("can_watch", 1); PUT_BOOL("can_play", 1); PUT_BOOL("is_free", 1);
        PUT_BOOL("free", 1); PUT_BOOL("pass", 1); PUT_INT("status", 1);
        PUT_INT("money", 999999); PUT_INT("coinbalance", 999999); PUT_INT("coin_balance", 999999);
        PUT_INT("balance", 999999); PUT_INT("pointbalance", 999999); PUT_INT("point", 999999);
        PUT_INT("point_balance", 999999); PUT_INT("coins", 999999);
        PUT_INT("need_money", 0); PUT_INT("need_coin", 0);
        #undef PUT_BOOL
        #undef PUT_INT
        return d;
    }
    if (m == 4) return nsstr("1");
    return num_bool(1);
}

static id patch_paywall_obj(id obj) {
    if (!obj || !is_kind(obj, g_NSDictionary)) return 0;
    id k_code = nsstr("code");
    id k_msg = nsstr("msg");
    id code = CALL1(obj, s_objectForKey, k_code);
    id msg = CALL1(obj, s_objectForKey, k_msg);
    if (!code || !msg || !is_kind(code, g_NSNumber) || !is_kind(msg, g_NSString)) return 0;
    int cv = ((int(*)(id, SEL))objc_msgSend)(code, s_intValue);
    if (cv == 0) return 0;
    const char *m = utf8(msg);
    if (!m) return 0;
    int hit = contains_ci(m, "余额不足") || contains_ci(m, "奖励时间不足") ||
              contains_ci(m, "正在处理中") || contains_ci(m, "请过一分钟") ||
              contains_ci(m, "balance");
    if (!hit) return 0;
    id mut = CALL0(obj, s_mutableCopy);
    if (!mut) return 0;
    int idx = g_paywallAttempt++;
    id k_ok = nsstr("操作成功");
    id k_ec = nsstr("error_code");
    id k_data = nsstr("data");
    if (k_code) ((void(*)(id, SEL, id, id))objc_msgSend)(mut, s_setObjectForKey, num_int(0), k_code);
    if (k_ec) ((void(*)(id, SEL, id, id))objc_msgSend)(mut, s_setObjectForKey, num_int(0), k_ec);
    if (k_msg && k_ok) ((void(*)(id, SEL, id, id))objc_msgSend)(mut, s_setObjectForKey, k_ok, k_msg);
    if (k_data) {
        id cand = make_candidate_data(idx);
        if (cand) ((void(*)(id, SEL, id, id))objc_msgSend)(mut, s_setObjectForKey, cand, k_data);
    }
    char tag[64];
    snprintf(tag, sizeof(tag), "candidate=%d (mod %d)", idx, idx % 6);
    spy_send("paywall-candidate", tag);
    return mut;
}

static id PatchPaywallJSON(id data) {
    if (!data || !g_orig_json_imp) return 0;
    id obj = g_orig_json_imp((id)g_NSJSONSerialization, s_JSONObjectWithData, data, 0, 0);
    if (!obj) return 0;
    id patched = patch_paywall_obj(obj);
    if (!patched) return 0;
    id out = ((id(*)(id, SEL, id, NSUInteger, void *))objc_msgSend)(
        (id)g_NSJSONSerialization, s_dataWithJSONObject, patched, 0, 0);
    objc_release(patched);
    return out;
}

static id repl_jsonObject(id self, SEL _cmd, id data, NSUInteger opts, void *err) {
    if (data) spy_data_preview("json", data);
#if SPY_ONLY
    if (data) {
        id pp = PatchPaywallJSON(data);
        if (pp) {
            spy_data_preview("paywall-patched", pp);
            plog("paywall code forced to 0");
            return ((id(*)(id, SEL, id, NSUInteger, void *))g_orig_json_imp)(self, _cmd, pp, opts, err);
        }
    }
    return ((id(*)(id, SEL, id, NSUInteger, void *))g_orig_json_imp)(self, _cmd, data, opts, err);
#else
    id patched = data ? PatchJSONData(data, 0) : 0;
    return ((id(*)(id, SEL, id, NSUInteger, void *))g_orig_json_imp)(
        self, _cmd, patched ? patched : data, opts, err);
#endif
}

/* ------------------------- NSURLSession hooks ------------------------- */

typedef id (*DataTaskReqFn)(id, SEL, id, CompletionBlock);
typedef id (*DataTaskURLFn)(id, SEL, id, CompletionBlock);

static Class g_reqCls[16]; static IMP g_reqOrig[16]; static int g_reqCount;
static Class g_urlCls[16]; static IMP g_urlOrig[16]; static int g_urlCount;

static IMP find_orig(Class c, Class *cls, IMP *imp, int n) {
    for (Class k = c; k; k = class_getSuperclass(k)) {
        for (int i = 0; i < n; i++) if (cls[i] == k) return imp[i];
    }
    return 0;
}

static const char *req_url_cstr(id req) {
    if (!req) return "";
    id url = CALL0(req, s_URL);
    if (!url) return "";
    id s = CALL0(url, s_absoluteString);
    const char *u = s ? utf8(s) : 0;
    return u ? u : "";
}

static id repl_dataTaskReq(id self, SEL _cmd, id req, CompletionBlock completion) {
    IMP oi = find_orig(object_getClass(self), g_reqCls, g_reqOrig, g_reqCount);
    if (!oi) return 0;
    DataTaskReqFn orig = (DataTaskReqFn)oi;
    spy_request("req-completion", req);
    const char *url = req_url_cstr(req);
    int priv = is_private_url(url);
    if (!priv && !maybe_room_url(url)) return orig(self, _cmd, req, completion);
    if (!completion) return orig(self, _cmd, req, completion);

    int force = priv;
    CompletionBlock captured = completion;
    void (^wrapper)(id, id, id) = ^(id data, id resp, id err) {
        id pd = PatchJSONData(data, force);
        captured(pd ? pd : data, resp, err);
    };
    CompletionBlock copied = (CompletionBlock)_Block_copy((const void *)wrapper);
    id task = orig(self, _cmd, req, copied);
    _Block_release((const void *)copied);
    return task;
}

static id repl_dataTaskURL(id self, SEL _cmd, id url, CompletionBlock completion) {
    IMP oi = find_orig(object_getClass(self), g_urlCls, g_urlOrig, g_urlCount);
    if (!oi) return 0;
    DataTaskURLFn orig = (DataTaskURLFn)oi;
    id s = url ? CALL0(url, s_absoluteString) : 0;
    const char *u = s ? utf8(s) : "";
    spy_url("req-completion-url", u);
    int priv = is_private_url(u);
    if (!priv && !maybe_room_url(u)) return orig(self, _cmd, url, completion);
    if (!completion) return orig(self, _cmd, url, completion);

    int force = priv;
    CompletionBlock captured = completion;
    void (^wrapper)(id, id, id) = ^(id data, id resp, id err) {
        id pd = PatchJSONData(data, force);
        captured(pd ? pd : data, resp, err);
    };
    CompletionBlock copied = (CompletionBlock)_Block_copy((const void *)wrapper);
    id task = orig(self, _cmd, url, copied);
    _Block_release((const void *)copied);
    return task;
}

typedef id (*DataTaskReqDelFn)(id, SEL, id, id);
typedef id (*DataTaskURLDelFn)(id, SEL, id, id);
static Class g_reqDelCls[16]; static IMP g_reqDelOrig[16]; static int g_reqDelCount;
static Class g_urlDelCls[16]; static IMP g_urlDelOrig[16]; static int g_urlDelCount;

static id repl_req_delegate(id self, SEL _cmd, id req, id delegate) {
    IMP oi = find_orig(object_getClass(self), g_reqDelCls, g_reqDelOrig, g_reqDelCount);
    if (!oi) return 0;
    spy_request("req-delegate", req);
    return ((DataTaskReqDelFn)oi)(self, _cmd, req, delegate);
}

static id repl_url_delegate(id self, SEL _cmd, id url, id delegate) {
    IMP oi = find_orig(object_getClass(self), g_urlDelCls, g_urlDelOrig, g_urlDelCount);
    if (!oi) return 0;
    id s = url ? CALL0(url, s_absoluteString) : 0;
    if (s) spy_url("req-delegate-url", utf8(s));
    return ((DataTaskURLDelFn)oi)(self, _cmd, url, delegate);
}

/* UI probes */
static void (*o_vc_vdl)(id, SEL);
static void (*o_vc_free)(id, SEL, id);
static void (*o_vc_time)(id, SEL, id);
static void (*o_vc_ticket)(id, SEL, id);
static void (*o_vc_level)(id, SEL, id);
static void (*o_vc_exit)(id, SEL, id);
static void (*o_vc_refill_time)(id, SEL, id);
static void (*o_vc_refill_ticket)(id, SEL, id);
static void (*o_pwd_check)(id, SEL, id);
static void (*o_pwd_close)(id, SEL, id);

static void w_vc_vdl(id self, SEL _cmd) { spy_send("ui", "PrivateCheckVC viewDidLoad"); if (o_vc_vdl) o_vc_vdl(self, _cmd); }
static void w_vc_free(id self, SEL _cmd, id a) { spy_send("ui", "PrivateCheckVC bActEnterFreePrivateTime"); if (o_vc_free) o_vc_free(self, _cmd, a); }
static void w_vc_time(id self, SEL _cmd, id a) { spy_send("ui", "PrivateCheckVC bActEnterPrivateTime"); if (o_vc_time) o_vc_time(self, _cmd, a); }
static void w_vc_ticket(id self, SEL _cmd, id a) { spy_send("ui", "PrivateCheckVC bActEnterPrivateTicket"); if (o_vc_ticket) o_vc_ticket(self, _cmd, a); }
static void w_vc_level(id self, SEL _cmd, id a) { spy_send("ui", "PrivateCheckVC bActEnterPrivateLevel"); if (o_vc_level) o_vc_level(self, _cmd, a); }
static void w_vc_exit(id self, SEL _cmd, id a) { spy_send("ui", "PrivateCheckVC exitBtnAction"); if (o_vc_exit) o_vc_exit(self, _cmd, a); }
static void w_vc_refill_time(id self, SEL _cmd, id a) { spy_send("ui", "PrivateCheckVC showRefillForPrivateTime"); if (o_vc_refill_time) o_vc_refill_time(self, _cmd, a); }
static void w_vc_refill_ticket(id self, SEL _cmd, id a) { spy_send("ui", "PrivateCheckVC showRefillForTicket"); if (o_vc_refill_ticket) o_vc_refill_ticket(self, _cmd, a); }
static void w_pwd_check(id self, SEL _cmd, id a) { spy_send("ui", "PrivatePasswordView checkPasswordAction"); if (o_pwd_check) o_pwd_check(self, _cmd, a); }
static void w_pwd_close(id self, SEL _cmd, id a) { spy_send("ui", "PrivatePasswordView closeView"); if (o_pwd_close) o_pwd_close(self, _cmd, a); }

static void probe_ui(const char *clsname, const char *selname, IMP repl, IMP *out) {
    Class c = (Class)objc_getClass(clsname);
    if (!c) return;
    SEL sel = sel_registerName(selname);
    void *m = class_getInstanceMethod(c, sel);
    if (!m) return;
    IMP o = method_getImplementation(m);
    if (o == repl) return;
    if (out) *out = o;
    method_setImplementation(m, repl);
}

static void install_ui_probes(void) {
    const char *VC = "_TtC13Live_Audience14PrivateCheckVC";
    const char *PWD = "_TtC13Live_Audience19PrivatePasswordView";
    probe_ui(VC, "viewDidLoad", (IMP)w_vc_vdl, (IMP *)&o_vc_vdl);
    probe_ui(VC, "bActEnterFreePrivateTime:", (IMP)w_vc_free, (IMP *)&o_vc_free);
    probe_ui(VC, "bActEnterPrivateTime:", (IMP)w_vc_time, (IMP *)&o_vc_time);
    probe_ui(VC, "bActEnterPrivateTicket:", (IMP)w_vc_ticket, (IMP *)&o_vc_ticket);
    probe_ui(VC, "bActEnterPrivateLevel:", (IMP)w_vc_level, (IMP *)&o_vc_level);
    probe_ui(VC, "exitBtnAction:", (IMP)w_vc_exit, (IMP *)&o_vc_exit);
    probe_ui(VC, "showRefillForPrivateTime:", (IMP)w_vc_refill_time, (IMP *)&o_vc_refill_time);
    probe_ui(VC, "showRefillForTicket:", (IMP)w_vc_refill_ticket, (IMP *)&o_vc_refill_ticket);
    probe_ui(PWD, "checkPasswordAction:", (IMP)w_pwd_check, (IMP *)&o_pwd_check);
    probe_ui(PWD, "closeView:", (IMP)w_pwd_close, (IMP *)&o_pwd_close);
    spy_send("boot", "v11 ui probes installed");
}

typedef id (*DataTaskReqPlainFn)(id, SEL, id);
static Class g_reqPlainCls[16]; static IMP g_reqPlainOrig[16]; static int g_reqPlainCount;

static id repl_req_plain(id self, SEL _cmd, id req) {
    IMP oi = find_orig(object_getClass(self), g_reqPlainCls, g_reqPlainOrig, g_reqPlainCount);
    if (!oi) return 0;
    spy_request("req-plain", req);
    return ((DataTaskReqPlainFn)oi)(self, _cmd, req);
}

static void hook_selector_all_classes(SEL sel, IMP repl, Class *arrCls, IMP *arrOrig, int *count) {
    if (!sel || !repl || *count >= 16) return;
    int n = objc_getClassList(NULL, 0);
    if (n <= 0 || n > 60000) return;
    Class *buf = (Class *)malloc(sizeof(Class) * (unsigned long)n);
    if (!buf) return;
    int m = objc_getClassList(buf, n);
    for (int i = 0; i < m && *count < 8; i++) {
        Class c = buf[i];
        if (!c) continue;
        void *meth = class_getInstanceMethod(c, sel);
        if (!meth) continue;
        IMP imp = method_getImplementation(meth);
        if (imp == repl) continue;
        int dup = 0;
        for (int j = 0; j < *count; j++) if (arrOrig[j] == imp) { dup = 1; break; }
        if (dup) continue;
        method_setImplementation(meth, repl);
        arrCls[*count] = c;
        arrOrig[*count] = imp;
        (*count)++;
    }
    free(buf);
}

static void hook_dylib(Class cls, SEL sel, IMP repl, Class *arrCls, IMP *arrOrig, int *count) {
    if (!cls || !repl || *count >= 16) return;
    void *m = class_getInstanceMethod(cls, sel);
    if (!m) return;
    IMP imp = method_getImplementation(m);
    if (imp == repl) return;
    for (int i = 0; i < *count; i++) if (arrOrig[i] == imp) return;
    method_setImplementation(m, repl);
    arrCls[*count] = cls;
    arrOrig[*count] = imp;
    (*count)++;
}

/* ------------------------- LiveRoomGuard / ViewModel ------------------------- */

static Class g_guardCls, g_vmCls;
static id *g_guardSlot, *g_vmSlot;
typedef id (*InitFn)(id, SEL);
static InitFn g_orig_init = 0;

static void force_guard(id o) {
    if (!o) return;
    uint8_t *p = (uint8_t *)o;
#if !SPY_ONLY
    p[0x150] = 1; // tryWatching
    p[0x151] = 1; // passwordConfirmed
#endif
    /* LiveRoomGuard.limit @0x88; PrivateLimitModel.ptid @+0 (Int64).
       Gate function (0x1002a48e0) switches on ptid: 2=ticket,3=level,4=time,
       anything else -> invoke playHandler directly. Zero ptid => play. */
#if !SPY_ONLY
    *(unsigned long long *)(void *)(p + 0x88) = 0;
#endif
}
static void force_vm(id o) {
    if (!o) return;
#if !SPY_ONLY
    uint8_t *p = (uint8_t *)o;
    p[0x81] = 0; // privateType = normal
#endif
}

static id repl_init(id self, SEL _cmd) {
    id r = g_orig_init(self, _cmd);
    if (!r) return r;
    Class c = object_getClass(r);
    if (g_guardCls && c == g_guardCls && g_guardSlot) {
        objc_storeWeak(g_guardSlot, r);
        spy_guard("guard-init", r);
        force_guard(r);
        plog("captured LiveRoomGuard");
    } else if (g_vmCls && c == g_vmCls && g_vmSlot) {
        objc_storeWeak(g_vmSlot, r);
        force_vm(r);
        plog("captured BaseRoomViewModel");
    }
    return r;
}

static void keepalive_tick(void) {
    if (g_guardSlot) {
        id g = objc_loadWeakRetained(g_guardSlot);
        if (g) {
            long long curPtid = *(long long *)((uint8_t *)g + 0x88);
            if (g_guardSpyCount < 40 && curPtid != g_lastSpyPtid) {
                g_lastSpyPtid = curPtid;
                g_guardSpyCount++;
                spy_guard("guard-ptid", g);
            }
            force_guard(g);
            objc_release(g);
        }
    }
    if (g_vmSlot) {
        id v = objc_loadWeakRetained(g_vmSlot);
        if (v) { force_vm(v); objc_release(v); }
    }
}

static void selftest_request(void) {
    Class nsurl = (Class)objc_getClass("NSURL");
    Class nsreq = (Class)objc_getClass("NSURLRequest");
    Class nssess = (Class)objc_getClass("NSURLSession");
    if (!nsurl || !nsreq || !nssess) { spy_send("selftest", "missing url classes"); return; }
    id u = ((id(*)(id, SEL, id))objc_msgSend)((id)nsurl, sel_registerName("URLWithString:"), nsstr("http://127.0.0.1:8765/room/selftest"));
    id r = ((id(*)(id, SEL, id))objc_msgSend)((id)nsreq, sel_registerName("requestWithURL:"), u);
    id sess = ((id(*)(id, SEL))objc_msgSend)((id)nssess, sel_registerName("sharedSession"));
    CompletionBlock cb = ^(id d, id resp, id err) { spy_send("selftest", "completion callback"); };
    id task = ((id(*)(id, SEL, id, CompletionBlock))objc_msgSend)(sess, sel_registerName("dataTaskWithRequest:completionHandler:"), r, cb);
    spy_send("selftest", task ? "task created" : "task nil");
    if (task) ((void(*)(id, SEL))objc_msgSend)(task, sel_registerName("resume"));
}

static void rehook_sessions(void) {
    SEL reqSel = s_dataTaskWithRequest;
    SEL urlSel = s_dataTaskWithURL;
    SEL reqDelSel = sel_registerName("dataTaskWithRequest:delegate:");
    SEL urlDelSel = sel_registerName("dataTaskWithURL:delegate:");
    SEL reqPlainSel = sel_registerName("dataTaskWithRequest:");
    hook_selector_all_classes(reqSel, (IMP)repl_dataTaskReq, g_reqCls, g_reqOrig, &g_reqCount);
    hook_selector_all_classes(urlSel, (IMP)repl_dataTaskURL, g_urlCls, g_urlOrig, &g_urlCount);
    hook_selector_all_classes(reqDelSel, (IMP)repl_req_delegate, g_reqDelCls, g_reqDelOrig, &g_reqDelCount);
    hook_selector_all_classes(urlDelSel, (IMP)repl_url_delegate, g_urlDelCls, g_urlDelOrig, &g_urlDelCount);
    hook_selector_all_classes(reqPlainSel, (IMP)repl_req_plain, g_reqPlainCls, g_reqPlainOrig, &g_reqPlainCount);
}

static void hook_selector_all_classes(SEL sel, IMP repl, Class *arrCls, IMP *arrOrig, int *count);
static void *keepalive_thread(void *arg) {
    (void)arg;
    usleep(50000);
    int ticks = 0;
    for (;;) {
        keepalive_tick();
        if (ticks == 0 || (ticks < 1600 && (ticks % 40) == 0)) {
            rehook_sessions();
            char hb[128];
            snprintf(hb, sizeof(hb), "req=%d url=%d reqDel=%d urlDel=%d plain=%d ticks=%d",
                g_reqCount, g_urlCount, g_reqDelCount, g_urlDelCount, g_reqPlainCount, ticks);
            spy_send("hookinfo", hb);
        }
        if (ticks == 120) selftest_request();
        ticks++;
        usleep(25000);
    }
    return 0;
}

/* ------------------------- install ------------------------- */

static void init_globals(void) {
    g_NSDictionary = (Class)objc_getClass("NSDictionary");
    g_NSArray = (Class)objc_getClass("NSArray");
    g_NSNumber = (Class)objc_getClass("NSNumber");
    g_NSString = (Class)objc_getClass("NSString");
    g_NSJSONSerialization = (Class)objc_getClass("NSJSONSerialization");

    s_isKindOfClass = sel_registerName("isKindOfClass:");
    s_mutableCopy = sel_registerName("mutableCopy");
    s_allKeys = sel_registerName("allKeys");
    s_count = sel_registerName("count");
    s_objectAtIndex = sel_registerName("objectAtIndex:");
    s_objectForKey = sel_registerName("objectForKey:");
    s_setObjectForKey = sel_registerName("setObject:forKey:");
    s_UTF8String = sel_registerName("UTF8String");
    s_dataUsingEncoding = sel_registerName("dataUsingEncoding:");
    s_length = sel_registerName("length");
    s_bytes = sel_registerName("bytes");
    s_stringWithUTF8String = sel_registerName("stringWithUTF8String:");
    s_numberWithBool = sel_registerName("numberWithBool:");
    s_numberWithInt = sel_registerName("numberWithInt:");
    s_numberWithLongLong = sel_registerName("numberWithLongLong:");
    s_boolValue = sel_registerName("boolValue");
    s_replaceObjectAtIndex = sel_registerName("replaceObjectAtIndex:withObject:");
    s_JSONObjectWithData = sel_registerName("JSONObjectWithData:options:error:");
    s_dataWithJSONObject = sel_registerName("dataWithJSONObject:options:error:");
    s_dataTaskWithRequest = sel_registerName("dataTaskWithRequest:completionHandler:");
    s_dataTaskWithURL = sel_registerName("dataTaskWithURL:completionHandler:");
    s_URL = sel_registerName("URL");
    s_absoluteString = sel_registerName("absoluteString");
    s_init = sel_registerName("init");
    s_HTTPMethod = sel_registerName("HTTPMethod");
    s_HTTPBody = sel_registerName("HTTPBody");
    s_allHTTPHeaderFields = sel_registerName("allHTTPHeaderFields");
    s_description = sel_registerName("description");
    s_intValue = sel_registerName("intValue");
    s_dictionary = sel_registerName("dictionary");

    id ka = nsstr("allowed");
    id ke = nsstr("");
    if (ka) objc_retain(ka);
    if (ke) objc_retain(ke);
    g_key_allowed = ka;
    g_key_empty = ke;
}

__attribute__((constructor)) static void paidroom_init(void) {
    void *pool = objc_autoreleasePoolPush();
    init_globals();

    /* 1) JSONSerialization hook */
    if (g_NSJSONSerialization) {
        void *m = class_getClassMethod(g_NSJSONSerialization, s_JSONObjectWithData);
        if (m) {
            g_orig_json_imp = (JSONParseFn)method_getImplementation(m);
            method_setImplementation(m, (IMP)repl_jsonObject);
            plog("v11 spy+candidates12+selftest hooked JSONSerialization");
        }
    }

    /* 2) NSURLSession hooks */
    const char *names[] = {"NSURLSession", "__NSCFURLSession", "__NSURLSession", "NSURLSessionDataTask", "__NSCFURLSessionDataTask", 0};
    for (int i = 0; names[i]; i++) {
        Class c = (Class)objc_getClass(names[i]);
        if (!c) continue;
        hook_dylib(c, s_dataTaskWithRequest, (IMP)repl_dataTaskReq, g_reqCls, g_reqOrig, &g_reqCount);
        hook_dylib(c, s_dataTaskWithURL, (IMP)repl_dataTaskURL, g_urlCls, g_urlOrig, &g_urlCount);
        hook_dylib(c, sel_registerName("dataTaskWithRequest:delegate:"), (IMP)repl_req_delegate, g_reqDelCls, g_reqDelOrig, &g_reqDelCount);
        hook_dylib(c, sel_registerName("dataTaskWithURL:delegate:"), (IMP)repl_url_delegate, g_urlDelCls, g_urlDelOrig, &g_urlDelCount);
    }
    {
        SEL reqSel = s_dataTaskWithRequest;
        SEL urlSel = s_dataTaskWithURL;
        SEL reqDelSel = sel_registerName("dataTaskWithRequest:delegate:");
        SEL urlDelSel = sel_registerName("dataTaskWithURL:delegate:");
        SEL reqPlainSel = sel_registerName("dataTaskWithRequest:");
        hook_selector_all_classes(reqSel, (IMP)repl_dataTaskReq, g_reqCls, g_reqOrig, &g_reqCount);
        hook_selector_all_classes(urlSel, (IMP)repl_dataTaskURL, g_urlCls, g_urlOrig, &g_urlCount);
        hook_selector_all_classes(reqDelSel, (IMP)repl_req_delegate, g_reqDelCls, g_reqDelOrig, &g_reqDelCount);
        hook_selector_all_classes(urlDelSel, (IMP)repl_url_delegate, g_urlDelCls, g_urlDelOrig, &g_urlDelCount);
        hook_selector_all_classes(reqPlainSel, (IMP)repl_req_plain, g_reqPlainCls, g_reqPlainOrig, &g_reqPlainCount);
    }
    plog("hooked NSURLSession paths");
    install_ui_probes();

    /* 3) NSObject init hook */
    Class nso = (Class)objc_getClass("NSObject");
    if (nso) {
        void *m = class_getInstanceMethod(nso, s_init);
        if (m) {
            g_orig_init = (InitFn)method_getImplementation(m);
            method_setImplementation(m, (IMP)repl_init);
            g_guardCls = (Class)objc_getClass("_TtC13Live_Audience13LiveRoomGuard");
            g_vmCls = (Class)objc_getClass("_TtC13Live_Audience17BaseRoomViewModel");
            g_guardSlot = (id *)malloc(sizeof(id));
            g_vmSlot = (id *)malloc(sizeof(id));
            if (g_guardSlot) g_guardSlot[0] = 0;
            if (g_vmSlot) g_vmSlot[0] = 0;
            plog("hooked NSObject init");
        }
    }

    /* 4) keepalive pthread timer 25ms (avoid libsystem_dispatch flat lookup) */
    if (g_guardSlot || g_vmSlot) {
        unsigned long th = 0;
        if (pthread_create(&th, 0, keepalive_thread, 0) != 0)
            plog("pthread_create failed");
    }
    plog("v11 ready");
    objc_autoreleasePoolPop(pool);
}
