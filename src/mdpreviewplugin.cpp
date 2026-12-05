// mdpreviewplugin.cpp
// notepad-- (ndd) Markdown 原地预览插件  v3.0.0
// 许可：GPL-3.0（使用了 notepad-- 的 pluginGl.h 结构定义）
//
// 设计要点：
// 1) 只依赖 Qt5 Core/Gui/Widgets，不依赖 QScintilla 头文件。
// 2) Markdown → HTML 用 md4c（MIT，GitHub 方言，与 GitHub 同源），
//    再由 QTextBrowser 渲染；这样 HTML 结构完全可控，CSS 不会被覆盖。
// 3) 三种模式：
//    - 预览：覆盖整个编辑器区域；
//    - 分屏：只盖右半边，左半边继续编辑；
//    - 编辑：隐藏预览，编辑器右上角浮出「预览 / 分屏」小按钮。
// 4) 每个文件独立记住所处模式；菜单项总是强制切回预览。
// 5) 样式取自 sindresorhus/github-markdown-css（GitHub 实际使用的那套）。

#include <QtWidgets>
#include <QDateTime>
#include <QFileInfo>
#include <functional>

#include "pluginGl.h"
#include "md4c-html.h"

class QsciScintilla;

#if defined(Q_OS_WIN)
#define NDD_EXPORT __declspec(dllexport)
#else
#define NDD_EXPORT __attribute__((visibility("default")))
#endif

// ---------------------------------------------------------------- 基础工具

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

// ---------------------------------------------------------------- Markdown → HTML

static void mdOutputChunk(const MD_CHAR* text, MD_SIZE size, void* userdata)
{
	static_cast<QString*>(userdata)->append(QString::fromUtf8(text, int(size)));
}

// Qt 富文本只接受元素选择器，也不会把 font-family 往下继承，
// 行内代码底色和引用竖线这两处用内联标记补齐。
static QString decorateHtml(const QString& html);

// GitHub 方言：表格、任务列表、删除线、脚注、提示块、宽松自动链接。
static QString markdownToHtml(const QString& markdown)
{
	const QByteArray input = markdown.toUtf8();
	QString html;
	const int rc = md_html(input.constData(), MD_SIZE(input.size()),
						   &mdOutputChunk, &html,
						   MD_DIALECT_GITHUB, MD_HTML_FLAG_SKIP_UTF8_BOM);
	if (rc != 0)
	{
		return QStringLiteral("<p>（Markdown 解析失败）</p>");
	}
	// md4c 输出 <input type="checkbox" ...>，Qt 富文本画不出表单控件，换成字符。
	static const QRegularExpression checkboxRe(QStringLiteral("<input[^>]*type=\"checkbox\"[^>]*>"),
											   QRegularExpression::CaseInsensitiveOption);
	QString result;
	int last = 0;
	QRegularExpressionMatchIterator it = checkboxRe.globalMatch(html);
	while (it.hasNext())
	{
		const QRegularExpressionMatch m = it.next();
		result += html.midRef(last, m.capturedStart() - last);
		const bool checked = m.captured(0).contains(QLatin1String("checked"));
		result += checked ? QStringLiteral("\u2611\u00a0") : QStringLiteral("\u2610\u00a0");
		last = m.capturedEnd();
	}
	result += html.midRef(last);
	return decorateHtml(result);
}

