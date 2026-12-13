// Mini-player geometry is independent of the native bottom navigation.
static char kNROPlayerTransform;

static UIView *NROView(id value) {
    return [value isKindOfClass:UIView.class] ? (UIView *)value : nil;
}

static BOOL NROIsKind(id value, const char *name) {
    Class cls = objc_getClass(name);
    return cls && [value isKindOfClass:cls];
}

static BOOL NROCheckMethod(Class cls, SEL sel, char ret, const char *args) {
    Method method = cls ? class_getInstanceMethod(cls, sel) : NULL;
    size_t n = strlen(args);
    if (!method || method_getNumberOfArguments(method) != n + 2) return NO;
    char type[128];
    method_getReturnType(method, type, sizeof(type));
    if (!NROTypeStartsWith(type, ret)) return NO;
    for (size_t i = 0; i < n; ++i) {
        method_getArgumentType(method, (unsigned int)i + 2, type, sizeof(type));
        if (args[i] == 'B' && NROTypeStartsWith(type, 'c')) continue;
        if (!NROTypeStartsWith(type, args[i])) return NO;
    }
    return YES;
}

static void NROTryHook(IMP *original, const char *name, const char *selector, const char *args, char ret, IMP replacement) {
    if (*original) return;
    Class cls = objc_getClass(name);
    SEL cmd = sel_registerName(selector);
    if (!NROCheckMethod(cls, cmd, ret, args)) return;
    if (strcmp(args, "{") == 0) {
        char type[128];
        method_getArgumentType(class_getInstanceMethod(cls, cmd), 2, type, sizeof(type));
        if (strcmp(type, @encode(CGRect)) != 0) return;
    }
    *original = NROInstallInstanceHook(cls, cmd, replacement);
}

static UIView *NROBottomBar(UIView *source) {
    for (UIView *up = source.superview; up && up != source.window; up = up.superview) {
        if (NROIsKind(up, "NMTabBar")) return up;
        for (UIView *sibling in up.subviews) {
            if (NROIsKind(sibling, "NMTabBar")) return sibling;
        }
    }
    return nil;
}

static UIView *NROGlassForBar(UIView *bar) {
    SEL getter = sel_registerName("overlayViewForBar:");
    const char *const classes[] = {"I27TBSystemTabsBridge", "NGSystemTabsBridge"};
    for (NSUInteger i = 0; i < sizeof(classes) / sizeof(classes[0]); ++i) {
        Class cls = objc_getClass(classes[i]);
        if (!NROCheckMethod(object_getClass(cls), getter, '@', "@")) continue;
        UIView *overlay = NROView(((id (*)(id, SEL, id))objc_msgSend)(cls, getter, bar));
        if (overlay.window == bar.window && overlay.superview && !overlay.hidden && overlay.alpha > 0.01) return overlay;
    }
    return nil;
}

static BOOL NROPlayerOwnsTransform(UIView *view) {
    NSValue *owned = objc_getAssociatedObject(view, &kNROPlayerTransform);
    return owned && CGAffineTransformEqualToTransform(view.transform, owned.CGAffineTransformValue);
}

static void NRORestorePlayerTransform(UIView *view) {
    if (!objc_getAssociatedObject(view, &kNROPlayerTransform)) return;
    if (NROPlayerOwnsTransform(view)) view.transform = CGAffineTransformIdentity;
    objc_setAssociatedObject(view, &kNROPlayerTransform, nil, OBJC_ASSOCIATION_ASSIGN);
}

