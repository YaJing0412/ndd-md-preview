# 更新日志

本项目遵循 [语义化版本](https://semver.org/lang/zh-CN/)，格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/)。

每个版本的 `mdpreview.dll` 都在 [Releases](https://github.com/YaJing0412/ndd-md-preview/releases) 提供下载；
未发布版本的构建产物在 Actions 的 `mdpreview-x64` artifact 里。

---

## [v3.0.0] —— 2026-12-05

从「弹窗预览」重构为「就地三模式预览」，渲染换成 GitHub 同源方案。

### 新增
- **分屏模式**：预览占编辑区右半边，左半边继续编辑；工具栏 `分屏` / `整页` 一键切换
- **编辑态浮出按钮**：切到编辑模式后，编辑器右上角浮出 `预览` / `分屏` 小按钮，随时切回
- **每个文件独立记住模式**：设为编辑的文件，切走再切回来仍是编辑，不会被强行弹回预览
- **md4c 渲染**：引入 [md4c](https://github.com/mity/md4c)（MIT，GitHub 方言，与 GitHub 同源实现）生成 HTML，替代 Qt 自带 Markdown 导入器
- **GitHub 风格样式**：取自 [github-markdown-css](https://github.com/sindresorhus/github-markdown-css)，h1/h2 下边框、表格 `#d1d9e0` 边框与 `#f6f8fa` 表头、代码块灰底、行内代码 `#eff1f3` 底色、链接 `#0969da`
- **Mermaid 提示**：mermaid 代码块上方标明「当前仅显示源码」，状态栏同步提示

### 修复
- 编辑模式下**无法切回预览**（轮询每 500ms 把预览又藏回去）；菜单 `插件 → Markdown 预览` 改为强制预览
- 宿主为深色主题时预览文字**发灰、发褐**（`QTextBrowser` 继承了浅色文字与半透明底色），改为显式覆盖调色板
- 标题被渲染成**宋体**（Qt 富文本不继承 `font-family`），改用 `QTextDocument::setDefaultFont`
- **行内代码没有底色**、**引用块没有竖线**（Qt 富文本不支持块级 `border`），改用内联样式与单格表格
- 打开新文件时**没有回到顶部**（保留上一次的滚动位置）
- 界面中文乱码（MSVC 按 GBK 解释 UTF-8 源文件）

### 变更
- 插件显示名统一为 `Markdown Preview`
- 状态栏显示字符数、Mermaid 提示和当前文件路径

---

## [v2.0.0] —— 2026-12-05

### 新增
- **原地预览**：打开 md 时在编辑器区域内覆盖显示渲染结果，不再是独立窗口
- 预览层顶部工具栏：`刷新`、`用浏览器打开`、`编辑模式`
- `MD_PREVIEW_AUTOSHOW=1` 环境变量（自动化测试 / 打开即预览）

### 修复
- 预览把**插件自己的 DLL** 当 Markdown 读了（宿主 `m_strFilePath` 传的是 DLL 路径，不是当前文件），改为从标签页 `tabToolTip` 取路径
- 启动时预览窗被自动弹出（宿主在加载阶段就回调 `NDD_PROC_MAIN`，用 `pProcData` 是否为空区分加载与点击）
- 界面中文乱码（`.pro` 加 `/utf-8`）

---

## [v1.0.0] —— 2026-12-05

首个可用版本，验证插件 ABI 与在线编译链路。

### 新增
- notepad-- 插件骨架（`NDD_PROC_IDENTIFY` / `NDD_PROC_MAIN`，只依赖 Qt5 Core/Gui/Widgets）
- 独立的 Markdown 预览窗口，`QFileSystemWatcher` 监听文件，保存后自动刷新
- GitHub Actions 在线编译（Windows + Qt 5.15.2 MSVC2019 x64），无需本地开发套件
- `install.bat` 一键提权安装到 `C:\Program Files\notepad--\plugin\`

---

## 版本对照

| 版本 | 形态 | 渲染 | 特点 |
|---|---|---|---|
| v1.0.0 | 独立窗口 | Qt `setMarkdown` | 能看，但要另开窗口 |
| v2.0.0 | 原地覆盖 | Qt `setMarkdown` | 不弹窗，可切回编辑 |
| v3.0.0 | 原地 + 分屏 | md4c + github-markdown-css | 三模式、GitHub 排版、模式按文件记忆 |