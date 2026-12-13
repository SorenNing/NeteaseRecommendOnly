// Recommendation page presentation only. No status-bar or account changes.
static IMP gNROSecFloorStyle, gNROSecFloorGuide, gNROSecFloorView, gNROGRActivity;

static BOOL NROResetPromoHeader(id host) {
    SEL normal = sel_registerName("setDefaultStyle");
    if (![NSThread isMainThread] || !NROCheckMethod(object_getClass(host), normal, 'v', "")) return NO;
    ((void (*)(id, SEL))objc_msgSend)(host, normal);
    UIView *surface = NROView(NROObject0(host, "secFloorView"));
    if (NROIsKind(surface, "NMArkHomeSecFloorView")) {
        surface.hidden = YES;
        surface.userInteractionEnabled = NO;
        surface.accessibilityElementsHidden = YES;
    }
    return YES;
}

static BOOL NROSecFloorStyle(id self, SEL cmd) {
    if (NROResetPromoHeader(self)) return NO;
    return ((BOOL (*)(id, SEL))gNROSecFloorStyle)(self, cmd);
}

static void NROSecFloorGuide(id self, SEL cmd) {
    if (!NROResetPromoHeader(self)) ((void (*)(id, SEL))gNROSecFloorGuide)(self, cmd);
}

static void NROSecFloorView(id self, SEL cmd, id view) {
    if ([NSThread isMainThread] && NROIsKind(view, "NMArkHomeSecFloorView")) {
        UIView *surface = NROView(view);
        surface.hidden = YES;
        surface.userInteractionEnabled = NO;
        surface.accessibilityElementsHidden = YES;
    }
    ((void (*)(id, SEL, id))gNROSecFloorView)(self, cmd, view);
}

static void NROGRActivity(id self, SEL cmd) {
    SEL clear = sel_registerName("clearGRActivity");
    if (![NSThread isMainThread] || !NROCheckMethod(object_getClass(self), clear, 'v', "")) {
        ((void (*)(id, SEL))gNROGRActivity)(self, cmd);
        return;
    }
    UIView *container = NROView(NROObject0(self, "specialActivityContainer"));
    if (container && !container.hidden) ((void (*)(id, SEL))objc_msgSend)(self, clear);
}

static void NROInstallTopPromoHooks(void) {
    const char *cls = "NMRcmdHomeViewController";
    NROTryHook(&gNROSecFloorStyle, cls, "setSecFloorStyle", "", 'B', (IMP)NROSecFloorStyle);
    NROTryHook(&gNROSecFloorGuide, cls, "setGuideStyle", "", 'v', (IMP)NROSecFloorGuide);
    NROTryHook(&gNROSecFloorView, cls, "setSecFloorView:", "@", 'v', (IMP)NROSecFloorView);
    NROTryHook(&gNROGRActivity, cls, "refreshGRActivityIfNeeded", "", 'v', (IMP)NROGRActivity);
}
