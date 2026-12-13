#!/usr/bin/env python3
from pathlib import Path
import plistlib
import re

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'Sources/NeteaseRecommendOnly.m').read_text()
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
assert 'removeFromSuperview' not in source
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
for framework in ('Foundation', 'UIKit', 'CoreGraphics'):
    assert f"'-framework', '{framework}'" in build_script, f'Missing framework: {framework}'
print('SOURCE_GUARDS_OK; no binary build or runtime test performed')
