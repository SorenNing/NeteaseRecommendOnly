#!/usr/bin/env python3
from pathlib import Path
import plistlib
import re

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'Sources/NeteaseRecommendOnly.m').read_text()
modules = ('NROPlayer.inc', 'NROFirstRow.inc', 'NROTopPromo.inc', 'NROSettings.inc')
assert not (ROOT / 'Sources/NROHomePane.inc').exists()
for name in modules:
    include = f'#include "{name}"'
    assert source.count(include) == 1, name
    source = source.replace(include, (ROOT / 'Sources' / name).read_text())
control = (ROOT / 'control').read_text()
filter_plist = plistlib.loads((ROOT / 'Resources/NeteaseRecommendOnly.plist').read_bytes())
workflow = (ROOT / '.github/workflows/build.yml').read_text()
build_script = (ROOT / 'tools/build.py').read_text()

assert 'Package: com.ning.neteaserecommendonly\n' in control
assert 'Author: Ning\n' in control and 'Maintainer: Ning\n' in control
assert filter_plist == {'Filter': {'Bundles': ['com.netease.cloudmusic']}}
assert 'workflow_dispatch:' in workflow
assert not re.search(r'^\s*(push|pull_request):', workflow, re.M)
assert "kNRORecommendKey = @\"rcmd\"" in source
assert 'NMCombineHomeViewController' in source
assert 'homeTabbarDidFinishItemLayout:' in source
assert 'scrollableTabView' in source and 'itemViews' in source
assert 'NROObject0(item, "key")' in source
assert 'scrollToTabWithTabCode:animated:' in source
assert 'scrollableViewController' in source and 'containerScrollView' in source
assert 'NROTabStripScrollView' in source and 'refreshScrollIndicatorFrameAnimated:' in source
assert 'searchButtonClicked' not in source
for forbidden in ('NROHomePane', 'NRORefreshHomePane', 'NMMineTab', 'ne_router_instanceBuild:',
                  'addChildViewController:', 'removeFromParentViewController', 'didMoveToParentViewController:',
                  'insertSubview:', 'observeValueForKeyPath:', 'removeFromSuperview'):
    assert forbidden not in source, f'Unexpected view embedding or reparenting: {forbidden}'
first_row = (ROOT / 'Sources' / 'NROFirstRow.inc').read_text()
for forbidden in ('addSubview:', 'addGestureRecognizer:', 'contentInset =', 'setDelegate:', 'dispatch_after('):
    assert forbidden not in first_row, forbidden
assert 'feed.layer.mask != mask' in first_row and 'if (mask && feed.layer.mask == mask)' in first_row
assert 'NROUpdateBelowFirstRow(feed, bottom)' in first_row
assert 'scrollableTabItemList' not in source and 'NMCombineHomeTopTabStorage' not in source
assert 'view.hidden = !keep' in source
assert 'nm_selectedHomeTabCode' in source and 'selectedItemKey' in source
assert 'if (!valid || !onRecommendation' in source
assert '[hidden containsObject:code]' in source
assert 'NROSetPanLocked(pager, NO)' in source and 'NRORestoreTab' in source
assert 'scrollEnabled = NO' not in source and 'contentSize =' not in source
assert source.index('if (!valid || !onRecommendation') < source.index('view.hidden = !keep')
assert "if (![bundleID isEqualToString:kNROTargetBundle]) return;" in source
assert "choices=('roothide', 'rootless', 'both')" in build_script
assert "'arm64e'" in build_script and "'arm64'" in build_script
for framework in ('Foundation', 'UIKit', 'CoreGraphics', 'QuartzCore'):
    assert f"'-framework', '{framework}'" in build_script, f'Missing framework: {framework}'
assert 'NROUpdate(self, bar, NO);' in source
assert 'performWithoutAnimation:' in source and 'kNROApplying' in source
assert source.index('if (!settled)') < source.index('NRORestoreTab(view);')
assert 'Version: 0.1.2\n' in control and "VERSION = '0.1.2'" in build_script
for fn in set(re.findall(r'\b(NRO[A-Z][a-z]\w*)\(', source)):
    assert re.match(r'^(?:__attribute__\(\(constructor\)\) )?static ', source[:source.index(fn+'(')].split('\n')[-1]), fn
for required in ('NROFirstCards', 'NROInstallFirstRowHooks',
                 'NROHasHomeSettings', 'orpheus://nm/account/settings',
                 'NMArkHomeSecFloorView', 'refreshGRActivityIfNeeded',
                 'NMTabBarPlayingMediaFloatingView', 'overlayViewForBar:', '0.80, dx'):
    assert required in source, required
assert 'setBlocks:' not in source  # do not mutate shared response models
assert 'bar.transform =' not in source and 'bar.bounds =' not in source
print('SOURCE_GUARDS_OK; no binary build or runtime test performed')
