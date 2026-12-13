static IMP gNROSideMenu, gNROSideGesture;
static char kNROSettingsButton, kNROHomeMenuItems;

static id NROSettingsRouter(void) {
    Class cls = objc_getClass("NMNormalURLRouter");
    SEL method = sel_registerName("defaultRouter");
    if (!NROCheckMethod(object_getClass(cls), method, '@', "")) return nil;
    id router = ((id (*)(id, SEL))objc_msgSend)(cls, method);
    return NROCheckMethod(object_getClass(router), sel_registerName("openURL:"), 'B', "@") ? router : nil;
}

@interface NROSettingsAction : NSObject
+ (void)open:(UIButton *)sender;
@end

@implementation NROSettingsAction
+ (void)open:(UIButton *)sender {
    if (!sender.window) return;
    id router = NROSettingsRouter();
    NSURL *url = [NSURL URLWithString:@"orpheus://nm/account/settings"];
    if (router && url) ((BOOL (*)(id, SEL, id))objc_msgSend)(router, sel_registerName("openURL:"), url);
}
@end

static void NROSetHomeMenu(UIViewController *host, BOOL replaced) {
    UINavigationItem *item = host.navigationItem;
    NSArray *saved = objc_getAssociatedObject(host, &kNROHomeMenuItems);
    if (!replaced) {
        if (saved && !item.leftBarButtonItems.count) item.leftBarButtonItems = saved;
        objc_setAssociatedObject(host, &kNROHomeMenuItems, nil, OBJC_ASSOCIATION_ASSIGN);
        return;
    }
    if (item.leftBarButtonItems.count) {
        objc_setAssociatedObject(host, &kNROHomeMenuItems, item.leftBarButtonItems, OBJC_ASSOCIATION_COPY_NONATOMIC);
        item.leftBarButtonItems = nil;
    }
}

static BOOL NROLayoutSettings(UIViewController *host, UIView *bar, UIView *recommend, BOOL enabled) {
    UIButton *button = objc_getAssociatedObject(bar, &kNROSettingsButton);
    if (!enabled || host.traitCollection.userInterfaceIdiom != UIUserInterfaceIdiomPhone || !gNROSideMenu || !gNROSideGesture) {
        button.hidden = YES;
        NROSetHomeMenu(host, NO);
        return NO;
    }
    CGRect rcmd = [recommend convertRect:recommend.bounds toView:bar];
    CGFloat x = ceil(CGRectGetMaxX(rcmd) + 8);
    CGFloat w = 56;
    if (!isfinite(x) || x < 0 || x + w > bar.bounds.size.width - 38 || bar.bounds.size.height < 32) {
        button.hidden = YES;
        NROSetHomeMenu(host, NO);
        return NO;
    }
    if (!button) {
        if (!NROSettingsRouter()) return NO;
        button = [UIButton buttonWithType:UIButtonTypeSystem];
        button.accessibilityIdentifier = @"NRO.Home.Settings";
        button.accessibilityLabel = @"设置";
        [button setTitle:@"设置" forState:UIControlStateNormal];
        button.titleLabel.font = [UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
        [button addTarget:NROSettingsAction.class action:@selector(open:) forControlEvents:UIControlEventTouchUpInside];
        [bar addSubview:button];
        objc_setAssociatedObject(bar, &kNROSettingsButton, button, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    CGFloat h = MIN(44, bar.bounds.size.height);
    CGRect frame = CGRectMake(x, MAX(0, MIN(bar.bounds.size.height - h, CGRectGetMidY(rcmd) - h * 0.5)), w, h);
    if (!CGRectEqualToRect(button.frame, frame)) button.frame = frame;
    button.hidden = NO;
    if (bar.subviews.lastObject != button) [bar bringSubviewToFront:button];
    NROSetHomeMenu(host, YES);
    return YES;
}

static BOOL NROHasHomeSettings(id main) {
    if (![NSThread isMainThread]) return NO;
    id tab = NROObject0(main, "ownTabBarController");
    id child = NROObject0(tab, "selectedViewController");
    if ([child isKindOfClass:UINavigationController.class]) child = ((UINavigationController *)child).topViewController;
    if (!NROIsKind(child, "NMCombineHomeViewController")) return NO;
    UIView *bar = NROView(NROObject0(child, "scrollableTabView"));
    UIButton *button = objc_getAssociatedObject(bar, &kNROSettingsButton);
    return button.window && !button.hidden;
}

static void NROSideMenu(id self, SEL cmd, BOOL animated, void (^completion)(void)) {
    if (NROHasHomeSettings(self)) return;
    ((void (*)(id, SEL, BOOL, void (^)(void)))gNROSideMenu)(self, cmd, animated, completion);
}

static void NROSideGesture(id self, SEL cmd, id recognizer) {
    if (NROHasHomeSettings(self)) return;
    ((void (*)(id, SEL, id))gNROSideGesture)(self, cmd, recognizer);
}

static void NROInstallSettingsHooks(void) {
    NROTryHook(&gNROSideMenu, "NMMainViewController", "showSlideBarAnimated:completion:", "B@", 'v', (IMP)NROSideMenu);
    NROTryHook(&gNROSideGesture, "NMMainViewController", "showSlideBarPageGestureTriggered:", "@", 'v', (IMP)NROSideGesture);
}
