// ChuckleCrack.m — app.jjyy.chuckle 1.1.3 (Chuckle for Twitter X) 会员解锁 dylib
// 目标：Kotlin/KMP 层 ChuckleAppPurchaseManager + ChuckleAppSubscriptionsBean
// 构建：xcrun -sdk iphoneos clang -arch arm64 -dynamiclib -fobjc-arc \
//        -miphoneos-version-min=16.0 -framework Foundation -framework UIKit \
//        -o ChuckleCrack.dylib ChuckleCrack.m
// 注入：optool install -c load -p "@executable_path/ChuckleCrack.dylib" -t Chuckle.app/Chuckle

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <string.h>
#include <stdlib.h>

#define LOG(fmt, ...) NSLog(@"[CHUCKLE] " fmt, ##__VA_ARGS__)

static const char *kBeanCls        = "ChuckleAppSubscriptionsBean";
static const char *kSubscribesCls  = "ChuckleAppSubscribesBean";
static const char *kManagerCls     = "ChuckleAppPurchaseManager";
static const char *kStatusCls      = "ChuckleAppPurchaseStatus";
static const char *kEntitleCls     = "ChuckleAppStoreEntitlementAccess";
static bool        gDumped         = false;

#pragma mark - 基础工具

static IMP swzInstance(Class cls, SEL sel, IMP newImp) {
    Method m = class_getInstanceMethod(cls, sel);
    if (!m) return NULL;
    return method_setImplementation(m, newImp);
}

static IMP swzClass(Class cls, SEL sel, IMP newImp) {
    Method m = class_getClassMethod(cls, sel);
    if (!m) return NULL;
    return method_setImplementation(m, newImp);
}

// 只有返回类型确认为 BOOL / char / int 的时候才强制返回值，避免把对象指针写成 1 导致崩溃
static BOOL isBoolReturn(Method m) {
    const char *t = method_getTypeEncoding(m);
    if (!t) return false;
    while (*t && (*t == 'r' || *t == 'n' || *t == 'N' || *t == 'o' || *t == 'O' || *t == 'V')) t++;
    return (*t == 'B' || *t == 'c' || *t == 'C');
}

static void hookBoolGetter(Class cls, SEL sel, BOOL value) {
    Method m = class_getInstanceMethod(cls, sel);
    if (!m || !isBoolReturn(m)) return;
    IMP imp = imp_implementationWithBlock(^BOOL(id self_, SEL _cmd) {
        return value;
    });
    method_setImplementation(m, imp);
    LOG(@"force %@ -%@ => %d", NSStringFromClass(cls), NSStringFromSelector(sel), value);
}

#pragma mark - 假会员账单

static long long nowMs(void) {
    return (long long)([[NSDate date] timeIntervalSince1970] * 1000.0);
}

static void fixBean(id bean) {
    if (!bean || bean == [NSNull null]) return;
    Class c = object_getClass(bean);

    if ([bean respondsToSelector:@selector(setIsExpire:)])
        ((void (*)(id, SEL, BOOL))objc_msgSend)(bean, @selector(setIsExpire:), NO);

    if ([bean respondsToSelector:@selector(setIsSandboxEnvironment:)])
        ((void (*)(id, SEL, BOOL))objc_msgSend)(bean, @selector(setIsSandboxEnvironment:), NO);

    if ([bean respondsToSelector:@selector(setActiveCount:)]) {
        @try { ((void (*)(id, SEL, int))objc_msgSend)(bean, @selector(setActiveCount:), 1); } @catch (...) {}
    }

    if ([bean respondsToSelector:@selector(setServerTime:)]) {
        @try {
            ((void (*)(id, SEL, long long))objc_msgSend)(bean, @selector(setServerTime:), nowMs() + 315360000000LL); // +10 年
        } @catch (...) {}
    }

    // 设备列表里可能带 expireTime，一并往后推
    @try {
        SEL devSel = @selector(devices);
        if ([bean respondsToSelector:devSel]) {
            NSArray *devs = ((id (*)(id, SEL))objc_msgSend)(bean, devSel);
            if ([devs isKindOfClass:[NSArray class]] && devs.count) {
                for (id d in devs) {
                    if ([d respondsToSelector:@selector(setExpireTime:)])
                        ((void (*)(id, SEL, long long))objc_msgSend)(d, @selector(setExpireTime:), nowMs() + 315360000000LL);
                    if ([d respondsToSelector:@selector(setIsExpire:)])
                        ((void (*)(id, SEL, BOOL))objc_msgSend)(d, @selector(setIsExpire:), NO);
                }
            }
        }
    } @catch (...) {}

    LOG(@"bean patched: %@ isExpire=%d", NSStringFromClass(c),
        [bean respondsToSelector:@selector(isExpire)] ? ((BOOL (*)(id, SEL))objc_msgSend)(bean, @selector(isExpire)) : -1);
}

#pragma mark - StoreKit2 权益（Kotlin 侧 access/observation）

