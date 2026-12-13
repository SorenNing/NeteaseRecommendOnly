// Keep the host collection and its live card actions. Give the embedded Mine
// scroll view a top inset for that row and use its offset for both regions.
@interface NROHomePane : UIView <UIGestureRecognizerDelegate>
@property(nonatomic, weak) UICollectionView *feed;
@property(nonatomic, strong) UIViewController *mine;
@property(nonatomic, strong) UIView *clip;
@property(nonatomic, strong) UIScrollView *mineScroll;
@property(nonatomic, strong) CAShapeLayer *feedMask;
@property(nonatomic) CGRect lastMaskRect;
@property(nonatomic, weak) UIPanGestureRecognizer *cardsPan;
@property(nonatomic) CGFloat rowInset, baseInset, anchor, dragOffset;
@property(nonatomic) BOOL observing, applying, active, originalScrollsToTop, movedTop;
- (void)refresh;
- (void)stopTracking;
@end

static CGRect NROFirstCards(UICollectionView *feed) {
    if (feed.numberOfSections < 1 || feed.bounds.size.width < 240) return CGRectNull;
    CGRect search = CGRectMake(0, 0, feed.bounds.size.width, 440);
    NSArray<UICollectionViewLayoutAttributes *> *attributes = [feed.collectionViewLayout layoutAttributesForElementsInRect:search];
    CGFloat y = CGFLOAT_MAX;
    for (UICollectionViewLayoutAttributes *attr in attributes) {
        CGRect f = attr.frame;
        if (attr.representedElementCategory == UICollectionElementCategoryCell && !attr.hidden &&
            isfinite(f.origin.y) && f.origin.y >= -1 && f.origin.y < 96 &&
            f.size.height >= 112 && f.size.height <= 335 && f.size.width >= 88) y = MIN(y, f.origin.y);
    }
    if (y == CGFLOAT_MAX) return CGRectNull;
    CGRect row = CGRectNull;
    for (UICollectionViewLayoutAttributes *attr in attributes) {
        CGRect f = attr.frame;
        if (attr.representedElementCategory == UICollectionElementCategoryCell && !attr.hidden &&
            fabs(f.origin.y - y) < 3 && f.size.height >= 112 && f.size.height <= 335 && f.size.width >= 88) {
            row = CGRectUnion(row, f);
        }
    }
    return CGRectGetWidth(row) >= feed.bounds.size.width * 0.50 ? row : CGRectNull;
}

static UIScrollView *NROFindMineScroll(UIView *root) {
    if (!root || root.bounds.size.height < 220) return nil;
    NSMutableArray<UIView *> *queue = [NSMutableArray arrayWithObject:root];
    UIScrollView *best = nil;
    CGFloat bestScore = 0;
    for (NSUInteger i = 0; i < queue.count && i < 180; ++i) {
        UIView *view = queue[i];
        if (view.hidden || view.alpha < 0.01) continue;
        if ([view isKindOfClass:UIScrollView.class]) {
            UIScrollView *scroll = (UIScrollView *)view;
            CGRect f = [view convertRect:view.bounds toView:root];
            if (scroll.scrollEnabled && f.size.height >= root.bounds.size.height * 0.62 &&
                f.size.width >= root.bounds.size.width * 0.82 && CGRectGetMinY(f) < 72 &&
                scroll.contentSize.height > 120 && scroll.contentSize.width <= f.size.width + 12) {
                CGFloat score = f.size.height * f.size.width;
                if (score > bestScore) { bestScore = score; best = scroll; }
            }
        }
        if (queue.count < 180) [queue addObjectsFromArray:view.subviews];
    }
    return best;
}

static UIViewController *NRONewMineController(void) {
    Class cls = objc_getClass("NMMineTabViewController");
    SEL make = sel_registerName("ne_router_instanceBuild:");
    if (!NROCheckMethod(object_getClass(cls), make, '@', "@")) return nil;
    id candidate = ((id (*)(id, SEL, id))objc_msgSend)(cls, make, @{});
    if (![candidate isKindOfClass:UIViewController.class] ||
        !(NROIsKind(candidate, "NMMineTabViewController") || NROIsKind(candidate, "NMMineTabRCTViewController"))) return nil;
    UIViewController *vc = candidate;
    return vc.parentViewController || vc.presentingViewController ? nil : vc;
}