// Qt 富文本只接受元素选择器，也不会把 font-family 往下继承，
// 行内代码底色、引用左侧竖线两处用内联标记补齐（样式表无效的地方）。
static QString decorateHtml(const QString& html)
{
	static const QRegularExpression preRe(
		QStringLiteral("<pre[^>]*>.*?</pre>"),
		QRegularExpression::DotMatchesEverythingOption | QRegularExpression::CaseInsensitiveOption);

	// 0) Mermaid 代码块：Qt 富文本不能执行 JS，图是画不出来的，
	//    先给一行明说明，避免看起来像「坏了」。
	QString normalized = html;
	normalized.replace(QStringLiteral("<pre><code class=\"language-mermaid\">"),
					   QStringLiteral("<p style=\"color:#59636e; font-size:12px; margin-bottom:4px;\">"
									  "Mermaid 图（当前仅显示源码，图形渲染需要 WebEngine）</p>"
									  "<pre><code>"));

	// 1) <pre> 之外的 <code> 换成带等宽字体与底色的标签
	const QString codeStyled = QStringLiteral(
		"<code style=\"font-family:Consolas,'Courier New',monospace; background-color:#eff1f3;\">");
	QString out;
	int last = 0;
	QRegularExpressionMatchIterator it = preRe.globalMatch(normalized);
	while (it.hasNext())
	{
		const QRegularExpressionMatch m = it.next();
		QString seg = normalized.mid(last, m.capturedStart() - last);
		seg.replace(QStringLiteral("<code>"), codeStyled);
		out += seg;
		out += m.captured(0);
		last = m.capturedEnd();
	}
	{
		QString seg = normalized.mid(last);
		seg.replace(QStringLiteral("<code>"), codeStyled);
		out += seg;
	}

	// 2) blockquote：Qt 不支持块级 border，改用单格表格模拟「灰色注释块」
	//    （单元格背景与 padding 实测可靠，比用窄列画竖线稳定）
	const QString openTag = QStringLiteral("<blockquote>");
	const QString closeTag = QStringLiteral("</blockquote>");
	QString result;
	int i = 0;
	while (true)
	{
		const int s = out.indexOf(openTag, i);
		if (s < 0)
		{
			result += out.mid(i);
			break;
		}
		result += out.mid(i, s - i);

		int p = s + openTag.size();
		int depth = 1;
		int end = -1;
		while (true)
		{
			const int so = out.indexOf(openTag, p);
			const int sc = out.indexOf(closeTag, p);
			if (sc < 0)
			{
				break;
			}
			if (so >= 0 && so < sc)
			{
				depth++;
				p = so + openTag.size();
				continue;
			}
			depth--;
			p = sc + closeTag.size();
			if (depth == 0)
			{
				end = sc;
				break;
			}
		}
		if (end < 0)
		{
			result += out.mid(s);
			break;
		}
		const QString inner = out.mid(s + openTag.size(), end - s - openTag.size());
		result += QStringLiteral(
					"<table border=\"0\" cellspacing=\"0\" cellpadding=\"0\" width=\"100%\"><tr>"
					"<td style=\"padding:8px 14px; background-color:#f6f8fa; color:#59636e;\">")
				  + decorateHtml(inner)
				  + QStringLiteral("</td></tr></table>");
		i = end + closeTag.size();
	}
	return result;
}

// ---------------------------------------------------------------- 样式表
// 取值来自 sindresorhus/github-markdown-css（github-markdown-light.css）：
//   正文 #1f2328 / 15-16px，标题 600 字重，h1/h2 有 1px 下边框 #d1d9e0，
//   code 背景 #eff1f3，pre 背景 #f6f8fa，表格单元格 1px #d1d9e0 边框 + 6px 13px 内边距，
//   表头背景 #f6f8fa，blockquote 左侧 4px #d1d9e0 边框、文字 #59636e，链接 #0969da。
// Qt 富文本只支持元素选择器，不支持 class/伪类，所以这里按元素下规则。

