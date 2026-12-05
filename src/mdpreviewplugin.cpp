// mdpreviewplugin.cpp
// notepad-- (ndd) Markdown 预览插件
// 许可：GPL-3.0（与 notepad-- 本体一致，因为使用了其 pluginGl.h 结构定义）
//
// 设计要点：
// 1) 只依赖 Qt5 Core/Gui/Widgets，不依赖 QScintilla，编译最省事。
// 2) 渲染使用 Qt 5.14+ 自带的 QTextDocument::setMarkdown（GFM 方言，支持表格）。
// 3) 打开一个独立预览窗口，跟随当前标签页，保存后自动刷新。
// 4) 宿主的 m_strFilePath 字段是"插件 DLL 路径"，不是当前编辑文件，
//    因此当前文件路径一律从主窗口的 QTabWidget 取（tabToolTip 即文件全路径）。
// 5) 兼容两种菜单注册形态：
//    - m_menuType==0：宿主建平铺菜单项，点击时 pProcData==nullptr；
//    - m_menuType==1：宿主建二级菜单并在加载时回调，此时把入口挂到 m_rootMenu。
// 6) 启动/排障日志写入 %TEMP%\mdpreview.log。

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

// ---------------------------------------------------------------- 工具函数

static void logLine(const QString& s)
{
	QFile f(QDir::tempPath() + QLatin1String("/mdpreview.log"));
	if (!f.open(QIODevice::WriteOnly | QIODevice::Append))
	{
		return;
	}
	const QString line = QDateTime::currentDateTime().toString(QLatin1String("[hh:mm:ss.zzz] "))
						 + s + QLatin1Char('\n');
	f.write(line.toUtf8());
}

static bool isMarkdownPath(const QString& path)
{
	if (path.isEmpty())
	{
		return false;
	}
	const QString lower = path.toLower();
	return lower.endsWith(QLatin1String(".md"))
		   || lower.endsWith(QLatin1String(".markdown"))
		   || lower.endsWith(QLatin1String(".mdown"))
		   || lower.endsWith(QLatin1String(".mkd"))
		   || lower.endsWith(QLatin1String(".mdx"));
}

// 从宿主主窗口的标签页取当前编辑的 Markdown 文件全路径。
// ndd 的 tabToolTip 存的就是文件绝对路径（见 ccnotepad.cpp setTabToolTip）。
static QTabWidget* findEditTabs(QWidget* pNotepad)
{
	if (pNotepad == nullptr)
	{
		return nullptr;
	}
	const QList<QTabWidget*> tabs = pNotepad->findChildren<QTabWidget*>();
	if (tabs.isEmpty())
	{
		return nullptr;
	}
	for (QTabWidget* t : tabs)
	{
		if (t->objectName().contains(QLatin1String("editTabWidget"), Qt::CaseInsensitive))
		{
			return t;
		}
	}
	return tabs.first();
}

static QString currentMarkdownPath(QWidget* pNotepad)
{
	QTabWidget* tabs = findEditTabs(pNotepad);
	if (tabs == nullptr)
	{
		return QString();
	}
	const int idx = tabs->currentIndex();
	if (idx < 0)
	{
		return QString();
	}
	const QString tip = tabs->tabToolTip(idx);
	if (isMarkdownPath(tip))
	{
		return tip;
	}
	if (QWidget* page = tabs->currentWidget())
	{
		const QString title = page->windowTitle();
		if (isMarkdownPath(title))
		{
			return title;
		}
	}
	return QString();
}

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

	QString filePath() const { return m_path; }

	void setFilePath(const QString& path)
	{
		if (path.isEmpty())
		{
			m_path.clear();
			m_status->setText(QStringLiteral("当前没有打开 Markdown 文件"));
			return;
		}
		if (m_path != path)
		{
			m_path = path;
			if (!m_watcher->files().isEmpty())
			{
				m_watcher->removePaths(m_watcher->files());
			}
			setWindowTitle(QStringLiteral("Markdown Preview - ") + QFileInfo(path).fileName());
		}
		reload();
	}

	void reload()
	{
		if (m_path.isEmpty())
		{
			m_status->setText(QStringLiteral("当前没有打开 Markdown 文件"));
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
		doc->setMarkdown(text, QTextDocument::MarkdownDialectGitHub);
		m_status->setText(QStringLiteral("已渲染 · %1 字符 · %2")
							  .arg(text.size())
							  .arg(QDir::toNativeSeparators(m_path)));
#else
		doc->setPlainText(text);
		m_status->setText(QStringLiteral("Qt 版本低于 5.14，仅显示纯文本"));
#endif
		// 让相对路径图片/链接能解析
		doc->setBaseUrl(QUrl::fromLocalFile(QFileInfo(m_path).absolutePath() + QLatin1Char('/')));
		m_browser->moveCursor(QTextCursor::Start);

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
		const QString html = m_browser->document()->toHtml();
		const QString out = QDir::tempPath() + QLatin1String("/ndd-md-preview.html");
		QFile f(out);
		if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
		{
			f.write(html.toUtf8());
			f.close();
			QDesktopServices::openUrl(QUrl::fromLocalFile(out));
		}
	}

	QTextBrowser*       m_browser = nullptr;
	QLabel*             m_status = nullptr;
	QFileSystemWatcher* m_watcher = nullptr;
	QTimer*             m_debounce = nullptr;
	QString             m_path;
};

