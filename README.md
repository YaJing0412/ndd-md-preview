# mdpreview —— notepad--（ndd）Markdown 预览插件

给 notepad-- 加一个「Markdown 预览窗」的插件。只依赖 **Qt5 Core/Gui/Widgets**，不需要 QScintilla，也不需要额外装 Markdown 解析库。

## 它做什么

- 在 notepad-- 的「插件」菜单里加一项 `Markdown Preview`
- 打开一个独立预览窗，显示当前 `.md` 文件的渲染结果
- 切换标签页时自动跟随，保存后约 0.4 秒自动刷新
- 工具栏两个按钮：`刷新`、`用浏览器打开`
- 渲染使用 Qt 5.14+ 自带的 `QTextDocument::setMarkdown`，走 GitHub 方言（GFM），支持标题、列表、任务列表、表格、代码块、引用、链接、图片、分隔线

## 它不做什么（重要）

- **读的是磁盘文件**：编辑器里还没按 `Ctrl+S` 的内容不会出现在预览里，请先保存
- 不支持 Mermaid 图、LaTeX 公式（Qt 内置渲染引擎的边界）
- 它是独立预览窗，不是嵌在主窗口里的面板

## 实测已跑通

- 构建：GitHub Actions（windows-2022 + Qt 5.15.2 msvc2019_64 + MSVC 2022）实际编译通过
- 产物：`bin/mdpreview.dll`，x64（machine=0x8664），导入仅 Qt5Core/Gui/Widgets
- 加载：notepad-- v3.9.3 启动后自动扫描 `plugin` 目录并识别，菜单出现 `Markdown Preview`
- 渲染：表格、任务列表、代码块、引用、中文全部正常
- 路径：从宿主标签页 `tabToolTip` 取当前文件（宿主的 `m_strFilePath` 是插件 DLL 自身路径，不能用）
- 编码：MSVC 需 `/utf-8`，否则界面中文字面量乱码

### v3.9.3 的一个实测行为（与源码不同）

宿主的加载流程里，**在加载插件阶段就会回调一次 `NDD_PROC_MAIN`**，并且传入的 `pProcData` 非空、`m_strFilePath` 是插件 DLL 路径。因此插件必须区分：

- `pProcData == nullptr` → 用户点击菜单项，打开预览窗
- `pProcData != nullptr` → 加载阶段，只登记、不弹窗

本插件已按此处理。

## 在线编译（不装本地开发套件）

工程里已带 `.github/workflows/build.yml`：在 GitHub 的 Windows 构建机上装 Qt 5.15.2、qmake、nmake，产出 `mdpreview.dll` 作为 artifact。

仓库已建好：https://github.com/YaJing0412/ndd-md-preview （public，Actions 免费）。

改完代码后：

```bash
gh workflow run build.yml
gh run watch
gh run download -n mdpreview-x64
```

## 安装

1. 把 `mdpreview.dll` 复制到 `C:\Program Files\notepad--\plugin\`（需要管理员权限）
2. 完全退出 notepad-- 再重新打开
3. 打开一个 `.md` 文件，点「插件」→「Markdown Preview」

也可以双击 `install.bat`（会自动提权复制并提示重启）。

## 隐藏开关（可选）

设置环境变量 `MD_PREVIEW_AUTOSHOW=1` 后，notepad-- 启动并打开 Markdown 文件时会自动弹出预览窗，适合「打开即预览」的习惯。默认关闭。

## 排错

| 现象 | 排查 |
|---|---|
| 菜单里没有 `Markdown Preview` | dll 是否为 x64；是否放进了 `plugin` 目录；是否重启了 ndd |
| 窗口打开但空白 | 当前文件路径为空（没打开文件），或文件不是 UTF-8 编码 |
| 提示"文件不存在" | 预览的是未保存的新建文档，先另存为 `.md` |
| 中文乱码 | 文件不是 UTF-8；本插件按 UTF-8 读取，GBK 文件请先转码 |
| 界面文字乱码 | 构建时缺 `/utf-8`（本工程 `.pro` 已配置） |

## 卸载

删掉 `plugin\mdpreview.dll`，重启 notepad-- 即可。

## 许可

GPL-3.0。`src/pluginGl.h` 来自 notepad-- 官方源码（GPL-3.0），插件使用其结构定义，故整体沿用 GPL-3.0。