static void *kNROMineOffset = &kNROMineOffset;

@implementation NROHomePane
- (void)dealloc {
    if (_observing) [_mineScroll removeObserver:self forKeyPath:@"contentOffset" context:kNROMineOffset];
    if (_cardsPan) [_feed removeGestureRecognizer:_cardsPan];
    if (_feedMask && _feed.layer.mask == _feedMask) _feed.layer.mask = nil;
    if (_movedTop) _feed.scrollsToTop = _originalScrollsToTop;
    NROSetPanLocked(_feed, NO);
}

- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event {
    UIView *hit = [super hitTest:point withEvent:event];
    return hit == self ? nil : hit;
}

- (void)syncOffset {
    UIScrollView *scroll = self.mineScroll;
    UICollectionView *feed = self.feed;
    if (!self.active || !scroll || !feed || self.applying) return;
    CGFloat pulled = scroll.contentOffset.y + scroll.adjustedContentInset.top;
    if (!isfinite(pulled)) return;
    CGFloat d = MIN(MAX(0, pulled), self.rowInset);
    CGFloat start = self.anchor + self.rowInset - d;
    self.applying = YES;
    CGRect f = CGRectMake(0, start, self.bounds.size.width, MAX(0, self.bounds.size.height - start));
    if (!CGRectEqualToRect(self.clip.frame, f)) self.clip.frame = f;
    CGRect mineFrame = CGRectMake(0, self.anchor - start, self.bounds.size.width,
                                 MAX(0, self.bounds.size.height - self.anchor));
    if (!CGRectEqualToRect(self.mine.viewIfLoaded.frame, mineFrame)) self.mine.viewIfLoaded.frame = mineFrame;
    CGFloat y = -feed.adjustedContentInset.top + d;
    if (fabs(feed.contentOffset.y - y) > 0.5) [feed setContentOffset:CGPointMake(feed.contentOffset.x, y) animated:NO];
    CGRect maskRect = CGRectMake(0, 0, feed.bounds.size.width, MAX(0, start));
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    if (!CGRectEqualToRect(self.feedMask.frame, feed.bounds)) self.feedMask.frame = feed.bounds;
    if (!CGRectEqualToRect(self.lastMaskRect, maskRect)) {
        self.feedMask.path = [UIBezierPath bezierPathWithRect:maskRect].CGPath;
        self.lastMaskRect = maskRect;
    }
    if (!feed.layer.mask) feed.layer.mask = self.feedMask;
    [CATransaction commit];
    self.applying = NO;
}

- (void)observeValueForKeyPath:(NSString *)keyPath ofObject:(id)object
                       change:(NSDictionary<NSKeyValueChangeKey, id> *)change context:(void *)context {
    if (context != kNROMineOffset) {
        [super observeValueForKeyPath:keyPath ofObject:object change:change context:context];
        return;
    }
    if ([NSThread isMainThread]) [self syncOffset];
}

- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer *)gestureRecognizer {
    if (gestureRecognizer != self.cardsPan) return YES;
    CGPoint v = [self.cardsPan velocityInView:self];
    return self.active && self.mineScroll && fabs(v.y) > fabs(v.x) * 1.25;
}

- (void)panCards:(UIPanGestureRecognizer *)pan {
    UIScrollView *scroll = self.mineScroll;
    if (!scroll || !self.active) return;
    if (pan.state == UIGestureRecognizerStateBegan) self.dragOffset = scroll.contentOffset.y;
    if (pan.state != UIGestureRecognizerStateBegan && pan.state != UIGestureRecognizerStateChanged &&
        pan.state != UIGestureRecognizerStateEnded) return;
    CGFloat low = -scroll.adjustedContentInset.top;
    CGFloat high = MAX(low, scroll.contentSize.height - scroll.bounds.size.height + scroll.adjustedContentInset.bottom);
    CGFloat y = self.dragOffset - [pan translationInView:self].y;
    if (pan.state == UIGestureRecognizerStateEnded) {
        CGFloat velocity = [pan velocityInView:self].y;
        y -= MAX(-180, MIN(180, velocity * 0.098));
    }
    [scroll setContentOffset:CGPointMake(scroll.contentOffset.x, MIN(high, MAX(low, y)))
                    animated:pan.state == UIGestureRecognizerStateEnded];
}