static void hookEntitlement(void) {
    Class acc = objc_getClass(kEntitleCls);
    if (acc) {
        // access 相关只做日志，便于二次确认；强制逻辑交给账单层
        SEL sel = @selector(access);
        Method m = class_getInstanceMethod(acc, sel);
        if (m) LOG(@"entitlement method found: -access %s", method_getTypeEncoding(m));
    }
}

#pragma mark - 广告（会员本应免广告）

static void blockAds(void) {
    Class gad = objc_getClass("GADMobileAds");
    if (gad) {
        IMP orig = swzClass(gad, @selector(startWithCompletionHandler:), imp_implementationWithBlock(^(id self_, void (^cb)(id)) {
            LOG(@"GADMobileAds start blocked");
            if (cb) cb(nil);
        }));
        if (orig) LOG(@"ads: GADMobileAds disabled");
    }
    Class vg = objc_getClass("VungleAds");
    if (vg) {
        IMP o1 = swzClass(vg, @selector(initWithAppId:completion:), imp_implementationWithBlock(^(id self_, NSString *appId, void (^cb)(NSError *)) {
            LOG(@"Vungle init blocked");
            if (cb) cb(nil);
        }));
        if (o1) LOG(@"ads: VungleAds disabled");
    }
}

#pragma mark - iCloud / 容器保护（防止去签名后 entitlements 不匹配闪退）

static void guardContainers(void) {
    Class ubiq = objc_getClass("NSUbiquitousKeyValueStore");
    if (ubiq) {
        swzClass(ubiq, @selector(defaultStore), imp_implementationWithBlock(^id(id self_, SEL _cmd) {
            return nil; // 调用方拿到 nil，[nil objectForKey:] 安全返回 nil
        }));
    }
    Class fm = objc_getClass("NSFileManager");
    if (fm) {
        swzInstance(fm, @selector(URLForUbiquityContainerIdentifier:), imp_implementationWithBlock(^id(id self_, NSString *ident) {
            return nil;
        }));
    }
    Class ck = objc_getClass("CKContainer");
    if (ck) {
        swzClass(ck, @selector(defaultContainer), imp_implementationWithBlock(^id(id self_, SEL _cmd) { return nil; }));
        swzClass(ck, @selector(containerWithIdentifier:), imp_implementationWithBlock(^id(id self_, NSString *i) { return nil; }));
    }
}

#pragma mark - 安装

static void dumpClass(Class c) {
    unsigned int n = 0;
    Method *ms = class_copyMethodList(c, &n);
    LOG(@"---- %@ (%u methods)", NSStringFromClass(c), n);
    for (unsigned i = 0; i < n; i++) {
        LOG(@"   -%-52s %s", sel_getName(method_getName(ms[i])), method_getTypeEncoding(ms[i]));
    }
    free(ms);
    Class meta = object_getClass(c);
    ms = class_copyMethodList(meta, &n);
    for (unsigned i = 0; i < n; i++) {
        LOG(@"   +%-52s %s", sel_getName(method_getName(ms[i])), method_getTypeEncoding(ms[i]));
    }
    free(ms);
}

