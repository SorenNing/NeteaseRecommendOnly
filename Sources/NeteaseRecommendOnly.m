#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/message.h>
#import <objc/runtime.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static NSString *const kNROTargetBundle = @"com.netease.cloudmusic";
static NSString *const kNRORecommendKey = @"rcmd";
static IMP gNROOriginalLayout = NULL;
static IMP gNROOriginalSelect = NULL;
static BOOL gNROLayoutHookInstalled = NO;
static BOOL gNROSelectHookInstalled = NO;
static char kNROInitialSelectionKey, kNROHiddenCodesKey, kNROOwnedPanKey, kNROOwnedHiddenKey;

// Only restore properties this plugin changed, never enable a native-disabled pan.
static void NROSetPanLocked(UIScrollView *scroll, BOOL lock) {
    if (!scroll) return;
    UIPanGestureRecognizer *pan = scroll.panGestureRecognizer;
    if (lock && pan.enabled && !scroll.isDragging && !scroll.isDecelerating) {
        objc_setAssociatedObject(pan, &kNROOwnedPanKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        pan.enabled = NO;
    } else if (!lock && objc_getAssociatedObject(pan, &kNROOwnedPanKey)) {
        objc_setAssociatedObject(pan, &kNROOwnedPanKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        pan.enabled = YES;
    }
}

static id NROObject0(id target, const char *selectorName) {
    if (!target || !selectorName) return nil;
    SEL selector = sel_registerName(selectorName);
    if (![target respondsToSelector:selector]) return nil;
    return ((id (*)(id, SEL))objc_msgSend)(target, selector);
}

static BOOL NROTypeStartsWith(const char *type, char expected) {
    if (!type) return NO;
    while (*type && strchr("rnNoORV", *type)) type++;
    return *type == expected;
}

static BOOL NROHasLayoutSignature(Method method) {
    if (!method || method_getNumberOfArguments(method) != 3) return NO;
    char *result = method_copyReturnType(method);
    char *argument = method_copyArgumentType(method, 2);
    BOOL valid = NROTypeStartsWith(result, 'v') && NROTypeStartsWith(argument, '@');
    free(result);
    free(argument);
    return valid;
}

static BOOL NROHasSelectionSignature(Method method) {
    if (!method || method_getNumberOfArguments(method) != 4) return NO;
    char *result = method_copyReturnType(method);
    char *code = method_copyArgumentType(method, 2);
    char *animated = method_copyArgumentType(method, 3);
    BOOL valid = NROTypeStartsWith(result, 'v') && NROTypeStartsWith(code, '@') &&
        (NROTypeStartsWith(animated, 'B') || NROTypeStartsWith(animated, 'c'));
    free(result);
    free(code);
    free(animated);
    return valid;
}

static IMP NROInstallInstanceHook(Class cls, SEL selector, IMP replacement) {
    if (!cls || !selector || !replacement) return NULL;
    Method method = class_getInstanceMethod(cls, selector);
    if (!method) return NULL;

    unsigned int count = 0;
    Method *methods = class_copyMethodList(cls, &count);
    BOOL isOwnMethod = NO;
    for (unsigned int i = 0; i < count; i++) {
        if (method_getName(methods[i]) == selector) {
            method = methods[i];
            isOwnMethod = YES;
            break;
        }
    }
    free(methods);

    if (isOwnMethod) return method_setImplementation(method, replacement);

    const char *types = method_getTypeEncoding(method);
    IMP original = method_getImplementation(method);
    if (!types || !class_addMethod(cls, selector, replacement, types)) return NULL;
    return original;
}

#include "NROPlayer.inc"
#include "NROHomePane.inc"
#include "NROTopPromo.inc"
#include "NROSettings.inc"

static NSString *NROTabKeyForView(id itemView) {
    id item = NROObject0(itemView, "item");
    NSString *modelKey = NROObject0(item, "key");
    if ([modelKey isKindOfClass:[NSString class]]) return modelKey;
    return nil;
}

static void NROSelectRecommendIfSupported(id controller) {
    if (!gNROSelectHookInstalled || !controller) return;
    SEL selector = sel_registerName("scrollToTabWithTabCode:animated:");
    ((void (*)(id, SEL, id, BOOL))objc_msgSend)(controller, selector, kNRORecommendKey, NO);
}

static UIScrollView *NROTabStripScrollView(id bar) {
    id candidate = NROObject0(bar, "scrollView");
    return [candidate isKindOfClass:[UIScrollView class]] ? (UIScrollView *)candidate : nil;
}

static UIScrollView *NROHomePager(id controller) {
    id pagingController = NROObject0(controller, "scrollableViewController");
    id candidate = NROObject0(pagingController, "containerScrollView");
    return [candidate isKindOfClass:[UIScrollView class]] ? candidate : nil;
}

static void NRORestoreTab(UIView *view) {
    if (objc_getAssociatedObject(view, &kNROOwnedHiddenKey)) {
        objc_setAssociatedObject(view, &kNROOwnedHiddenKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        view.hidden = NO;
    }
}

static char kNROApplying, kNROPending;
static void NROApplyRecommendationOnly(id controller, id suppliedBar, BOOL settled);

static void NROUpdate(id controller, id bar, BOOL settled) {
    if (!controller || !bar || objc_getAssociatedObject(bar, &kNROApplying)) return;
    objc_setAssociatedObject(bar, &kNROApplying, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    [UIView performWithoutAnimation:^{
        NROApplyRecommendationOnly(controller, bar, settled);
    }];
    objc_setAssociatedObject(bar, &kNROApplying, nil, OBJC_ASSOCIATION_ASSIGN);
}

static void NRORecheck(id controller, id bar) {
    if (!bar || objc_getAssociatedObject(bar, &kNROPending)) return;
    objc_setAssociatedObject(bar, &kNROPending, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    __weak id weakController = controller, weakBar = bar;
    dispatch_async(dispatch_get_main_queue(), ^{
        id liveBar = weakBar;
        if (!liveBar || !objc_getAssociatedObject(liveBar, &kNROPending)) return;
        objc_setAssociatedObject(liveBar, &kNROPending, nil, OBJC_ASSOCIATION_ASSIGN);
        NROUpdate(weakController, liveBar, YES);
    });
}

static void NROApplyRecommendationOnly(id controller, id suppliedBar, BOOL settled) {
    if (!controller || !gNROSelectHookInstalled || !suppliedBar ||
        ![controller isKindOfClass:NSClassFromString(@"NMCombineHomeViewController")]) return;
    id bar = NROObject0(controller, "scrollableTabView");
    if (bar != suppliedBar || ![bar isKindOfClass:NSClassFromString(@"NMHomeTabbarView")]) return;

    id rawViews = NROObject0(bar, "itemViews");
    NSArray<UIView *> *itemViews = [rawViews isKindOfClass:[NSArray class]] ? [rawViews copy] : @[];
    UIScrollView *strip = NROTabStripScrollView(bar);
    UIScrollView *pager = NROHomePager(controller);
    UIView *recommendView = nil;
    NSMutableSet<NSString *> *hidden = [NSMutableSet set];
    BOOL valid = itemViews.count > 1 && strip && strip != pager;
    Class itemClass = objc_getClass("NMHomeTabbarItemView");
    for (UIView *view in itemViews) {
        if (!itemClass || ![view isKindOfClass:itemClass] || view.superview != strip) {
            valid = NO;
            break;
        }
        NSString *key = NROTabKeyForView(view);
        if (key.length == 0) { valid = NO; break; }
        if ([key isEqualToString:kNRORecommendKey]) {
            if (recommendView) { valid = NO; break; }
            recommendView = view;
        } else {
            [hidden addObject:key];
        }
    }

    NSString *current = NROObject0(controller, "nm_selectedHomeTabCode");
    id selected = NROObject0(bar, "selectedItemKey");
    BOOL onRecommendation = [kNRORecommendKey isEqual:current];
    CGFloat width = CGRectGetWidth(strip.bounds);
    CGFloat tabWidth = CGRectGetWidth(recommendView.bounds);
    valid = valid && recommendView && tabWidth > 0 && width >= tabWidth;
    if (!valid || !onRecommendation || ![kNRORecommendKey isEqual:selected]) {
        if (!settled) {
            // Preserve a compact row across a transient selection reset.
            NRORecheck(controller, bar);
            return;
        }
        // Fail open during initial loading, model replacement, or a failed selection.
        NROLayoutSettings(controller, bar, nil, NO);
        objc_setAssociatedObject(controller, &kNROHiddenCodesKey, nil, OBJC_ASSOCIATION_COPY_NONATOMIC);
        NROSetPanLocked(strip, NO);
        NROSetPanLocked(pager, NO);
        for (UIView *view in itemViews) {
            if ([view isKindOfClass:[UIView class]]) NRORestoreTab(view);
        }
        if (valid && !onRecommendation && current && [hidden containsObject:current] &&
            !pager.isDragging && !pager.isDecelerating &&
            !objc_getAssociatedObject(recommendView, &kNROInitialSelectionKey)) {
            objc_setAssociatedObject(recommendView, &kNROInitialSelectionKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            NROSelectRecommendIfSupported(controller);
            NRORecheck(controller, bar);
        }
        return;
    }

    if (pager.isDragging || pager.isDecelerating || strip.isDragging || strip.isDecelerating) return;
    objc_setAssociatedObject(controller, &kNROHiddenCodesKey, hidden, OBJC_ASSOCIATION_COPY_NONATOMIC);
    NRORestoreTab(recommendView);
    BOOL changed = NO;
    CGRect frame = recommendView.frame;
    CGFloat x = CGRectGetMinX(itemViews.firstObject.frame);
    for (UIView *view in itemViews) {
        BOOL keep = (view == recommendView);
        if (!keep && !view.hidden) {
            objc_setAssociatedObject(view, &kNROOwnedHiddenKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            view.hidden = !keep;
            changed = YES;
        }
    }
    NROSetPanLocked(strip, YES);
    if (pager.isPagingEnabled) NROSetPanLocked(pager, YES);
    // Preserve native content sizes and page mappings; only compact the rendered row.
    CGFloat leading = -strip.adjustedContentInset.left;
    if (fabs(strip.contentOffset.x - leading) > 0.5) {
        [strip setContentOffset:CGPointMake(leading, strip.contentOffset.y) animated:NO];
        changed = YES;
    }
    x = MAX(0, MIN(x, width - tabWidth));
    if (isfinite(x) && fabs(frame.origin.x - x) > 0.5) {
        frame.origin.x = x;
        recommendView.frame = frame;
        changed = YES;
    }
    NROLayoutSettings(controller, bar, recommendView, YES);
    SEL refreshSelector = sel_registerName("refreshScrollIndicatorFrameAnimated:");
    if (changed && [bar respondsToSelector:refreshSelector]) {
        ((void (*)(id, SEL, BOOL))objc_msgSend)(bar, refreshSelector, NO);
    }
}

static void NROHomeTabbarDidFinishItemLayout(id self, SEL command, id bar) {
    if (gNROOriginalLayout) {
        ((void (*)(id, SEL, id))gNROOriginalLayout)(self, command, bar);
    }

    if ([NSThread isMainThread]) {
        NROUpdate(self, bar, NO);
        return;
    }
    __weak id weakSelf = self, weakBar = bar;
    dispatch_async(dispatch_get_main_queue(), ^{ NROUpdate(weakSelf, weakBar, NO); });
}

static void NROScrollToTabWithTabCode(id self, SEL command, id code, BOOL animated) {
    NSSet *hidden = objc_getAssociatedObject(self, &kNROHiddenCodesKey);
    if ([code isKindOfClass:[NSString class]] && [hidden containsObject:code]) return;
    if (gNROOriginalSelect) {
        ((void (*)(id, SEL, id, BOOL))gNROOriginalSelect)(self, command, code, animated);
    }
}

static BOOL NROInstallHooks(void) {
    if (![NSThread isMainThread]) return NO;
    NROInstallPlayerHooks();
    NROInstallHomePaneHooks();
    NROInstallTopPromoHooks();
    NROInstallSettingsHooks();
    if (gNROLayoutHookInstalled && gNROSelectHookInstalled) return YES;
    Class cls = objc_getClass("NMCombineHomeViewController");
    if (!cls) return NO;

    SEL layoutSelector = sel_registerName("homeTabbarDidFinishItemLayout:");
    Method layoutMethod = class_getInstanceMethod(cls, layoutSelector);
    if (!gNROLayoutHookInstalled && NROHasLayoutSignature(layoutMethod)) {
        gNROOriginalLayout = NROInstallInstanceHook(cls, layoutSelector, (IMP)NROHomeTabbarDidFinishItemLayout);
        gNROLayoutHookInstalled = (gNROOriginalLayout != NULL);
    }

    SEL selectSelector = sel_registerName("scrollToTabWithTabCode:animated:");
    Method selectMethod = class_getInstanceMethod(cls, selectSelector);
    if (!gNROSelectHookInstalled && NROHasSelectionSignature(selectMethod)) {
        gNROOriginalSelect = NROInstallInstanceHook(cls, selectSelector, (IMP)NROScrollToTabWithTabCode);
        gNROSelectHookInstalled = (gNROOriginalSelect != NULL);
    }

    return gNROLayoutHookInstalled;
}

static id gNROBundleObserver = nil;

__attribute__((constructor)) static void NROInitialize(void) {
    @autoreleasepool {
        NSString *bundleID = NSBundle.mainBundle.bundleIdentifier;
        if (![bundleID isEqualToString:kNROTargetBundle]) return;
        if ([NSThread isMainThread]) NROInstallHooks();
        else dispatch_async(dispatch_get_main_queue(), ^{ NROInstallHooks(); });
        if (!gNROBundleObserver) {
            gNROBundleObserver = [[NSNotificationCenter defaultCenter]
                addObserverForName:NSBundleDidLoadNotification
                            object:nil
                             queue:[NSOperationQueue mainQueue]
                        usingBlock:^(__unused NSNotification *notification) {
                NROInstallHooks();
            }];
        }
    }
}