- (void)stopTracking {
    if (self.observing) {
        [self.mineScroll removeObserver:self forKeyPath:@"contentOffset" context:kNROMineOffset];
        self.observing = NO;
    }
    UIScrollView *scroll = self.mineScroll;
    if (scroll && fabs(scroll.contentInset.top - (self.baseInset + self.rowInset)) < 0.5) {
        UIEdgeInsets inset = scroll.contentInset;
        inset.top = self.baseInset;
        scroll.contentInset = inset;
    }
    self.rowInset = 0;
    self.mineScroll = nil;
    if (self.feed.layer.mask == self.feedMask) self.feed.layer.mask = nil;
    if (self.movedTop) self.feed.scrollsToTop = self.originalScrollsToTop;
    self.movedTop = NO;
    NROSetPanLocked(self.feed, NO);
    self.active = NO;
    self.clip.hidden = YES;
}

- (void)refresh {
    UICollectionView *feed = self.feed;
    UIView *mineView = self.mine.viewIfLoaded;
    if (self.applying || !self.window || !feed || !mineView) return;
    if (feed.superview != self.superview || (feed.layer.mask && feed.layer.mask != self.feedMask)) {
        [self stopTracking];
        return;
    }
    self.applying = YES;
    if (!CGRectEqualToRect(self.frame, feed.frame)) self.frame = feed.frame;
    CGFloat anchor = MAX(0, feed.adjustedContentInset.top);
    const CGRect first = NROFirstCards(feed);
    CGFloat height = CGRectIsNull(first) ? 0 : ceil(CGRectGetMaxY(first));
    if (!isfinite(anchor) || anchor > 145 || height < 112 || height > self.bounds.size.height * 0.65) {
        [self stopTracking];
        self.applying = NO;
        return;
    }
    self.anchor = anchor;
    if (!self.active) {
        self.clip.frame = CGRectMake(0, anchor, self.bounds.size.width, MAX(0, self.bounds.size.height - anchor));
        mineView.frame = self.clip.bounds;
    }
    UIScrollView *scroll = NROFindMineScroll(mineView);
    if (!scroll) {
        [self stopTracking];
        self.applying = NO;
        return;
    }
    if (self.mineScroll != scroll) {
        [self stopTracking];
        self.mineScroll = scroll;
        self.baseInset = scroll.contentInset.top;
        [scroll addObserver:self forKeyPath:@"contentOffset" options:0 context:kNROMineOffset];
        self.observing = YES;
    } else if (fabs(scroll.contentInset.top - (self.baseInset + self.rowInset)) > 0.5) {
        // RN sometimes reassigns its inset while changing the selected playlist tab.
        self.baseInset = scroll.contentInset.top;
    }
    CGFloat oldPull = self.active ? MAX(0, scroll.contentOffset.y + scroll.adjustedContentInset.top) : 0;
    self.rowInset = height;
    UIEdgeInsets inset = scroll.contentInset;
    if (fabs(inset.top - (self.baseInset + height)) > 0.5 || !self.active) {
        inset.top = self.baseInset + height;
        scroll.contentInset = inset;
        [scroll setContentOffset:CGPointMake(scroll.contentOffset.x, oldPull - scroll.adjustedContentInset.top) animated:NO];
    }
    if (!self.movedTop) {
        self.originalScrollsToTop = feed.scrollsToTop;
        feed.scrollsToTop = NO;
        self.movedTop = YES;
    }
    if (!self.feedMask) {
        self.feedMask = [CAShapeLayer layer];
        self.lastMaskRect = CGRectNull;
    }
    NROSetPanLocked(feed, YES);
    self.active = YES;
    self.clip.hidden = NO;
    self.applying = NO;
    [self syncOffset];
}
@end

static char kNROHomePane, kNROEmbeddedMine, kNROCreatingPane;
static IMP gNRORcmdLayout, gNRORcmdReload, gNRORCTMineInitNav;

static void NROEmbeddedMineInitNav(id self, SEL cmd) {
    if (!objc_getAssociatedObject(self, &kNROEmbeddedMine)) ((void (*)(id, SEL))gNRORCTMineInitNav)(self, cmd);
}

