---
AIGC:
  Label: "1"
  ContentProducer: 001191340100MA8QP9WJ5400000
  ProduceID: 68c821ed-45da-48f7-b62b-cdf2973e378f:8302731e-84f2-42d1-bd5c-57e7f07185d1
  ReservedCode1: ""
  ContentPropagator: 001191340100MA8QP9WJ5400000
  PropagateID: 68c821ed-45da-48f7-b62b-cdf2973e378f:8302731e-84f2-42d1-bd5c-57e7f07185d1
  ReservedCode2: ""
---
# mdpreview —— notepad--（ndd）Markdown 预览插件

给 notepad-- 加一个「Markdown 预览窗」的插件。只依赖 **Qt5 Core/Gui/Widgets**，不需要 QScintilla，也不需要额外装 Markdown 解析库。

## 它做什么

- 在 notepad-- 的插件菜单里加一项 `Markdown Preview`
- 打开一个独立预览窗，显示当前 `.md` 文件的渲染结果
- 自动跟随文件变化（保存后约 0.4 秒刷新）
- 工具栏两个按钮：`刷新`、`用浏览器打开`
- 渲染使用 Qt 5.14+ 自带的 `QTextDocument::setMarkdown`，走 GitHub 方言（GFM），支持标题、列表、任务列表、表格、代码块、引用、链接、图片、分隔线

## 它不做什么（重要）

- **读的是磁盘文件**：编辑器里还没按 `Ctrl+S` 的内容不会出现在预览里，请先保存
- 不支持 Mermaid 图、LaTeX 公式（Qt 内置引擎的边界，要支持得换渲染内核）
- 预览窗是独立窗口，不是嵌在 ndd 主窗口里的停靠面板
- 相对路径图片能显示，网络图片取决于 Qt 是否放行

## 编译

要求与 notepad-- 自带运行时对齐，避免 ABI 不匹配：

| 项 | 值 |
|---|---|
| Qt | 5.15.2（MSVC 2019 64-bit） |
| 编译器 | MSVC 2019 x64 |
| 产物 | `bin/mdpreview.dll`（x64） |

步骤（在「x64 Native Tools Command Prompt for VS 2019」里）：

```bat
cd /d "路径\ndd-md-preview"
qmake mdpreview.pro
nmake
```

产物在 `bin\mdpreview.dll`。

> 用 MinGW 也能编，但必须同样是 **x64**，且 Qt 版本尽量贴近 5.15.x；混用 32 位 DLL 会静默加载失败。

## 在线编译（不装本地开发套件）

工程里已带 `.github/workflows/build.yml`：在 GitHub 的 Windows 构建机上装 Qt 5.15.2、qmake、nmake，产出 `mdpreview.dll` 作为 artifact。

1. 在 GitHub 建一个 **public** 仓库（Actions 对公开仓库免费）
2. 把本目录全部文件上传（含 `.github/workflows/build.yml`）
3. 打开仓库 `Actions` → `build-mdpreview` → `Run workflow`
4. 构建约 5~10 分钟（首次要下载 Qt，之后走缓存）
5. 在该次运行页面底部下载 `mdpreview-x64` 压缩包，里面就是 `mdpreview.dll`

也可用 `gh` 一条命令跑：

```bat
gh workflow run build.yml
gh run watch
gh run download -n mdpreview-x64
```

## 本地编译（可选）

若以后想在本机编，见下。

## 安装

1. 把 `mdpreview.dll` 复制到 `C:\Program Files\notepad--\plugin\`（需要管理员权限）
2. 完全退出 notepad-- 再启动
3. 打开一个 `.md` 文件，从插件菜单点 `Markdown Preview`

## 排错

| 现象 | 排查 |
|---|---|
| 菜单里没有 `Markdown Preview` | dll 是否为 x64；是否放进了 `plugin` 目录；是否重启了 ndd |
| 窗口打开但空白 | 当前文件路径为空（没打开文件），或文件不是 UTF-8 编码 |
| 提示"文件不存在" | 预览的是未保存的新建文档，先另存为 `.md` |
| 中文乱码 | 文件不是 UTF-8；本插件按 UTF-8 读取，GBK 文件请先转码 |

## 卸载

删掉 `plugin\mdpreview.dll`，重启 notepad-- 即可。

## 许可

GPL-3.0。`src/pluginGl.h` 来自 notepad-- 官方源码（GPL-3.0），插件使用其结构定义，故整体沿用 GPL-3.0。

## 说明

本工程按 notepad-- 官方 `src/plugin/helloworld` 示例的插件 ABI 编写（`NDD_PROC_IDENTIFY` / `NDD_PROC_MAIN`）。编写环境里没有 Qt 开发套件与 MSVC，**代码未在本机编译验证**，首次编译若报错，把错误贴给我，我按行改。