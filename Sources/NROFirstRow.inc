// Clip only the native recommendation feed. Do not mount or move any views/controllers.
static char kNROFirstRowMask, kNROFirstRowApplying;

static CGRect NROFirstCards(UICollectionView *feed) {
    CGFloat width = feed.bounds.size.width;
    if (!isfinite(width) || width < 240 || feed.numberOfSections < 1) return CGRectNull;
    CGRect search = CGRectMake(0, 0, width, 440);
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
    return !CGRectIsNull(row) && CGRectGetWidth(row) >= width * 0.50 ? row : CGRectNull;
}

static char kNROFirstRowHidden;

static BOOL NROIsBelowFirstRow(UIView *view, UICollectionView *feed, CGFloat bottom) {
    return view.superview == feed && [view isKindOfClass:UICollectionReusableView.class] &&
        CGRectGetMinY(view.frame) >= bottom - 0.5;
}

static void NROUpdateBelowFirstRow(UICollectionView *feed, CGFloat bottom) {
    NSHashTable<UIView *> *hidden = objc_getAssociatedObject(feed, &kNROFirstRowHidden);
    for (UIView *view in hidden.allObjects) {
        if (NROIsBelowFirstRow(view, feed, bottom)) continue;
        if (!view.superview || view.superview == feed) view.hidden = NO;
        [hidden removeObject:view];
    }
    if (!isfinite(bottom)) return;
    for (UIView *view in feed.subviews) {
        if (view.hidden || !NROIsBelowFirstRow(view, feed, bottom)) continue;
        if (!hidden) {
            hidden = [NSHashTable weakObjectsHashTable];
            objc_setAssociatedObject(feed, &kNROFirstRowHidden, hidden, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
        [hidden addObject:view];
        view.hidden = YES;
    }
}

static void NROClearFirstRow(UICollectionView *feed, CALayer *mask) {
    NROUpdateBelowFirstRow(feed, INFINITY);
    if (mask && feed.layer.mask == mask) feed.layer.mask = nil;
    objc_setAssociatedObject(feed, &kNROFirstRowMask, nil, OBJC_ASSOCIATION_ASSIGN);
    NROSetPanLocked(feed, NO);
}

static void NROApplyFirstRow(UICollectionView *feed) {
    CALayer *mask = objc_getAssociatedObject(feed, &kNROFirstRowMask);
    if (feed.layer.mask && feed.layer.mask != mask) {
        NROClearFirstRow(feed, mask);
        return;
    }
    if (feed.isDragging || feed.isDecelerating) return;
    CGRect bounds = feed.bounds;
    CGFloat top = -feed.adjustedContentInset.top;
    if (!isfinite(top) || fabs(top) > 145 || !isfinite(bounds.size.height) ||
        feed.contentSize.width > bounds.size.width + 4) {
        NROClearFirstRow(feed, mask);
        return;
    }
    CGRect row = NROFirstCards(feed);
    CGFloat bottom = CGRectIsNull(row) ? 0 : ceil(CGRectGetMaxY(row));
    CGFloat height = bottom - top;
    if (bottom < 112 || bottom > bounds.size.height * 0.65 || !isfinite(height) || height <= 0) {
        NROClearFirstRow(feed, mask);
        return;
    }

    if (!mask) {
        mask = [CALayer layer];
        mask.backgroundColor = UIColor.blackColor.CGColor;
        objc_setAssociatedObject(feed, &kNROFirstRowMask, mask, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    // The horizontal carousel remains the native child scroll view; only lock the outer vertical feed.
    NROSetPanLocked(feed, YES);
    CGPoint offset = feed.contentOffset;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    if (isfinite(offset.x) && isfinite(offset.y) && fabs(offset.y - top) > 0.5) {
        [feed setContentOffset:CGPointMake(offset.x, top) animated:NO];
    }
    NROUpdateBelowFirstRow(feed, bottom);
    bounds = feed.bounds;
    CGRect frame = CGRectMake(CGRectGetMinX(bounds), CGRectGetMinY(bounds), bounds.size.width, MIN(bounds.size.height, height));
    if (!CGRectEqualToRect(mask.frame, frame)) mask.frame = frame;
    if (!feed.layer.mask) feed.layer.mask = mask;
    [CATransaction commit];
}

static void NRORefreshFirstRow(UIViewController *host) {
    if (![NSThread isMainThread]) return;
    UIView *root = host.viewIfLoaded;
    if (!root.window || host.traitCollection.userInterfaceIdiom != UIUserInterfaceIdiomPhone) return;
    if (!NROCheckMethod(object_getClass(host), sel_registerName("collectionView"), '@', "")) return;
    id collection = NROObject0(host, "collectionView");
    if (![collection isKindOfClass:UICollectionView.class]) return;
    UICollectionView *feed = collection;
    if (![feed isDescendantOfView:root] || objc_getAssociatedObject(feed, &kNROFirstRowApplying)) return;
    objc_setAssociatedObject(feed, &kNROFirstRowApplying, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    NROApplyFirstRow(feed);
    objc_setAssociatedObject(feed, &kNROFirstRowApplying, nil, OBJC_ASSOCIATION_ASSIGN);
}

static IMP gNROFirstRowLayout, gNROFirstRowReload;

static void NROFirstRowLayout(UIViewController *self, SEL cmd) {
    ((void (*)(id, SEL))gNROFirstRowLayout)(self, cmd);
    NRORefreshFirstRow(self);
}

static void NROFirstRowReload(UIViewController *self, SEL cmd, id mixed, id root) {
    ((void (*)(id, SEL, id, id))gNROFirstRowReload)(self, cmd, mixed, root);
    __weak UIViewController *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{ NRORefreshFirstRow(weakSelf); });
}

static void NROInstallFirstRowHooks(void) {
    const char *cls = "NMRcmdHomeViewController";
    NROTryHook(&gNROFirstRowLayout, cls, "viewWillLayoutSubviews", "", 'v', (IMP)NROFirstRowLayout);
    NROTryHook(&gNROFirstRowReload, cls, "mixedLayoutViewController:rootLayoutComponentDidFinishReloadData:", "@@", 'v', (IMP)NROFirstRowReload);
}
