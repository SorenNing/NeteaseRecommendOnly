#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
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
static const void *kNROInitialSelectionKey = &kNROInitialSelectionKey;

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

static NSString *NROTabKeyForView(id itemView) {
    NSString *directKey = NROObject0(itemView, "key");
    if ([directKey isKindOfClass:[NSString class]]) return directKey;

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

static BOOL NRODisableOnlyHorizontalPaging(id controller) {
    id pagingController = NROObject0(controller, "scrollableViewController");
    id candidate = NROObject0(pagingController, "containerScrollView");
    if (![candidate isKindOfClass:[UIScrollView class]]) return NO;

    UIScrollView *scrollView = (UIScrollView *)candidate;
    CGFloat width = CGRectGetWidth(scrollView.bounds);
    if (width <= 1.0 || !scrollView.pagingEnabled) return NO;
    if (scrollView.contentSize.width < width * 1.5 || !scrollView.scrollEnabled) return NO;

    scrollView.scrollEnabled = NO;
    return YES;
}

static void NROApplyRecommendationOnly(id controller, id suppliedBar) {
    if (!controller || !gNROSelectHookInstalled ||
        ![controller isKindOfClass:NSClassFromString(@"NMCombineHomeViewController")]) return;

    id bar = NROObject0(controller, "scrollableTabView");
    if (!bar || (suppliedBar && suppliedBar != bar)) return;

    id rawViews = NROObject0(bar, "itemViews");
    if (![rawViews isKindOfClass:[NSArray class]]) return;
    NSArray *itemViews = (NSArray *)rawViews;

    UIView *firstView = nil;
    UIView *recommendView = nil;
    for (id candidate in itemViews) {
        if (![candidate isKindOfClass:[UIView class]]) continue;
        UIView *view = (UIView *)candidate;
        if (!firstView) firstView = view;
        NSString *key = NROTabKeyForView(candidate);
        if ([key isEqualToString:kNRORecommendKey]) recommendView = view;
    }
    if (!recommendView) return;

    BOOL changed = NO;
    if (!objc_getAssociatedObject(controller, kNROInitialSelectionKey)) {
        objc_setAssociatedObject(controller, kNROInitialSelectionKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        NROSelectRecommendIfSupported(controller);
        changed = YES;
    }

    CGRect firstFrame = firstView ? firstView.frame : recommendView.frame;
    for (id candidate in itemViews) {
        if (![candidate isKindOfClass:[UIView class]]) continue;
        UIView *view = (UIView *)candidate;
        BOOL keep = (view == recommendView);
        if (view.hidden != !keep) {
            view.hidden = !keep;
            changed = YES;
        }
        if (view.accessibilityElementsHidden != !keep) {
            view.accessibilityElementsHidden = !keep;
            changed = YES;
        }
        if (keep && (!firstView || firstView.superview == view.superview)) {
            CGRect frame = view.frame;
            if (isfinite(firstFrame.origin.x) && fabs(frame.origin.x - firstFrame.origin.x) > 0.5) {
                frame.origin.x = firstFrame.origin.x;
                view.frame = frame;
                changed = YES;
            }
        }
    }

    UIScrollView *tabScrollView = NROTabStripScrollView(bar);
    if (tabScrollView) {
        CGPoint offset = tabScrollView.contentOffset;
        if (fabs(offset.x) > 0.5) {
            [tabScrollView setContentOffset:CGPointMake(0.0, offset.y) animated:NO];
            changed = YES;
        }
        CGFloat viewportWidth = CGRectGetWidth(tabScrollView.bounds);
        if (viewportWidth > 1.0 && tabScrollView.contentSize.width > viewportWidth) {
            tabScrollView.contentSize = CGSizeMake(viewportWidth, tabScrollView.contentSize.height);
            changed = YES;
        }
        if (tabScrollView.scrollEnabled) {
            tabScrollView.scrollEnabled = NO;
            changed = YES;
        }
    }

    changed |= NRODisableOnlyHorizontalPaging(controller);
    SEL refreshSelector = sel_registerName("refreshScrollIndicatorFrameAnimated:");
    if (changed && [bar respondsToSelector:refreshSelector]) {
        ((void (*)(id, SEL, BOOL))objc_msgSend)(bar, refreshSelector, NO);
    }
}

static void NROHomeTabbarDidFinishItemLayout(id self, SEL command, id bar) {
    if (gNROOriginalLayout) {
        ((void (*)(id, SEL, id))gNROOriginalLayout)(self, command, bar);
    }

    __weak id weakSelf = self;
    __weak id weakBar = bar;
    dispatch_async(dispatch_get_main_queue(), ^{
        id strongSelf = weakSelf;
        id strongBar = weakBar;
        if (strongSelf) NROApplyRecommendationOnly(strongSelf, strongBar);
    });
}

static void NROScrollToTabWithTabCode(id self, SEL command, id code, BOOL animated) {
    if (![code isKindOfClass:[NSString class]] || ![code isEqualToString:kNRORecommendKey]) return;
    if (gNROOriginalSelect) {
        ((void (*)(id, SEL, id, BOOL))gNROOriginalSelect)(self, command, code, animated);
    }
}

static BOOL NROInstallHooks(void) {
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
        dispatch_async(dispatch_get_main_queue(), ^{ NROInstallHooks(); });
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