static void NRORefreshHomePane(UIViewController *host) {
    if (![NSThread isMainThread] || !host.viewIfLoaded.window ||
        host.traitCollection.userInterfaceIdiom != UIUserInterfaceIdiomPhone) return;
    id collection = NROObject0(host, "collectionView");
    if (![collection isKindOfClass:UICollectionView.class]) return;
    UICollectionView *feed = collection;
    UIView *parent = feed.superview;
    if (!parent || ![feed isDescendantOfView:host.viewIfLoaded]) return;
    NROHomePane *pane = objc_getAssociatedObject(host, &kNROHomePane);
    if (pane && (pane.feed != feed || pane.superview != parent)) {
        [pane stopTracking];
        [pane.mine willMoveToParentViewController:nil];
        [pane removeFromSuperview];
        [pane.mine removeFromParentViewController];
        objc_setAssociatedObject(host, &kNROHomePane, nil, OBJC_ASSOCIATION_ASSIGN);
        pane = nil;
    }
    if (pane) { [pane refresh]; return; }
    if (objc_getAssociatedObject(host, &kNROCreatingPane) || feed.layer.mask ||
        CGRectIsNull(NROFirstCards(feed))) return;

    objc_setAssociatedObject(host, &kNROCreatingPane, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    UIViewController *mine = NRONewMineController();
    if (!mine || (NROIsKind(mine, "NMMineTabRCTViewController") && !gNRORCTMineInitNav)) {
        objc_setAssociatedObject(host, &kNROCreatingPane, nil, OBJC_ASSOCIATION_ASSIGN);
        return;
    }
    objc_setAssociatedObject(mine, &kNROEmbeddedMine, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    pane = [[NROHomePane alloc] initWithFrame:feed.frame];
    pane.feed = feed;
    pane.mine = mine;
    pane.clipsToBounds = YES;
    pane.autoresizingMask = feed.autoresizingMask;
    UIView *clip = [[UIView alloc] initWithFrame:pane.bounds];
    clip.clipsToBounds = YES;
    clip.hidden = YES;
    clip.backgroundColor = feed.backgroundColor ?: UIColor.systemBackgroundColor;
    pane.clip = clip;
    [pane addSubview:clip];
    objc_setAssociatedObject(host, &kNROHomePane, pane, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    [host addChildViewController:mine];
    mine.view.frame = clip.bounds;
    [clip addSubview:mine.view];
    [parent insertSubview:pane aboveSubview:feed];
    [mine didMoveToParentViewController:host];
    UIPanGestureRecognizer *pan = [[UIPanGestureRecognizer alloc] initWithTarget:pane action:@selector(panCards:)];
    pan.delegate = pane;
    [feed addGestureRecognizer:pan];
    pane.cardsPan = pan;
    objc_setAssociatedObject(host, &kNROCreatingPane, nil, OBJC_ASSOCIATION_ASSIGN);
    [pane refresh];
    // The React view can mount after UIKit's first layout. Do not run a permanent polling loop.
    __weak UIViewController *weakHost = host;
    const double delays[] = {0.20, 0.80, 2.0, 5.0};
    for (NSUInteger i = 0; i < sizeof(delays) / sizeof(delays[0]); i++) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(delays[i] * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            NRORefreshHomePane(weakHost);
        });
    }
}

static void NRORcmdLayout(UIViewController *self, SEL cmd) {
    ((void (*)(id, SEL))gNRORcmdLayout)(self, cmd);
    NRORefreshHomePane(self);
}

static void NRORcmdReload(UIViewController *self, SEL cmd, id mixed, id root) {
    ((void (*)(id, SEL, id, id))gNRORcmdReload)(self, cmd, mixed, root);
    __weak UIViewController *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{ NRORefreshHomePane(weakSelf); });
}

static void NROInstallHomePaneHooks(void) {
    NROTryHook(&gNRORCTMineInitNav, "NMMineTabRCTViewController", "_initilizeNavigationBar", "", 'v', (IMP)NROEmbeddedMineInitNav);
    NROTryHook(&gNRORcmdLayout, "NMRcmdHomeViewController", "viewWillLayoutSubviews", "", 'v', (IMP)NRORcmdLayout);
    NROTryHook(&gNRORcmdReload, "NMRcmdHomeViewController", "mixedLayoutViewController:rootLayoutComponentDidFinishReloadData:", "@@", 'v', (IMP)NRORcmdReload);
}
