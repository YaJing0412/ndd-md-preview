# mdpreview —— notepad--（ndd）Markdown 预览插件

**当前版本：v3.0.0** ｜ [下载 DLL](https://github.com/YaJing0412/ndd-md-preview/releases/latest) ｜ [更新日志](CHANGELOG.md)

打开 `.md` 文件就地显示渲染结果，支持**整页预览 / 左右分屏 / 切回编辑**三种模式，排版对齐 GitHub。

- 只依赖 **Qt5 Core/Gui/Widgets**，不需要 QScintilla，不需要额外 Python/Node 运行时
- Markdown 转 HTML 用 **[md4c](https://github.com/mity/md4c)**（MIT，GitHub 方言，与 GitHub 同源实现）
- 样式取自 **[sindresorhus/github-markdown-css](https://github.com/sindresorhus/github-markdown-css)**（GitHub 网页实际使用的那套配色与字号）

## 下载与安装

1. 打开 [Releases](https://github.com/YaJing0412/ndd-md-preview/releases/latest)，下载 `mdpreview-v3.0.0-x64.dll`
2. 改名为 `mdpreview.dll`，复制到 `C:\Program Files\notepad--\plugin\`（需要管理员权限）
3. 重启 notepad--

或者把 DLL 放进本仓库的 `bin/` 目录，双击 `install.bat`（会自动提权复制并提示重启）。

> 要求 notepad-- 为 64 位插件版（v3.9.x 实测通过），宿主 Qt 版本 5.15.2。

## 三种模式

| 模式 | 进入方式 | 表现 |
|---|---|---|
| 预览 | 打开 md 文件时默认 | 预览铺满编辑区，顶部工具栏可切模式 |
| 分屏 | 工具栏 `分屏` | 预览占右半边，左半边继续编辑 |
| 编辑 | 工具栏 `编辑模式` | 隐藏预览，编辑器右上角浮出 `预览` `分屏` 两个小按钮 |

- 切回编辑后想回预览：点编辑器右上角浮出的 **`预览`**（或 **`分屏`**），也可以点菜单 `插件 → Markdown 预览`
- **每个文件独立记住模式**：某个文件设成编辑模式，切走再切回来仍然保持编辑，不会被强行弹回预览
- 切换标签页时预览自动跟随当前 md 文件
- 文件保存后约 0.5 秒自动刷新；同一文件刷新时保持阅读位置，切换文件则回到顶部

## 渲染能力

| 支持 | 说明 |
|---|---|
| 标题 / 段落 / 列表 / 嵌套列表 | h1、h2 带 GitHub 那条 1px 下边框 |
| 表格 | 1px `#d1d9e0` 边框、`6px 13px` 内边距、表头 `#f6f8fa` 灰底 |
| 代码块 / 行内代码 | 代码块 `#f6f8fa` 底；行内代码 `#eff1f3` 底 + 等宽字体 |
| 引用块 | 灰底 `#f6f8fa` + 灰字 `#59636e` |
| 任务列表 | `☑` / `☐` |
| 链接 / 图片 | 链接 `#0969da`；相对路径图片按 md 所在目录解析 |
| 删除线 / 脚注 / 提示块 / 自动链接 | GitHub 方言（md4c `MD_DIALECT_GITHUB`） |

## 已知限制

- **不是所见即所得**：预览读的是**磁盘文件**，编辑器里未按 `Ctrl+S` 的内容不会出现在预览里
- **Mermaid 图、LaTeX 公式画不出来**：Qt 富文本引擎不能执行 JavaScript，而 Mermaid 与 KaTeX 都是 JS 渲染器。当前版本会把 mermaid 代码块标成「仅显示源码」，公式显示原文
  - 真要做图形渲染，需要换成 QtWebEngine（同一 Qt 版本要多带约 150MB 运行库），可作为后续分支
- 深色主题下预览区强制白底黑字（GitHub 浅色风格），不跟随宿主主题

## 版本与更新日志

完整历史见 [CHANGELOG.md](CHANGELOG.md)。

| 版本 | 形态 | 渲染 |
|---|---|---|
| v3.0.0 | 原地 + 分屏（当前） | md4c + github-markdown-css |
| v2.0.0 | 原地覆盖，不弹窗 | Qt `setMarkdown` |
| v1.0.0 | 独立预览窗口 | Qt `setMarkdown` |

## 编译（GitHub Actions，无需本地开发套件）

仓库自带 `.github/workflows/build.yml`：Windows 构建机安装 Qt 5.15.2 `win64_msvc2019_64`，`qmake` + `nmake` 产出 `mdpreview.dll`。

- **推 tag 自动发版**：`git push origin v3.0.0`（或 `gh api` 建 tag）会触发构建，并把 DLL 自动挂到同名 Release 上
- 手动构建：`gh workflow run build.yml` → `gh run watch` → `gh run download -n mdpreview-x64`

本地构建（可选，需要 Qt 5.15.2 MSVC2019 64 位）：

```bat
qmake mdpreview.pro CONFIG+=release
nmake
```

## 实测记录（notepad-- v3.9.3 / Qt 5.15.2）

宿主行为里有几处**源码与运行不一致**，插件据此做了适配：

1. **加载阶段就会回调 `NDD_PROC_MAIN`**（官方源码只在点击时回调），此时传进来的 `m_strFilePath` 是**插件 DLL 自己的路径**，`getCurEdit` 也可能是空回调
   - 适配：用 `pProcData` 是否为空区分「加载」与「点击」；当前文件路径一律从标签页 `tabToolTip` 取；编辑器控件用 `editTabWidget->currentWidget()`
2. **宿主每个标签页的 page 本身就是 `ScintillaEditView`**
   - 适配：预览层作为编辑器父容器的同级子控件覆盖，跟随编辑器 `resize/move`，不改宿主布局
3. **宿主是深色主题**，`QTextBrowser` 会继承浅色文字 + 半透明底色
   - 适配：显式设置 `QPalette::Base/Text/Window`
4. **Qt 富文本的 CSS 能力有限**：只认元素选择器（不认 class/伪类），不继承 `font-family`，不支持块级 `border`
   - 适配：文档默认字体用 `QTextDocument::setDefaultFont`；行内代码用内联 style；引用块用单格表格模拟灰底
5. **MSVC 默认按 GBK 解释 UTF-8 源文件**，界面中文会乱码
   - 适配：`.pro` 里加 `/utf-8`

验证结果：打开 md 默认预览 ✅、分屏 ✅、`编辑模式`→浮出 `预览/分屏` ✅、点 `预览` 切回 ✅、切标签页跟随 ✅、保存后自动刷新 ✅、表格/代码块/引用/任务列表/中文渲染 ✅

## 卸载

删掉 `plugin\mdpreview.dll`，重启 notepad--。

## 许可

GPL-3.0。`src/pluginGl.h` 来自 notepad-- 官方源码（GPL-3.0）；`src/md4c/` 为 [md4c](https://github.com/mity/md4c)（MIT）原样引入。