static void NROUpdatePlayer(UIView *view, BOOL background) {
    UIWindow *window = view.window;
    UIView *parent = view.superview;
    if (!window || !parent || view.traitCollection.userInterfaceIdiom != UIUserInterfaceIdiomPhone) return;
    if (!CGAffineTransformIsIdentity(view.transform) && !NROPlayerOwnsTransform(view)) return;
    CGFloat w = view.bounds.size.width, h = view.bounds.size.height;
    CGFloat screenWidth = window.bounds.size.width;
    if (w < 0.63 * screenWidth || w > screenWidth + 4 || h < 34 || h > 78) {
        NRORestorePlayerTransform(view);
        return;
    }
    UIView *bar = NROBottomBar(view);
    if (!bar || bar.window != window) {
        NRORestorePlayerTransform(view);
        return;
    }
    CGPoint nativeCenter = [parent convertPoint:view.center toView:window];
    UIView *glass = NROGlassForBar(bar);
    CGRect dock = glass ? [glass convertRect:glass.bounds toView:window] : CGRectZero;
    if (!glass || dock.size.width < 180 || dock.size.width > screenWidth || dock.size.height < 28 ||
        dock.size.height > 85 || !isfinite(CGRectGetMidX(dock))) {
        // Match the pictured capsule ratio until the liquid overlay is mounted.
        dock = CGRectMake(window.bounds.origin.x + screenWidth * 0.155, 0, screenWidth * 0.69, 0);
    }
    // Never grow a compact native bar, and leave the bottom edge where UIKit put it.
    CGFloat targetWidth = MIN(w, dock.size.width);
    CGPoint dockCenter = [window convertPoint:CGPointMake(CGRectGetMidX(dock), nativeCenter.y) toView:parent];
    CGFloat dx = dockCenter.x - view.center.x;
    if (!isfinite(dx) || fabs(dx) > screenWidth * 0.15) return;
    // The separate background is only resized when it is a compact sibling, not a full-screen fog layer.
    if (background && glass && CGRectGetMinY(dock) < nativeCenter.y + 4) return;
    CGAffineTransform result = CGAffineTransformMake(targetWidth / w, 0, 0, 0.80, dx, h * 0.10);
    if (!CGAffineTransformEqualToTransform(view.transform, result)) {
        view.transform = result;
        objc_setAssociatedObject(view, &kNROPlayerTransform, [NSValue valueWithCGAffineTransform:result], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
}

#define NRO_PLAYER_SLOT(tag, isBackground) \
    static IMP gNRO##tag##Frame, gNRO##tag##Layout; \
    static void NRO##tag##Frame(UIView *self, SEL cmd, CGRect frame) { \
        if ([NSThread isMainThread]) NRORestorePlayerTransform(self); \
        ((void (*)(id, SEL, CGRect))gNRO##tag##Frame)(self, cmd, frame); \
        if ([NSThread isMainThread]) NROUpdatePlayer(self, isBackground); \
    } \
    static void NRO##tag##Layout(UIView *self, SEL cmd) { \
        ((void (*)(id, SEL))gNRO##tag##Layout)(self, cmd); \
        if ([NSThread isMainThread]) NROUpdatePlayer(self, isBackground); \
    }

NRO_PLAYER_SLOT(PlayerFloating, NO)
NRO_PLAYER_SLOT(PlayerClassic, NO)
NRO_PLAYER_SLOT(PlayerBackgroundFloating, YES)
NRO_PLAYER_SLOT(PlayerBackground, YES)

#define NRO_INSTALL_PLAYER(tag, cls) do { \
    NROTryHook(&gNRO##tag##Frame, cls, "setFrame:", "{", 'v', (IMP)NRO##tag##Frame); \
    if (gNRO##tag##Frame) NROTryHook(&gNRO##tag##Layout, cls, "layoutSubviews", "", 'v', (IMP)NRO##tag##Layout); \
} while (0)

static void NROInstallPlayerHooks(void) {
    NRO_INSTALL_PLAYER(PlayerFloating, "NMTabBarPlayingMediaFloatingView");
    NRO_INSTALL_PLAYER(PlayerClassic, "NMTabBarPlayingMediaView");
    NRO_INSTALL_PLAYER(PlayerBackgroundFloating, "NMTabBarPlayingMediaBackgroundFloatingView");
    NRO_INSTALL_PLAYER(PlayerBackground, "NMTabBarPlayingMediaBackgroundView");
}