static const char* kCss = R"CSS(
body { font-family: "Segoe UI", "Microsoft YaHei UI", sans-serif; font-size: 15px; color: #1f2328; }
p { margin-top: 0px; margin-bottom: 12px; }
h1, h2, h3, h4, h5, h6 { font-weight: 600; margin-top: 24px; margin-bottom: 12px; }
h1 { font-size: 30px; margin-top: 8px; padding-bottom: 6px; border-bottom: 1px solid #d1d9e0; }
h2 { font-size: 22px; padding-bottom: 6px; border-bottom: 1px solid #d1d9e0; }
h3 { font-size: 18px; }
h4 { font-size: 15px; }
h5 { font-size: 14px; }
h6 { font-size: 13px; color: #59636e; }
ul, ol { margin-top: 0px; margin-bottom: 12px; margin-left: 26px; }
li { margin-top: 3px; margin-bottom: 3px; }
code { font-family: Consolas, "Courier New", monospace; font-size: 13px; background-color: #eff1f3; }
pre { font-family: Consolas, "Courier New", monospace; font-size: 13px; background-color: #f6f8fa; margin-top: 0px; margin-bottom: 14px; padding: 12px; }
blockquote { color: #59636e; margin-top: 0px; margin-bottom: 14px; margin-left: 0px; border-left: 4px solid #d1d9e0; padding-left: 14px; }
table { margin-top: 0px; margin-bottom: 16px; }
th, td { border: 1px solid #d1d9e0; padding: 6px 13px; }
th { font-weight: 600; background-color: #f6f8fa; }
a { color: #0969da; }
hr { border-top: 1px solid #d1d9e0; margin-top: 22px; margin-bottom: 22px; }
img { margin-top: 4px; margin-bottom: 4px; }
)CSS";

// ---------------------------------------------------------------- 预览层

enum MdMode
{
	ModePreview = 0,
	ModeSplit   = 1,
	ModeEdit    = 2
};

class MdPreview : public QObject
{
public:
	explicit MdPreview(QObject* parent = nullptr) : QObject(parent) {}

	// --- 生命周期 -------------------------------------------------

	void attach(QWidget* editor)
	{
		if (m_editor == editor && !m_overlay.isNull())
		{
			return;
		}
		destroyWidgets();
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
		overlay->setFocusPolicy(Qt::StrongFocus);
		// 宿主可能是深色主题，预览区要强制成白底黑字，否则文字会被调色板漂白
		QPalette opal = overlay->palette();
		opal.setColor(QPalette::Window, QColor(0xff, 0xff, 0xff));
		opal.setColor(QPalette::Base, QColor(0xff, 0xff, 0xff));
		opal.setColor(QPalette::Text, QColor(0x1f, 0x23, 0x28));
		opal.setColor(QPalette::WindowText, QColor(0x1f, 0x23, 0x28));
		overlay->setPalette(opal);

		QToolBar* bar = new QToolBar(overlay);
		bar->setIconSize(QSize(16, 16));
		bar->setStyleSheet(QStringLiteral(
			"QToolBar { background: #ffffff; border-bottom: 1px solid #d1d9e0; spacing: 4px; padding: 4px 6px; }"
			"QToolButton { padding: 3px 11px; border: 1px solid #d1d9e0; border-radius: 6px; background: #f6f8fa;"
			" font-size: 12px; color: #1f2328; }"
			"QToolButton:hover { background: #eef1f4; }"
			"QToolButton:checked { background: #0969da; color: #ffffff; border-color: #0969da; }"));

		QAction* actEdit   = bar->addAction(QStringLiteral("编辑模式"));
		QAction* actSplit  = bar->addAction(QStringLiteral("分屏"));
		actSplit->setCheckable(true);
		bar->addSeparator();
		QAction* actReload = bar->addAction(QStringLiteral("刷新"));
		QAction* actOpen   = bar->addAction(QStringLiteral("用浏览器打开"));

		if (QWidget* w = bar->widgetForAction(actEdit))
		{
			w->setAccessibleName(QStringLiteral("ndd-md-btn-edit"));
		}
		if (QWidget* w = bar->widgetForAction(actSplit))
		{
			w->setAccessibleName(QStringLiteral("ndd-md-btn-split"));
		}

		QTextBrowser* browser = new QTextBrowser(overlay);
		browser->setOpenExternalLinks(true);
		browser->setFrameShape(QFrame::NoFrame);
		QPalette bpal = browser->palette();
		bpal.setColor(QPalette::Base, QColor(0xff, 0xff, 0xff));
		bpal.setColor(QPalette::Text, QColor(0x1f, 0x23, 0x28));
		browser->setPalette(bpal);
		browser->viewport()->setPalette(bpal);
		browser->setStyleSheet(QStringLiteral("QTextBrowser { background: #ffffff; border: 0px; color: #1f2328; }"));

		QLabel* status = new QLabel(overlay);
		status->setContentsMargins(10, 3, 10, 5);
		status->setStyleSheet(QStringLiteral(
			"color: #59636e; background: #f6f8fa; border-top: 1px solid #d1d9e0; font-size: 11px;"));

		QVBoxLayout* lay = new QVBoxLayout(overlay);
		lay->setContentsMargins(0, 0, 0, 0);
		lay->setSpacing(0);
		lay->addWidget(bar);
		lay->addWidget(browser, 1);
		lay->addWidget(status);

		// 编辑模式下浮在编辑器右上角的小按钮
		QWidget* pill = new QWidget(host);
		pill->setObjectName(QLatin1String("nddMdPill"));
		pill->setAttribute(Qt::WA_StyledBackground, true);
		pill->setStyleSheet(QStringLiteral(
			"QWidget#nddMdPill { background: transparent; }"
			"QToolButton { background: rgba(31,35,40,0.80); color: #ffffff; border: 0px;"
			" border-radius: 11px; padding: 3px 11px; font-size: 12px; }"
			"QToolButton:hover { background: #0969da; }"));
		QHBoxLayout* pl = new QHBoxLayout(pill);
		pl->setContentsMargins(0, 0, 0, 0);
		pl->setSpacing(5);
		QToolButton* pillPreview = new QToolButton(pill);
		pillPreview->setText(QStringLiteral("预览"));
		pillPreview->setAccessibleName(QStringLiteral("ndd-md-pill-preview"));
		QToolButton* pillSplit = new QToolButton(pill);
		pillSplit->setText(QStringLiteral("分屏"));
		pillSplit->setAccessibleName(QStringLiteral("ndd-md-pill-split"));
		pl->addWidget(pillPreview);
		pl->addWidget(pillSplit);
		pill->hide();

		connect(actReload, &QAction::triggered, this, [this]() { refresh(true); });
		connect(actOpen, &QAction::triggered, this, [this]() { exportAndOpen(); });
		connect(actEdit, &QAction::triggered, this, [this]() { requestMode(ModeEdit); });
		connect(actSplit, &QAction::triggered, this, [this](bool checked) {
			requestMode(checked ? ModeSplit : ModePreview);
		});
		connect(pillPreview, &QToolButton::clicked, this, [this]() { requestMode(ModePreview); });
		connect(pillSplit, &QToolButton::clicked, this, [this]() { requestMode(ModeSplit); });

		editor->installEventFilter(this);

		m_overlay = overlay;
		m_browser = browser;
		m_status = status;
		m_bar = bar;
		m_actEdit = actEdit;
		m_actSplit = actSplit;
		m_pill = pill;
		m_pillPreview = pillPreview;
		m_pillSplit = pillSplit;
		m_lastMode = -1;
	}

	void destroyWidgets()
	{
		if (!m_editor.isNull())
		{
			m_editor->removeEventFilter(this);
		}
		if (!m_overlay.isNull())
		{
			m_overlay->deleteLater();
		}
		if (!m_pill.isNull())
		{
			m_pill->deleteLater();
		}
		m_overlay.clear();
		m_browser.clear();
		m_status.clear();
		m_bar.clear();
		m_actEdit.clear();
		m_actSplit.clear();
		m_pill.clear();
		m_pillPreview.clear();
		m_pillSplit.clear();
		m_lastMode = -1;
		m_logged = false;
	}

	// --- 状态 -----------------------------------------------------

	void setPath(const QString& path)
	{
		if (m_path == path)
		{
			return;
		}
		m_path = path;
		m_lastModified = QDateTime();
		m_lastSize = -1;
		m_resetScroll = true;
		refresh(true);
	}

	int mode() const { return m_mode; }
	QString path() const { return m_path; }

	void setMode(int mode)
	{
		if (m_mode == mode && m_lastMode == mode)
		{
			return;
		}
		m_mode = mode;
		applyMode();
	}

	void applyMode()
	{
		if (m_overlay.isNull() || m_editor.isNull())
		{
			return;
		}
		const bool showOverlay = (m_mode != ModeEdit);
		if (showOverlay)
		{
			applyGeometry();
			if (!m_overlay->isVisible())
			{
				m_overlay->show();
				if (m_mode == ModePreview)
				{
					m_overlay->setFocus(Qt::OtherFocusReason);
				}
			}
			m_overlay->raise();
		}
		else
		{
			m_overlay->hide();
		}
		if (m_actSplit != nullptr)
		{
			const bool wasBlocked = m_actSplit->blockSignals(true);
			m_actSplit->setChecked(m_mode == ModeSplit);
			m_actSplit->setText(m_mode == ModeSplit ? QStringLiteral("整页")
													: QStringLiteral("分屏"));
			m_actSplit->blockSignals(wasBlocked);
		}
		if (!m_pill.isNull())
		{
			if (m_mode == ModeEdit && !m_path.isEmpty())
			{
				applyPillGeometry();
				m_pill->show();
				m_pill->raise();
			}
			else
			{
				m_pill->hide();
			}
		}
		if (m_lastMode != m_mode)
		{
			m_lastMode = m_mode;
			logLine(QStringLiteral("mode -> %1  %2")
						.arg(modeName(m_mode), QDir::toNativeSeparators(m_path)));
		}
	}

	void hideAll()
	{
		if (!m_overlay.isNull())
		{
			m_overlay->hide();
		}
		if (!m_pill.isNull())
		{
			m_pill->hide();
		}
		m_lastMode = -1;
	}

	void raiseAll()
	{
		if (!m_overlay.isNull() && m_overlay->isVisible())
		{
			m_overlay->raise();
		}
		if (!m_pill.isNull() && m_pill->isVisible())
		{
			m_pill->raise();
		}
	}

	void applyGeometry()
	{
		if (m_overlay.isNull() || m_editor.isNull())
		{
			return;
		}
		QRect g = m_editor->geometry();
		if (m_mode == ModeSplit)
		{
			const int half = g.width() / 2;
			g.setLeft(g.left() + half);
		}
		m_overlay->setGeometry(g);
		if (!m_logged)
		{
			m_logged = true;
			logLine(QStringLiteral("overlay geom=%1,%2 %3x%4 mode=%5")
						.arg(g.x()).arg(g.y()).arg(g.width()).arg(g.height()).arg(modeName(m_mode)));
			if (m_pillPreview != nullptr)
			{
				const QPoint gp = m_pillPreview->mapToGlobal(QPoint(0, 0));
				logLine(QStringLiteral("pill preview global=%1,%2 size=%3x%4")
							.arg(gp.x()).arg(gp.y())
							.arg(m_pillPreview->width()).arg(m_pillPreview->height()));
			}
		}
	}

	void applyPillGeometry()
	{
		if (m_pill.isNull() || m_editor.isNull())
		{
			return;
		}
		m_pill->adjustSize();
		const QRect g = m_editor->geometry();
		m_pill->move(g.right() - m_pill->width() - 14, g.top() + 10);
	}

	// --- 渲染 -----------------------------------------------------

	void refreshIfChanged()
	{
		if (m_path.isEmpty())
		{
			return;
		}
		const QFileInfo fi(m_path);
		if (!fi.exists())
		{
			return;
		}
		if (fi.lastModified() == m_lastModified && fi.size() == m_lastSize)
		{
			return;
		}
		refresh(true);
	}

	void refresh(bool force)
	{
		Q_UNUSED(force)
		if (m_browser.isNull() || m_status.isNull())
		{
			return;
		}
		if (m_path.isEmpty())
		{
			return;
		}
		QFile f(m_path);
		if (!f.exists())
		{
			m_status->setText(QStringLiteral("文件不存在：") + QDir::toNativeSeparators(m_path));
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

		const QFileInfo fi(m_path);
		m_lastModified = fi.lastModified();
		m_lastSize = fi.size();

		const bool hasMermaid = text.contains(QLatin1String("```mermaid"), Qt::CaseInsensitive);

		QTextDocument* doc = m_browser->document();
		doc->setDefaultFont(QFont(QStringLiteral("Microsoft YaHei UI"), 10));
		doc->setDefaultStyleSheet(QString::fromLatin1(kCss));
		doc->setDocumentMargin(22);
		doc->setBaseUrl(QUrl::fromLocalFile(fi.absolutePath() + QLatin1Char('/')));

		// 同一文件刷新时保留阅读位置；幕新文件回到顶部
		const int scroll = (m_browser->verticalScrollBar() != nullptr)
							   ? m_browser->verticalScrollBar()->value() : 0;
		const int target = m_resetScroll ? 0 : scroll;
		m_resetScroll = false;

		doc->setHtml(markdownToHtml(text));

		QPointer<QTextBrowser> keep = m_browser;
		QTimer::singleShot(0, m_browser, [keep, target]() {
			if (!keep.isNull() && keep->verticalScrollBar() != nullptr)
			{
				keep->verticalScrollBar()->setValue(target);
			}
		});

		QString hint = QStringLiteral("已渲染 · %1 字符").arg(text.size());
		if (hasMermaid)
		{
			hint += QStringLiteral(" · 含 Mermaid 源码块（图形渲染需 WebEngine）");
		}
		hint += QStringLiteral(" · ") + QDir::toNativeSeparators(m_path);
		setStatusText(hint);
	}

	void exportAndOpen()
	{
		if (m_path.isEmpty() || m_browser.isNull())
		{
			return;
		}
		QFile src(m_path);
		if (!src.open(QIODevice::ReadOnly))
		{
			return;
		}
		QTextStream ts(&src);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
		ts.setCodec("UTF-8");
#endif
		const QString body = markdownToHtml(ts.readAll());
		src.close();

		QString page = QStringLiteral(
			"<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>%1</title>"
			"<style>%2 .markdown-body{max-width:980px;margin:32px auto;padding:0 16px;}"
			"</style></head><body><div class=\"markdown-body\">%3</div></body></html>")
						   .arg(QFileInfo(m_path).fileName(),
								QString::fromLatin1(kCss).replace(QLatin1Char('\n'), QLatin1Char(' ')),
								body);
		const QString out = QDir::tempPath() + QLatin1String("/ndd-md-preview.html");
		QFile f(out);
		if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
		{
			f.write(page.toUtf8());
			f.close();
			QDesktopServices::openUrl(QUrl::fromLocalFile(out));
		}
	}

	void setStatusText(const QString& s)
	{
		if (!m_status.isNull())
		{
			m_status->setText(s);
		}
	}

	void requestMode(int mode)
	{
		if (onModeRequested)
		{
			onModeRequested(mode);
		}
	}

	// --- 事件 -----------------------------------------------------

protected:
	bool eventFilter(QObject* obj, QEvent* ev) override
	{
		if (!m_editor.isNull() && obj == m_editor.data())
		{
			switch (ev->type())
			{
			case QEvent::Resize:
			case QEvent::Move:
				applyGeometry();
				if (!m_pill.isNull() && m_pill->isVisible())
				{
					applyPillGeometry();
				}
				break;
			case QEvent::Hide:
				hideAll();
				break;
			default:
				break;
			}
		}
		return QObject::eventFilter(obj, ev);
	}

public:
	std::function<void(int)> onModeRequested;

private:
	static QString modeName(int m)
	{
		switch (m)
		{
		case ModeSplit: return QStringLiteral("split");
		case ModeEdit:  return QStringLiteral("edit");
		default:        return QStringLiteral("preview");
		}
	}

	QPointer<QWidget>       m_editor;
	QPointer<QWidget>       m_overlay;
	QPointer<QTextBrowser>  m_browser;
	QPointer<QLabel>        m_status;
	QPointer<QToolBar>      m_bar;
	QPointer<QAction>       m_actEdit;
	QPointer<QAction>       m_actSplit;
	QPointer<QWidget>       m_pill;
	QPointer<QToolButton>   m_pillPreview;
	QPointer<QToolButton>   m_pillSplit;

	QString    m_path;
	int        m_mode = ModePreview;
	int        m_lastMode = -1;
	QDateTime  m_lastModified;
	qint64     m_lastSize = -1;
	bool       m_logged = false;
	bool       m_resetScroll = true;
};
// ---------------------------------------------------------------- 插件入口

static NDD_PROC_DATA                  s_procData;
static QWidget*                       s_pMainNotepad = nullptr;
static QPointer<MdPreview>            s_preview;
static QTimer*                        s_pollTimer = nullptr;
static QString                        s_lastPath;
static QHash<QString, int>            s_fileMode;   // 每个文件各自的模式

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

static void ensurePreview()
{
	if (!s_preview.isNull())
	{
		return;
	}
	s_preview = new MdPreview(s_pMainNotepad);
	s_preview->onModeRequested = [](int m) {
		const QString p = currentMarkdownPath(s_pMainNotepad);
		if (p.isEmpty())
		{
			return;
		}
		s_fileMode[p] = m;
		if (!s_preview.isNull())
		{
			s_preview->setMode(m);
		}
		logLine(QStringLiteral("user chose mode=%1 for %2").arg(m).arg(QDir::toNativeSeparators(p)));
	};
}

static void forcePreview()
{
	const QString p = currentMarkdownPath(s_pMainNotepad);
	if (!p.isEmpty())
	{
		s_fileMode[p] = ModePreview;
	}
	if (!s_preview.isNull())
	{
		s_preview->setMode(ModePreview);
	}
}

// 每 500ms 检查一次：当前标签页是否 Markdown、路径是否变化、文件是否被改动。
static void pollTick()
{
	if (s_pMainNotepad == nullptr)
	{
		return;
	}
	QWidget* editor = currentEditorWidget();
	if (editor == nullptr)
	{
		if (!s_preview.isNull())
		{
			s_preview->hideAll();
		}
		s_lastPath.clear();
		return;
	}

	ensurePreview();
	if (s_preview.isNull())
	{
		return;
	}
	s_preview->attach(editor);

	const QString path = currentMarkdownPath(s_pMainNotepad);
	if (path.isEmpty())
	{
		s_preview->hideAll();
		s_lastPath.clear();
		return;
	}

	if (path != s_lastPath)
	{
		s_lastPath = path;
		logLine(QLatin1String("poll: new md file ") + QDir::toNativeSeparators(path));
		s_preview->setPath(path);
	}

	s_preview->refreshIfChanged();
	s_preview->setMode(s_fileMode.value(path, int(ModePreview)));
	s_preview->raiseAll();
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
	pProcData->m_strComment  = QStringLiteral("打开 md 文件就地预览；支持整页/分屏/编辑三种模式，GitHub 风格排版");
	pProcData->m_version     = QStringLiteral("v3.0.0");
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
	Q_UNUSED(getCurEdit)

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
				QObject::connect(act, &QAction::triggered, menu, []() { forcePreview(); });
				logLine(QLatin1String("MAIN: added entry to root menu"));
			}
		}
		return 0;
	}

	// 用户点击菜单项（平铺模式）：强制切回预览
	forcePreview();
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
			s_preview->destroyWidgets();
		}
	}
	return TRUE;
}
#else
void onDllUnload(void)
{
	if (!s_preview.isNull())
	{
		s_preview->destroyWidgets();
	}
}
#endif
