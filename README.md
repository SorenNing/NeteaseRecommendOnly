# NeteaseRecommendOnly

网易云音乐独立插件：在首页顶部只保留「推荐」，保留原生搜索入口；不修改网易云安装包、服务器返回数据或其他页面。

## 行为范围

- 只过滤 `com.netease.cloudmusic` 进程。
- 用原生标签键 `rcmd` 识别「推荐」，不依赖标题文本或标签顺序；服务端新增的其他标签也不会被误留。
- 保留原始标签模型、数组、页面映射和推荐内容；仅在原生布局完成后隐藏其余顶部标签，并将推荐项移到首个标签位置。
- 先检查内容页和顶部选中项是否都是「推荐」。如果启动时停在其他已识别栏目，调用原生方法尝试切回；只有确认成功后才隐藏其他分类、拦截这些分类的切换、关闭首页容器的横向翻页手势。加载未就绪或切换失败时保留原生操作。
- 搜索按钮和搜索处理不做 Hook；底部播放条、底部导航、左上菜单及推荐流不改动。
- 若目标类、方法签名或 `rcmd` 标签无法验证，插件不做 UI 修改，优先避免闪退。

## 当前验证边界

静态分析的设备样本：网易云音乐 `com.netease.cloudmusic`，安装包 `CFBundleVersion=7886`，主程序为 arm64 Mach-O。顶部首页标签由 `NMCombineHomeViewController` / `NMHomeTabbarView` 管理，推荐键为 `rcmd`，搜索由独立入口处理。静态观察不等于真机验证；仍需实际安装后确认标签位置、搜索、纵向推荐流和无横向切页均正常。

## 构建

仓库内的 GitHub Actions 仅支持手动 `workflow_dispatch`，默认同时生成 RootHide arm64e 与 rootless arm64 包。推送代码不会自动构建。

```sh
python3 tests/check_source.py
python3 tools/build.py --targets both
```

最低 iOS 15。安装、注入和真机验证需用户单独执行；本仓库的源码提交不代表构建、安装或发布许可。
