// mdpreviewplugin.cpp
// notepad-- (ndd) Markdown 内嵌预览插件
// 许可：GPL-3.0（与 notepad-- 本体一致，因为使用了其 pluginGl.h 结构定义）
//
// 设计要点：
// 1) 只依赖 Qt5 Core/Gui/Widgets，不依赖 QScintilla 头文件。
// 2) 打开 .md 文件时，在编辑器所在区域「原地」盖一层渲染预览（不弹独立窗）。
// 3) 预览层顶部工具栏带「编辑模式」按钮，点击还原成编辑器。
// 4) 渲染使用 Qt 5.14+ 自带的 QTextDocument::setMarkdown（GFM，支持表格）。
// 5) 宿主的 m_strFilePath 是插件 DLL 路径，当前文件路径一律从标签页 tabToolTip 取。
// 6) 覆盖层跟随编辑器 resize/move 同步几何，不修改宿主的布局。

#include <QtWidgets>
#include <functional>
#include "pluginGl.h"

class QsciScintilla;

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

static QTabWidget* findEditTabs(QWidget* pNotepad)
{
	if (pNotepad == nullptr)
	{
		return nullptr;
	}
	const QList<QTabWidget*> tabs = pNotepad->findChildren<QTabWidget*>();
	for (QTabWidget* t : tabs)
	{
		if (t->objectName().contains(QLatin1String("editTabWidget"), Qt::CaseInsensitive))
		{
			return t;
		}
	}
	return tabs.isEmpty() ? nullptr : tabs.first();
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

// ---------------------------------------------------------------- 内嵌预览层

// 每个文件各自记住“预览/编辑”模式
static QSet<QString> s_editModeFiles;

static const char* kCss = R"CSS(
body { font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif; font-size: 15px; line-height: 1.65; }
h1, h2, h3, h4, h5, h6 { margin: 18px 0 8px; }
h1 { font-size: 1.7em; } h2 { font-size: 1.45em; } h3 { font-size: 1.2em; }
code, pre { font-family: Consolas, "Courier New", monospace; }
pre, table { background: #f6f8fa; }
pre { padding: 10px; white-space: pre-wrap; }
table { border-collapse: collapse; width: 100%; margin: 10px 0; }
th, td { border: 1px solid #d0d7de; padding: 6px 10px; }
th { background: #f0f3f6; }
blockquote { color: #55606c; border-left: 3px solid #d0d7de; margin: 10px 0; padding-left: 12px; }
a { color: #0969da; }
hr { border: 0; border-top: 1px solid #d0d7de; }
)CSS";

class MdInlinePreview : public QObject
{
public:
	explicit MdInlinePreview(QObject* parent = nullptr) : QObject(parent) {}

	void attach(QWidget* editor)
	{
		if (m_editor == editor && !m_overlay.isNull())
		{
			return;
		}
		destroyOverlay();
		m_editor = editor;
		if (editor == nullptr)
		{
			return;
		}
		QWidget* host = editor->parentWidget();
		if (host == nullptr)
		{
			return;
		}

		QWidget* overlay = new QWidget(host);
		overlay->setObjectName(QLatin1String("nddMdOverlay"));
		overlay->setAutoFillBackground(true);

		QToolBar* bar = new QToolBar(overlay);
		bar->setIconSize(QSize(16, 16));
		QAction* actReload = bar->addAction(QStringLiteral("刷新"));
		QAction* actOpen = bar->addAction(QStringLiteral("用浏览器打开"));
		QAction* actEdit = bar->addAction(QStringLiteral("编辑模式"));
		if (QWidget* w = bar->widgetForAction(actEdit))
		{
			w->setAccessibleName(QStringLiteral("ndd-md-edit-mode"));
		}

		QTextBrowser* browser = new QTextBrowser(overlay);
		browser->setOpenExternalLinks(true);
		browser->setFrameShape(QFrame::NoFrame);

		QLabel* status = new QLabel(overlay);
		status->setContentsMargins(8, 4, 8, 6);
		status->setStyleSheet(QStringLiteral("color:#66707a;"));

		QVBoxLayout* lay = new QVBoxLayout(overlay);
		lay->setContentsMargins(0, 0, 0, 0);
		lay->setSpacing(0);
		lay->addWidget(bar);
		lay->addWidget(browser, 1);
		lay->addWidget(status);

		overlay->setGeometry(editor->geometry());
		overlay->hide();

		connect(actReload, &QAction::triggered, this, [this]() { reload(); });
		connect(actOpen, &QAction::triggered, this, [this]() { exportAndOpen(); });
		connect(actEdit, &QAction::triggered, this, [this]() {
			m_userEditing = true;
			s_editModeFiles.insert(m_path);
			hideOverlay();
			logLine(QLatin1String("overlay: switch to edit mode") + m_path);
		});

		editor->installEventFilter(this);

		m_overlay = overlay;
		m_browser = browser;
		m_status = status;
		m_bar = bar;
		m_actEdit = actEdit;
	}

	void setPath(const QString& path)
	{
		if (m_path != path)
		{
			m_path = path;
		}
		reload();
	}

	bool isShown() const { return !m_overlay.isNull() && m_overlay->isVisible(); }

	void showOverlay()
	{
		if (m_overlay.isNull())
		{
			return;
		}
		if (!m_editor.isNull())
		{
			m_overlay->setGeometry(m_editor->geometry());
		}
		m_overlay->show();
		m_overlay->raise();
		if (!m_loggedGeom && m_bar != nullptr)
		{
			m_loggedGeom = true;
			if (QWidget* w = m_bar->widgetForAction(m_actEdit))
			{
				const QPoint gp = w->mapToGlobal(QPoint(0, 0));
				logLine(QStringLiteral("overlay: editBtn global=%1,%2 size=%3x%4 overlay=%5,%6 %7x%8")
						.arg(gp.x()).arg(gp.y())
						.arg(w->width()).arg(w->height())
						.arg(m_overlay->mapToGlobal(QPoint(0, 0)).x())
						.arg(m_overlay->mapToGlobal(QPoint(0, 0)).y())
						.arg(m_overlay->width()).arg(m_overlay->height()));
			}
		}
	}

	void hideOverlay()
	{
		if (!m_overlay.isNull())
		{
			m_overlay->hide();
		}
	}

	void reload()
	{
		if (m_browser.isNull() || m_status.isNull())
		{
			return;
		}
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
		doc->setDocumentMargin(18);
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
		// Qt 的 setMarkdown 走 MarkdownImporter 直接建文档，不接受 defaultStyleSheet。
		// 先导入到临时文档再取 HTML，用 setHtml 应用样式表。
		QTextDocument tmp;
		tmp.setMarkdown(text, QTextDocument::MarkdownDialectGitHub);
		const QString html = tmp.toHtml();
		doc->clear();
		doc->setHtml(html);
		m_status->setText(QStringLiteral("已渲染 · %1 字符 · %2")
							  .arg(text.size())
							  .arg(QDir::toNativeSeparators(m_path)));
#else
		doc->setPlainText(text);
		m_status->setText(QStringLiteral("Qt 版本低于 5.14，仅显示纯文本"));
#endif
		doc->setBaseUrl(QUrl::fromLocalFile(QFileInfo(m_path).absolutePath() + QLatin1Char('/')));
		m_browser->moveCursor(QTextCursor::Start);
	}

	void destroyOverlay()
	{
		if (m_editor != nullptr)
		{
			m_editor->removeEventFilter(this);
		}
		if (!m_overlay.isNull())
		{
			m_overlay->deleteLater();
		}
		m_overlay.clear();
		m_browser.clear();
		m_status.clear();
		m_bar.clear();
		m_actEdit.clear();
		m_loggedGeom = false;
	}

	QString path() const { return m_path; }
	bool userEditing() const { return m_userEditing; }
	void setUserEditing(bool v) { m_userEditing = v; }

protected:
	bool eventFilter(QObject* obj, QEvent* ev) override
	{
		if (!m_editor.isNull() && obj == m_editor.data()
			&& !m_overlay.isNull())
		{
			if (ev->type() == QEvent::Resize || ev->type() == QEvent::Move)
			{
				m_overlay->setGeometry(m_editor->geometry());
			}
			else if (ev->type() == QEvent::Hide)
			{
				// 切到其它标签页时把覆盖层一起收起来
				m_overlay->hide();
			}
			else if (ev->type() == QEvent::Show)
			{
				if (m_showOnShow)
				{
					m_overlay->setGeometry(m_editor->geometry());
					m_overlay->show();
					m_overlay->raise();
				}
			}
		}
		return QObject::eventFilter(obj, ev);
	}

private:
	void exportAndOpen()
	{
		if (m_path.isEmpty() || m_browser.isNull())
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

	QPointer<QWidget>      m_editor;
	QPointer<QWidget>      m_overlay;
	QPointer<QTextBrowser> m_browser;
	QPointer<QLabel>       m_status;
	QPointer<QToolBar>     m_bar;
	QPointer<QAction>      m_actEdit;
	bool                   m_loggedGeom = false;
	QString                m_path;
	bool                   m_userEditing = false;
	bool                   m_showOnShow = false;
};

// ---------------------------------------------------------------- 插件入口

static NDD_PROC_DATA                     s_procData;
static QWidget*                          s_pMainNotepad = nullptr;
static QPointer<MdInlinePreview>         s_preview;
static std::function<QsciScintilla*()>   s_getCurEdit;
static QTimer*                           s_pollTimer = nullptr;
static QString                           s_lastPath;

// 取当前标签页的编辑器控件。宿主每个标签页的 page 就是 ScintillaEditView。
// 不用 getCurEdit()：加载阶段宿主传进来的回调可能是空的（实测）。
static QWidget* currentEditorWidget()
{
	QTabWidget* tabs = findEditTabs(s_pMainNotepad);
	if (tabs == nullptr)
	{
		return nullptr;
	}
	QWidget* w = tabs->currentWidget();
	if (w != nullptr && w->inherits("ScintillaEditView"))
	{
		return w;
	}
	return nullptr;
}

// 每 500ms 检查一次：当前标签页是否 Markdown、路径是否变化、内容是否变化。
static void pollTick()
{
	if (s_pMainNotepad == nullptr || s_preview.isNull())
	{
		return;
	}
	QWidget* editor = currentEditorWidget();
	if (editor == nullptr)
	{
		return;
	}
	s_preview->attach(editor);

	const QString path = currentMarkdownPath(s_pMainNotepad);
	if (path.isEmpty())
	{
		if (s_preview->isShown())
		{
			s_preview->hideOverlay();
		}
		s_lastPath.clear();
		return;
	}

	const bool isNewFile = (path != s_lastPath);
	if (isNewFile)
	{
		s_lastPath = path;
		logLine(QLatin1String("poll: new md file ") + path);
	}
	// 每个文件各自记住“预览/编辑”模式：默认预览，用户选过编辑则保持编辑。
	s_preview->setUserEditing(s_editModeFiles.contains(path));
	if (!s_preview->userEditing())
	{
		s_preview->setPath(path);
		s_preview->showOverlay();
	}
	else if (s_preview->isShown())
	{
		s_preview->hideOverlay();
	}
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
	pProcData->m_strPlugName = QStringLiteral("Markdown Inline Preview");
	pProcData->m_strComment  = QStringLiteral("Markdown 原地预览（GFM 渲染，工具栏切回编辑）");
	pProcData->m_version     = QStringLiteral("v2.0");
	pProcData->m_auther      = QStringLiteral("Loomy");
	pProcData->m_menuType    = 0;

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
	Q_UNUSED(pluginCallBack)

	logLine(QStringLiteral("MAIN: pProcData=%1 strFileName=%2 menuType=%3")
				.arg(pProcData ? QStringLiteral("non-null") : QStringLiteral("null"))
				.arg(strFileName)
				.arg(pProcData ? pProcData->m_menuType : -1));

	if (pNotepad == nullptr)
	{
		logLine(QLatin1String("MAIN: pNotepad is null, abort"));
		return 1;
	}

	s_pMainNotepad = pNotepad;
	s_getCurEdit = getCurEdit;
	Q_UNUSED(s_getCurEdit)

	if (s_preview.isNull())
	{
		s_preview = new MdInlinePreview(pNotepad);
	}

	// 启动轮询（只创建一次）
	if (s_pollTimer == nullptr)
	{
		s_pollTimer = new QTimer(pNotepad);
		s_pollTimer->setInterval(500);
		QObject::connect(s_pollTimer, &QTimer::timeout, pNotepad, []() { pollTick(); });
		s_pollTimer->start();
		logLine(QLatin1String("MAIN: poll timer started"));
	}

	// 加载阶段回调（pProcData != nullptr）：只挂菜单，不主动弹窗
	if (pProcData != nullptr)
	{
		if (pProcData->m_rootMenu != nullptr)
		{
			QMenu* menu = pProcData->m_rootMenu;
			if (menu->actions().isEmpty())
			{
				QAction* act = menu->addAction(QStringLiteral("Markdown 预览"));
				QObject::connect(act, &QAction::triggered, menu, []() {
					if (!s_preview.isNull())
					{
						const QString p = currentMarkdownPath(s_pMainNotepad);
						s_editModeFiles.remove(p);
						s_preview->setUserEditing(false);
						pollTick();
					}
				});
				logLine(QLatin1String("MAIN: added entry to root menu"));
			}
		}
		return 0;
	}

	// 用户点击菜单项（平铺模式）：立即尝试显示预览
	pollTick();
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
			s_preview->destroyOverlay();
		}
	}
	return TRUE;
}
#else
void onDllUnload(void)
{
	if (!s_preview.isNull())
	{
		s_preview->destroyOverlay();
	}
}
#endif