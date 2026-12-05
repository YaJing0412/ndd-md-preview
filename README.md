# mdpreview —— notepad--（ndd）Markdown 内嵌预览插件

给 notepad-- 加一个「打开 md 即预览」的插件。只依赖 **Qt5 Core/Gui/Widgets**，不需要 QScintilla，也不需要额外装 Markdown 解析库。

## 它做什么

- **打开 `.md` 文件时，直接在编辑器所在区域原地显示渲染结果**，不弹独立窗口
- 预览层顶部工具栏：`刷新`、`用浏览器打开`、`编辑模式`
- 点 `编辑模式` 立即还原成编辑器（源码视图），按钮就在同一工具栏上
- 切换标签页时预览自动跟随当前 md 文件
- 保存文件后约 0.5 秒自动刷新
- 每个文件各自记住「预览 / 编辑」模式：切走再切回来不会被强行弹回预览
- 渲染走 GitHub 方言（GFM）：标题、列表、任务列表、表格、代码块、引用、链接、图片、分隔线

## 它不做什么（重要）

- **读的是磁盘文件**：编辑器里还没按 `Ctrl+S` 的内容不会出现在预览里，请先保存
- 不支持 Mermaid 图、LaTeX 公式（Qt 内置 Markdown 渲染引擎的能力边界）
- 覆盖层是「盖在编辑器上方」的实现，不改宿主布局；跟随编辑器 resize/move 同步

## 怎么用

1. 打开任意 `.md` 文件 —— 默认就看到预览
2. 想改内容：点工具栏 `编辑模式` 切回编辑器
3. 改完 `Ctrl+S` 保存，再点菜单 `插件 → Markdown 预览` 回到预览

## 在线编译（不装本地开发套件）

工程里已带 `.github/workflows/build.yml`：GitHub Actions 的 Windows 构建机装 Qt 5.15.2、qmake、nmake，产出 `mdpreview.dll` 作为 artifact。

- 仓库：https://github.com/YaJing0412/ndd-md-preview （public，Actions 免费）
- 改完代码推上去，`gh workflow run build.yml` 即可重新构建

## 实测结论

**实测已跑通**：仓库 https://github.com/YaJing0412/ndd-md-preview ，Actions 构建产物 `bin/mdpreview.dll`（50KB，x64）已校验并装入 `C:\Program Files\notepad--\plugin\`。

- 打开 md → 自动原地预览（日志 `poll: new md file ...`）✅
- 工具栏 `编辑模式` → 切回编辑器（日志 `overlay: switch to edit mode`）✅
- 切换标签页 → 预览跟随新文件 ✅
- 表格、列表、代码块、引用、中文渲染正常（见 `preview-screenshot.png`）

## 排错

| 现象 | 排查 |
|---|---|
| 打开 md 没自动预览 | dll 是否为 x64；是否放进了 `plugin` 目录；是否重启了 ndd |
| 预览空白 | 当前文件是否 .md；文件是否为 UTF-8 |
| 中文乱码 | 文件不是 UTF-8；本插件按 UTF-8 读取，GBK 文件请先转码 |
| 想强制回到预览 | 菜单 `插件 → Markdown 预览` |

## 卸载

删掉 `plugin\mdpreview.dll`，重启 notepad-- 即可。

## 许可

GPL-3.0。`src/pluginGl.h` 来自 notepad-- 官方源码（GPL-3.0），插件使用其结构定义，故整体沿用 GPL-3.0。

## 说明

本工程按 notepad-- 官方 `src/plugin/helloworld` 示例的插件 ABI 编写（`NDD_PROC_IDENTIFY` / `NDD_PROC_MAIN`）。代码已在 GitHub Actions（windows-2022 + Qt 5.15.2 msvc2019_64 + MSVC 2022）实际编译通过；产物校验为 x64（machine=0x8664），导入表仅 Qt5Core/Gui/Widgets，导出符号 `NDD_PROC_IDENTIFY` / `NDD_PROC_MAIN` 齐全。