static void installHooks(void) {
    Class bean = objc_getClass(kBeanCls);
    Class mgr  = objc_getClass(kManagerCls);
    if (!bean || !mgr) return;      // Kotlin 运行时还没注册类，等下一轮

    if (!gDumped) {
        gDumped = true;
        dumpClass(mgr);
        dumpClass(bean);
        Class sub = objc_getClass(kSubscribesCls);
        if (sub) dumpClass(sub);
    }

    // 1) 账单注入点：任何一条把账单写进 PurchaseManager 的路径
    __block IMP oSet = NULL;
    oSet = swzInstance(mgr, @selector(setSubscriptionsBean:), imp_implementationWithBlock(^(id self_, id b) {
        fixBean(b);
        ((void (*)(id, SEL, id))oSet)(self_, @selector(setSubscriptionsBean:), b);
    }));
    LOG(@"hook setSubscriptionsBean: %s", oSet ? "ok" : "missing");

    __block IMP oHandle = NULL;
    oHandle = swzInstance(mgr, @selector(handleAppPurchaseSubscriptionsBean:silent:), imp_implementationWithBlock(^(id self_, id b, BOOL silent) {
        fixBean(b);
        ((void (*)(id, SEL, id, BOOL))oHandle)(self_, @selector(handleAppPurchaseSubscriptionsBean:silent:), b, silent);
    }));
    LOG(@"hook handleAppPurchaseSubscriptionsBean:silent: %s", oHandle ? "ok" : "missing");

    __block IMP oResp = NULL;
    oResp = swzInstance(mgr, @selector(handleSubscriptionResponseSilent:response:), imp_implementationWithBlock(^(id self_, BOOL silent, id resp) {
        ((void (*)(id, SEL, BOOL, id))oResp)(self_, @selector(handleSubscriptionResponseSilent:response:), silent, resp);
        fixBean(((id (*)(id, SEL))objc_msgSend)(self_, @selector(subscriptionsBean)));
    }));
    LOG(@"hook handleSubscriptionResponseSilent:response: %s", oResp ? "ok" : "missing");

    // 2) 服务端每刷新一次就再压一次，避免被 SUBSCRIPTION_EXPIRE 覆盖
    __block IMP oRef = NULL;
    oRef = swzInstance(mgr, @selector(refreshPurchaseStatus), imp_implementationWithBlock(^(id self_) {
        ((void (*)(id, SEL))oRef)(self_, @selector(refreshPurchaseStatus));
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.2 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            @try { fixBean(((id (*)(id, SEL))objc_msgSend)(self_, @selector(subscriptionsBean))); } @catch (...) {}
        });
    }));
    LOG(@"hook refreshPurchaseStatus %s", oRef ? "ok" : "missing");

    // 3) 事务校验：放行原逻辑，但落地后立刻把账单改成有效
    __block IMP oVal = NULL;
    oVal = swzInstance(mgr, @selector(validateAPPurchaseSilent:transactionId:isTest:completionHandler:),
        imp_implementationWithBlock(^(id self_, BOOL silent, id tid, BOOL test, id cb) {
            LOG(@"validateAPPurchaseSilent tid=%@", tid);
            ((void (*)(id, SEL, BOOL, id, BOOL, id))oVal)(self_, @selector(validateAPPurchaseSilent:transactionId:isTest:completionHandler:), silent, tid, test, cb);
            @try { fixBean(((id (*)(id, SEL))objc_msgSend)(self_, @selector(subscriptionsBean))); } @catch (...) {}
        }));
    LOG(@"hook validateAPPurchase... %s", oVal ? "ok" : "missing");

    // 3.5) 状态对象流：只打日志，方便下一轮确认 purchaseStatus 的实际取值
    __block IMP oSt = NULL;
    oSt = swzInstance(mgr, @selector(setPurchaseStatus:), imp_implementationWithBlock(^(id self_, id st) {
        LOG(@"purchaseStatus <- %@ (%@)", st, st ? NSStringFromClass(object_getClass(st)) : @"nil");
        ((void (*)(id, SEL, id))oSt)(self_, @selector(setPurchaseStatus:), st);
    }));
    LOG(@"hook setPurchaseStatus: %s", oSt ? "ok" : "missing");

    // commonPurchaseStatus 若是布尔就直接给 YES，是对象则跳过（hookBoolGetter 内有签名检查）
    hookBoolGetter(mgr, @selector(commonPurchaseStatus), YES);

    // 4) 账单对象本身：读接口全部反过来
    hookBoolGetter(bean, @selector(isExpire), NO);
    hookBoolGetter(bean, @selector(isExpireByLocaleTime), NO);
    hookBoolGetter(bean, @selector(isAdvanceUser), YES);
    hookBoolGetter(bean, @selector(isSandboxEnvironment), NO);
    hookBoolGetter(bean, @selector(isFreeTrial), NO);

    // 5) 兜底：所有 Purchase/Premium 相关类的布尔读方法
    int count = objc_getClassList(NULL, 0);
    Class *all = (Class *)malloc(sizeof(Class) * count);
    count = objc_getClassList(all, count);
    for (int i = 0; i < count; i++) {
        const char *n = class_getName(all[i]);
        if (!n) continue;
        if (strncmp(n, "ChuckleApp", 10) != 0) continue;
        if (!(strstr(n, "Purchase") || strstr(n, "Subscri") || strstr(n, "Premium") || strstr(n, "Entitle"))) continue;
        unsigned int mc = 0;
        Method *ms = class_copyMethodList(all[i], &mc);
        for (unsigned k = 0; k < mc; k++) {
            const char *sn = sel_getName(method_getName(ms[k]));
            if (!sn) continue;
            if ((strncmp(sn, "is", 2) == 0 || strncmp(sn, "has", 3) == 0) &&
                (strstr(sn, "Premium") || strstr(sn, "Advance") || strstr(sn, "Vip") ||
                 strstr(sn, "Paid") || strstr(sn, "Expire"))) {
                BOOL want = strstr(sn, "Expire") ? NO : YES;
                hookBoolGetter(all[i], method_getName(ms[k]), want);
            }
        }
        free(ms);
    }
    free(all);

    hookEntitlement();
    blockAds();
    LOG(@"===== hooks installed =====");
}

__attribute__((constructor)) static void entry(void) {
    LOG(@"ChuckleCrack loaded");
    guardContainers();

    __block int tries = 0;
    NSTimer *t = [NSTimer timerWithTimeInterval:0.15 repeats:YES block:^(NSTimer *tm) {
        tries++;
        if (objc_getClass(kBeanCls) && objc_getClass(kManagerCls)) {
            [tm invalidate];
            installHooks();
            return;
        }
        if (tries > 400) { [tm invalidate]; LOG(@"Kotlin classes never appeared"); }
    }];
    [[NSRunLoop mainRunLoop] addTimer:t forMode:NSRunLoopCommonModes];
}