// ---------------------------------------------------------------- 插件入口

static NDD_PROC_DATA              s_procData;
static QWidget*                   s_pMainNotepad = nullptr;
static QPointer<MdPreviewWindow>  s_preview;
static QPointer<QTabWidget>       s_tabs;

static void openPreview()
{
	if (s_pMainNotepad == nullptr)
	{
		logLine(QLatin1String("openPreview: main widget is null"));
		return;
	}
	if (s_preview.isNull())
	{
		s_preview = new MdPreviewWindow(s_pMainNotepad);
		s_preview->setWindowFlag(Qt::Window, true);
	}
	const QString path = currentMarkdownPath(s_pMainNotepad);
	logLine(QLatin1String("openPreview: path=") + path);
	s_preview->setFilePath(path);
	s_preview->show();
	s_preview->raise();
	s_preview->activateWindow();
}

// 主窗口标签页切换时，同步预览内容
static void attachTabWatcher(QWidget* pNotepad)
{
	QTabWidget* tabs = findEditTabs(pNotepad);
	if (tabs == nullptr || s_tabs == tabs)
	{
		return;
	}
	s_tabs = tabs;
	QObject::connect(tabs, &QTabWidget::currentChanged, tabs, [pNotepad](int) {
		if (s_preview.isNull() || !s_preview->isVisible())
		{
			return;
		}
		s_preview->setFilePath(currentMarkdownPath(pNotepad));
	});
	logLine(QLatin1String("attachTabWatcher: tabs=") + tabs->objectName()
			+ QLatin1String(" count=") + QString::number(tabs->count()));
}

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
		logLine(QLatin1String("IDENTIFY: null NDD_PROC_DATA"));
		return false;
	}
	pProcData->m_strPlugName = QStringLiteral("Markdown Preview");
	pProcData->m_strComment  = QStringLiteral("Markdown 预览窗（GFM 渲染、保存后自动刷新）");
	pProcData->m_version     = QStringLiteral("v1.1");
	pProcData->m_auther      = QStringLiteral("Loomy");
	pProcData->m_menuType    = 0; // 0=平铺菜单项

	logLine(QLatin1String("IDENTIFY: name=") + pProcData->m_strPlugName
			+ QLatin1String(" menuType=") + QString::number(pProcData->m_menuType)
			+ QLatin1String(" sizeof=") + QString::number(int(sizeof(NDD_PROC_DATA))));
	return true;
}

int NDD_PROC_MAIN(QWidget* pNotepad, const QString& strFileName,
				  std::function<QsciScintilla*()> getCurEdit,
				  std::function<bool(int, void*)> pluginCallBack,
				  NDD_PROC_DATA* pProcData)
{
	Q_UNUSED(getCurEdit)
	Q_UNUSED(pluginCallBack)

	logLine(QStringLiteral("MAIN: pProcData=%1 strFileName=%2 menuType=%3 filePath=%4 rootMenu=%5")
				.arg(pProcData ? QStringLiteral("non-null") : QStringLiteral("null"))
				.arg(strFileName)
				.arg(pProcData ? pProcData->m_menuType : -1)
				.arg(pProcData ? pProcData->m_strFilePath : QString())
				.arg((pProcData && pProcData->m_rootMenu) ? QStringLiteral("yes") : QStringLiteral("no")));

	if (pNotepad == nullptr)
	{
		logLine(QLatin1String("MAIN: pNotepad is null, abort"));
		return 1;
	}

	s_pMainNotepad = pNotepad;
	attachTabWatcher(pNotepad);

	// 宿主在"加载阶段"回调：pProcData != nullptr。
	// 这通常表示 m_menuType 被识别成 1（二级菜单模式）。
	// 此时把入口挂到 m_rootMenu 上，并且不主动弹窗。
	if (pProcData != nullptr)
	{
		if (pProcData->m_rootMenu != nullptr)
		{
			QMenu* menu = pProcData->m_rootMenu;
			if (menu->actions().isEmpty())
			{
				QAction* act = menu->addAction(QStringLiteral("打开预览"));
				QObject::connect(act, &QAction::triggered, menu, []() { openPreview(); });
				logLine(QLatin1String("MAIN: added entry to root menu"));
			}
		}

		// 隐藏开关：设置环境变量 MD_PREVIEW_AUTOSHOW=1 时，启动后自动弹出预览窗。
		// 用于自动化测试，也给习惯“打开即预览”的人留一个口子。默认关闭。
		if (qEnvironmentVariableIsSet("MD_PREVIEW_AUTOSHOW"))
		{
			logLine(QLatin1String("MAIN: autoshow enabled, schedule open"));
			QTimer::singleShot(2000, pNotepad, []() { openPreview(); });
		}
		return 0;
	}

	// 用户点击菜单项（平铺模式），此时宿主传 nullptr
	openPreview();
	return 0;
}

#if defined(Q_OS_WIN)
BOOL WINAPI DllMain(HINSTANCE hInst, DWORD fdwReason, LPVOID lpvReserved)
{
	Q_UNUSED(hInst)
	Q_UNUSED(lpvReserved)
	if (fdwReason == DLL_PROCESS_DETACH)
	{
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