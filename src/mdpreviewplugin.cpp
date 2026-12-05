// mdpreviewplugin.cpp
// notepad-- (ndd) Markdown 预览插件
// 许可：GPL-3.0（与 notepad-- 本体一致，因为使用了其 pluginGl.h 结构定义）
//
// 设计要点：
// 1) 只依赖 Qt5 Core/Gui/Widgets，不依赖 QScintilla，编译最省事。
// 2) 渲染使用 Qt 5.14+ 自带的 QTextDocument::setMarkdown（GFM 方言，支持表格）。
// 3) 打开一个独立预览窗口，监视当前 .md 文件变化，保存后自动刷新。
// 4) 未保存的编辑内容不会被读取（读取的是磁盘文件），需要先 Ctrl+S。

#include <QtWidgets>
#include <QFileSystemWatcher>
#include <functional>
#include "pluginGl.h"

class QsciScintilla; // 仅前向声明，避免引入 QScintilla 头文件

#if defined(Q_OS_WIN)
#define NDD_EXPORT __declspec(dllexport)
#else
#define NDD_EXPORT __attribute__((visibility("default")))
#endif

// ---------------------------------------------------------------- 预览窗口

static const char* kCss = R"CSS(
body { font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif; font-size: 15px; line-height: 1.65; }
h1, h2, h3, h4, h5, h6 { margin: 18px 0 8px; }
h1 { font-size: 1.7em; } h2 { font-size: 1.45em; } h3 { font-size: 1.2em; }
code, pre { font-family: Consolas, "Courier New", monospace; }
pre, table { background: #f6f8fa; }
pre { padding: 10px; white-space: pre-wrap; }
table { border-collapse: collapse; }
th, td { border: 1px solid #d0d7de; padding: 6px 10px; }
blockquote { color: #55606c; border-left: 3px solid #d0d7de; margin-left: 0; padding-left: 12px; }
a { color: #0969da; }
hr { border: 0; border-top: 1px solid #d0d7de; }
)CSS";

class MdPreviewWindow : public QWidget
{
public:
	explicit MdPreviewWindow(QWidget* parent = nullptr)
		: QWidget(parent)
	{
		setWindowTitle(QStringLiteral("Markdown Preview"));
		resize(820, 900);

		QToolBar* bar = new QToolBar(this);
		bar->setIconSize(QSize(16, 16));
		QAction* actReload = bar->addAction(QStringLiteral("刷新"));
		QAction* actOpenHtml = bar->addAction(QStringLiteral("用浏览器打开"));

		m_browser = new QTextBrowser(this);
		m_browser->setOpenExternalLinks(true);

		m_status = new QLabel(this);
		m_status->setContentsMargins(8, 4, 8, 6);
		m_status->setStyleSheet(QStringLiteral("color:#66707a;"));

		QVBoxLayout* lay = new QVBoxLayout(this);
		lay->setContentsMargins(0, 0, 0, 0);
		lay->setSpacing(0);
		lay->addWidget(bar);
		lay->addWidget(m_browser, 1);
		lay->addWidget(m_status);

		connect(actReload, &QAction::triggered, this, [this]() { reload(); });
		connect(actOpenHtml, &QAction::triggered, this, [this]() { exportAndOpen(); });

		m_watcher = new QFileSystemWatcher(this);
		m_debounce = new QTimer(this);
		m_debounce->setSingleShot(true);
		m_debounce->setInterval(400);
		connect(m_debounce, &QTimer::timeout, this, [this]() { reload(); });
		connect(m_watcher, &QFileSystemWatcher::fileChanged, this,
				[this](const QString&) { m_debounce->start(); });

		m_status->setText(QStringLiteral("等待打开 Markdown 文件…"));
	}

	void setFilePath(const QString& path)
	{
		if (path.isEmpty())
		{
			m_path.clear();
			m_status->setText(QStringLiteral("当前没有打开的文件"));
			return;
		}
		if (m_path != path)
		{
			m_path = path;
			// 文件名变化时重建监视
			if (!m_watcher->files().isEmpty())
			{
				m_watcher->removePaths(m_watcher->files());
			}
			setWindowTitle(QStringLiteral("Markdown Preview - ") + QFileInfo(path).fileName());
			reload();
		}
		else
		{
			reload();
		}
	}

	void reload()
	{
		if (m_path.isEmpty())
		{
			m_status->setText(QStringLiteral("当前没有打开的文件"));
			return;
		}

		QFile f(m_path);
		if (!f.exists())
		{
			m_status->setText(QStringLiteral("文件不存在：") + m_path);
			return;
		}
		if (!f.open(QIODevice::ReadOnly))
		{
			m_status->setText(QStringLiteral("读取失败：") + f.errorString());
			return;
		}

		QTextStream ts(&f);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
		ts.setCodec("UTF-8");
#endif
		const QString text = ts.readAll();
		f.close();

		QTextDocument* doc = m_browser->document();
		doc->setDefaultStyleSheet(QString::fromLatin1(kCss));

#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
		QTextDocument::MarkdownFeatures features = QTextDocument::MarkdownDialectGitHub;
		doc->setMarkdown(text, features);
		m_status->setText(QStringLiteral("已渲染 · %1 字符 · Qt Markdown 引擎")
							  .arg(text.size()));
#else
		doc->setPlainText(text);
		m_status->setText(QStringLiteral("Qt 版本低于 5.14，仅显示纯文本"));
#endif
		// 让相对路径图片/链接能解析
		doc->setBaseUrl(QUrl::fromLocalFile(QFileInfo(m_path).absolutePath() + QLatin1Char('/')));

		// 保存后文件可能被替换，重新挂监视
		if (!m_watcher->files().contains(m_path))
		{
			m_watcher->addPath(m_path);
		}
	}

private:
	void exportAndOpen()
	{
		if (m_path.isEmpty())
		{
			return;
		}
		QString html = m_browser->document()->toHtml();
		QString out = QDir::tempPath() + QLatin1String("/ndd-md-preview.html");
		QFile f(out);
		if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
		{
			f.write(html.toUtf8());
			f.close();
			QDesktopServices::openUrl(QUrl::fromLocalFile(out));
		}
	}

	QTextBrowser*        m_browser = nullptr;
	QLabel*              m_status = nullptr;
	QFileSystemWatcher*  m_watcher = nullptr;
	QTimer*              m_debounce = nullptr;
	QString              m_path;
};

// ---------------------------------------------------------------- 插件入口

static NDD_PROC_DATA              s_procData;
static QWidget*                   s_pMainNotepad = nullptr;
static QPointer<MdPreviewWindow>  s_preview;
static std::function<QsciScintilla*()> s_getCurEdit;

#ifdef __cplusplus
extern "C" {
#endif

NDD_EXPORT bool NDD_PROC_IDENTIFY(NDD_PROC_DATA* pProcData);
NDD_EXPORT int  NDD_PROC_MAIN(QWidget* pNotepad, const QString& strFileName,
							  std::function<QsciScintilla*()> getCurEdit,
							  std::function<bool(int, void*)> pluginCallBack,
							  NDD_PROC_DATA* pProcData);

#ifdef __cplusplus
}
#endif

bool NDD_PROC_IDENTIFY(NDD_PROC_DATA* pProcData)
{
	if (pProcData == nullptr)
	{
		return false;
	}
	pProcData->m_strPlugName = QStringLiteral("Markdown Preview");
	pProcData->m_strComment  = QStringLiteral("Markdown 预览窗（GFM 渲染、保存后自动刷新）");
	pProcData->m_version     = QStringLiteral("v1.0");
	pProcData->m_auther      = QStringLiteral("Loomy");
	pProcData->m_menuType    = 0; // 只加一个菜单项

	return true;
}

int NDD_PROC_MAIN(QWidget* pNotepad, const QString& strFileName,
				  std::function<QsciScintilla*()> getCurEdit,
				  std::function<bool(int, void*)> pluginCallBack,
				  NDD_PROC_DATA* pProcData)
{
	Q_UNUSED(strFileName)
	Q_UNUSED(pluginCallBack)

	QString currentFile;
	if (pProcData != nullptr)
	{
		s_procData = *pProcData;
		currentFile = pProcData->m_strFilePath;
	}

	s_pMainNotepad = pNotepad;
	s_getCurEdit = getCurEdit;

	if (s_preview.isNull())
	{
		s_preview = new MdPreviewWindow(pNotepad);
		s_preview->setWindowFlag(Qt::Window, true);
	}

	s_preview->setFilePath(currentFile);
	s_preview->show();
	s_preview->raise();
	s_preview->activateWindow();

	return 0;
}

#if defined(Q_OS_WIN)
BOOL WINAPI DllMain(HINSTANCE hInst, DWORD fdwReason, LPVOID lpvReserved)
{
	Q_UNUSED(hInst)
	Q_UNUSED(lpvReserved)
	if (fdwReason == DLL_PROCESS_DETACH)
	{
		// 宿主退出时清理
		if (!s_preview.isNull())
		{
			delete s_preview.data();
		}
	}
	return TRUE;
}
#else
void onDllUnload(void)
{
	if (!s_preview.isNull())
	{
		delete s_preview.data();
	}
}
#endif