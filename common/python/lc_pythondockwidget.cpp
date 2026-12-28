#include "lc_global.h"
#include "lc_pythondockwidget.h"
#include "lc_pythonruntime.h"
#include "lc_application.h"
#include <QtMath>

static constexpr int lcPythonTranscriptBlocks = 2000;
static constexpr int lcPythonTranscriptCharacters = 64 * 1024;
static constexpr size_t lcPythonHistoryEntries = 100;
static constexpr qsizetype lcPythonHistoryCharacters = 256 * 1024;

class lcPythonConsoleInput : public QPlainTextEdit
{
public:
	explicit lcPythonConsoleInput(lcPythonDockWidget* Dock) : QPlainTextEdit(Dock), mDock(Dock)
	{
		setTabChangesFocus(true);
		connect(this, &QPlainTextEdit::textChanged, this, &lcPythonConsoleInput::UpdateHeight);
		connect(document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
		        this, &lcPythonConsoleInput::UpdateHeight);
		UpdateHeight();
	}

protected:
	void changeEvent(QEvent* Event) override
	{
		QPlainTextEdit::changeEvent(Event);
		if (Event->type() == QEvent::FontChange || Event->type() == QEvent::StyleChange)
			UpdateHeight();
	}

	void keyPressEvent(QKeyEvent* Event) override
	{
		if (!mDock->HandleInputKey(Event))
			QPlainTextEdit::keyPressEvent(Event);
	}

private:
	void UpdateHeight()
	{
		const int Lines = qBound(1, document()->lineCount(), 4);
		const int Margins = qCeil(2 * document()->documentMargin()) + 2 * frameWidth();
		const int Height = Lines * fontMetrics().lineSpacing() + Margins;
		if (minimumHeight() != Height || maximumHeight() != Height)
			setFixedHeight(Height);
	}

	lcPythonDockWidget* mDock;
};

lcPythonDockWidget::lcPythonDockWidget(QWidget* Parent) : QDockWidget(tr("Python Console"), Parent)
{
	setObjectName(QStringLiteral("PythonConsoleDock"));
	setAllowedAreas(Qt::AllDockWidgetAreas);
	setWhatsThis(tr("<p>Run trusted Python code with the privileges of LeoCAD. Long commands block the interface.</p>"));


	QWidget* Body = new QWidget(this);
	QVBoxLayout* Layout = new QVBoxLayout(Body);
	Layout->setContentsMargins(0, 0, 0, 0);
	Layout->setSpacing(0);

	mRunAction = new QAction(tr("Run Python Script..."), this);
	mRunAction->setToolTip(tr("Run a trusted local Python script"));
	connect(mRunAction, &QAction::triggered, this, &lcPythonDockWidget::RunScript);
	mResetAction = new QAction(tr("Reset Console Variables"), this);
	mResetAction->setObjectName(QStringLiteral("PythonConsoleReset"));
	connect(mResetAction, &QAction::triggered, this, &lcPythonDockWidget::Reset);
	mTranscript = new QPlainTextEdit(Body);
	mTranscript->setReadOnly(true);
	mTranscript->setMaximumBlockCount(lcPythonTranscriptBlocks);
	// Allow the bottom dock to fit alongside the other panels in small windows.
	mTranscript->setMinimumHeight(1);
	mTranscript->setObjectName(QStringLiteral("PythonTranscript"));
	mTranscript->installEventFilter(this);
	mTranscript->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
	mTranscript->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(mTranscript, &QPlainTextEdit::customContextMenuRequested, this, &lcPythonDockWidget::ShowConsoleMenu);
	Layout->addWidget(mTranscript);

	QHBoxLayout* InputLayout = new QHBoxLayout();
	mPrompt = new QLabel(Body);
	InputLayout->addWidget(mPrompt, 0, Qt::AlignTop);
	mInput = new lcPythonConsoleInput(this);
	mInput->setObjectName(QStringLiteral("PythonInput"));
	mInput->installEventFilter(this);
	mInput->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(mInput, &QPlainTextEdit::customContextMenuRequested, this, &lcPythonDockWidget::ShowConsoleMenu);
	mInput->setFont(mTranscript->font());
	InputLayout->addWidget(mInput);
	Layout->addLayout(InputLayout);

	setWidget(Body);
	UpdatePrompt();
	Append(tr("Run only trusted Python code. Commands have your filesystem and process privileges and block the interface while running.\n"));
}

bool lcPythonDockWidget::eventFilter(QObject* Object, QEvent* Event)
{
	if ((Object == mTranscript || Object == mInput) && Event->type() == QEvent::ShortcutOverride)
	{
		QKeyEvent* KeyEvent = static_cast<QKeyEvent*>(Event);
		const QKeySequence::StandardKey Keys[] = {
			QKeySequence::SelectAll, QKeySequence::Copy, QKeySequence::Cut,
			QKeySequence::Paste, QKeySequence::Undo, QKeySequence::Redo
		};
		for (QKeySequence::StandardKey Key : Keys)
		{
			if (KeyEvent->matches(Key))
			{
				KeyEvent->accept();
				return true;
			}
		}
	}

	return QDockWidget::eventFilter(Object, Event);
}

void lcPythonDockWidget::ShowConsoleMenu(const QPoint& Position)
{
	QPlainTextEdit* Edit = qobject_cast<QPlainTextEdit*>(sender());
	if (!Edit)
		return;

	QMenu* Menu = Edit->createStandardContextMenu();
	Menu->addSeparator();
	Menu->addAction(mRunAction);
	Menu->addAction(mResetAction);
	Menu->addAction(tr("Clear Console Output"), mTranscript, &QPlainTextEdit::clear);
	Menu->exec(Edit->viewport()->mapToGlobal(Position));
	delete Menu;
}

void lcPythonDockWidget::Append(const QString& Text)
{
	if (Text.isEmpty())
		return;

	// Limit both the retained text and the amount handed to Qt for layout.
	// A writer can send an arbitrarily long line in a single call.
	qsizetype Start = qMax<qsizetype>(0, Text.size() - lcPythonTranscriptCharacters);
	if (Text.at(Start).isLowSurrogate())
		Start++;

	QTextDocument* Document = mTranscript->document();
	const int Incoming = static_cast<int>(Text.size() - Start);
	int Remove = Document->characterCount() - 1 + Incoming - lcPythonTranscriptCharacters;
	QTextCursor Cursor(Document);
	if (Remove > 0)
	{
		if (Document->characterAt(Remove).isLowSurrogate())
			Remove++;
		Cursor.setPosition(Remove, QTextCursor::KeepAnchor);
		Cursor.removeSelectedText();
	}

	Cursor.movePosition(QTextCursor::End);
	Cursor.insertText(Text.mid(Start));
	mTranscript->setTextCursor(Cursor);
	mTranscript->ensureCursorVisible();
}

void lcPythonDockWidget::RememberCommand(const QString& Source)
{
	if (Source.size() <= lcPythonHistoryCharacters && !Source.trimmed().isEmpty())
	{
		while (mHistory.size() >= lcPythonHistoryEntries || mHistoryCharacters + Source.size() > lcPythonHistoryCharacters)
		{
			mHistoryCharacters -= mHistory.front().size();
			mHistory.pop_front();
		}
		mHistory.push_back(Source);
		mHistoryCharacters += Source.size();
	}
	mHistoryIndex = mHistory.size();
	mDraft.clear();
}

void lcPythonDockWidget::UpdatePrompt()
{
	mPrompt->setText(mPending.isEmpty() ? QStringLiteral(">>>") : QStringLiteral("..."));
}

void lcPythonDockWidget::SetBusy(bool Busy)
{
	mBusy = Busy;
	widget()->setEnabled(!Busy);
	mRunAction->setDisabled(Busy);
}

bool lcPythonDockWidget::HandleInputKey(QKeyEvent* Event)
{
	if (mBusy)
		return true;

	if ((Event->key() == Qt::Key_Return || Event->key() == Qt::Key_Enter) &&
	    !(Event->modifiers() & Qt::ShiftModifier))
	{
		Submit();
		return true;
	}

	if (mPending.isEmpty() &&
	    (Event->key() == Qt::Key_Up || Event->key() == Qt::Key_Down) &&
	    !(Event->modifiers() & ~Qt::KeypadModifier))
	{
		const bool Up = Event->key() == Qt::Key_Up;
		if ((Up && mHistoryIndex == 0) || (!Up && mHistoryIndex == mHistory.size()))
			return false;

		const int Position = mInput->textCursor().position();
		QTextCursor Cursor = mInput->textCursor();
		if (Cursor.movePosition(Up ? QTextCursor::Up : QTextCursor::Down))
			return false;

		if (mHistoryIndex == mHistory.size())
		{
			mDraft = mInput->toPlainText();
			mDraftPosition = Position;
		}

		if (Up)
			mHistoryIndex--;
		else
			mHistoryIndex++;

		if (mHistoryIndex == mHistory.size())
		{
			mInput->setPlainText(mDraft);
			Cursor = mInput->textCursor();
			Cursor.setPosition(mDraftPosition);
			mDraft.clear();
		}
		else
		{
			mInput->setPlainText(mHistory[mHistoryIndex]);
			Cursor = mInput->textCursor();
			Cursor.movePosition(Up ? QTextCursor::Start : QTextCursor::End);
		}
		mInput->setTextCursor(Cursor);
		return true;
	}

	return false;
}

void lcPythonDockWidget::Submit()
{
	lcPythonRuntime* Runtime = gApplication->GetPythonRuntime();
	if (!Runtime || Runtime->IsExecuting() || mBusy)
		return;

	const QString Input = mInput->toPlainText();
	const QString Source = mPending.isEmpty() ? Input : mPending + QLatin1Char('\n') + Input;
	Append((mPending.isEmpty() ? QStringLiteral(">>> ") : QStringLiteral("... ")) + Input + QLatin1Char('\n'));
	mInput->clear();
	SetBusy(true);
	if (!mNamespace)
	{
		try
		{
			mNamespace = Runtime->CreateNamespace(QStringLiteral("__console__"));
			lcPythonRuntime::ExecutionResult Init = Runtime->Execute(QStringLiteral("import leocad"), QStringLiteral("<console>"), mNamespace, {}, {});
			if (!Init.Succeeded)
				Append(Init.Error + QLatin1Char('\n'));
		}
		catch (const std::exception& Exception)
		{
			Append(QString::fromUtf8(Exception.what()) + QLatin1Char('\n'));
		}
	}

	if (mNamespace)
	{
		const auto Output = [this](const QString& Text) { Append(Text); };
		const lcPythonRuntime::ExecutionResult Result = Runtime->ExecuteInteractive(Source, mNamespace, Output, Output);
		if (Result.Incomplete)
			mPending = Source;
		else
		{
			mPending.clear();
			if (!Result.Error.isEmpty())
				Append(Result.Error + QLatin1Char('\n'));
			if (Result.IsSystemExit)
				Append(tr("SystemExit (%1)\n").arg(Result.ExitCode));
			RememberCommand(Source);
		}
	}
	SetBusy(false);
	UpdatePrompt();
	mInput->setFocus();
}

void lcPythonDockWidget::Reset()
{
	lcPythonRuntime* Runtime = gApplication->GetPythonRuntime();
	if (mBusy || !Runtime || Runtime->IsExecuting())
		return;

	if (mNamespace)
		Runtime->DestroyNamespace(mNamespace);
	mNamespace = 0;
	mPending.clear();
	mHistoryIndex = mHistory.size();
	mDraft.clear();
	mInput->clear();
	UpdatePrompt();
	Append(tr("Console variables cleared.\n"));
}

void lcPythonDockWidget::RunScript()
{
	lcPythonRuntime* Runtime = gApplication->GetPythonRuntime();
	if (mBusy || !Runtime || Runtime->IsExecuting())
		return;

	SetBusy(true);
	const QString Path = QFileDialog::getOpenFileName(this, tr("Run Trusted Python Script"), QString(), tr("Python Scripts (*.py);;All Files (*)"));
	SetBusy(false);
	if (!Path.isEmpty())
		RunScriptFile(Path, QStringList());
}

void lcPythonDockWidget::RunScriptFile(const QString& Path, const QStringList& Arguments)
{
	lcPythonRuntime* Runtime = gApplication->GetPythonRuntime();
	if (mBusy || !Runtime || Runtime->IsExecuting())
		return;

	QFile File(Path);
	if (!File.open(QIODevice::ReadOnly))
	{
		QMessageBox::warning(this, tr("Run Python Script"), File.errorString());
		return;
	}

	QByteArray Bytes = File.readAll();
	if (Bytes.startsWith("\xEF\xBB\xBF"))
		Bytes.remove(0, 3);
	if (File.error() != QFile::NoError)
	{
		QMessageBox::warning(this, tr("Run Python Script"), File.errorString());
		return;
	}

	const QString Source = QString::fromUtf8(Bytes);
	if (Source.toUtf8() != Bytes)
	{
		QMessageBox::warning(this, tr("Run Python Script"), tr("Scripts must be UTF-8 encoded."));
		return;
	}

	show();
	raise();
	Append(tr("Running %1\n").arg(Path));
	SetBusy(true);
	const auto Output = [this](const QString& Text) { Append(Text); };
	const lcPythonRuntime::ExecutionResult Result = Runtime->Execute(Source, Path, QStringLiteral("__main__"), Arguments, Output, Output);
	if (!Result.Error.isEmpty())
		Append(Result.Error + QLatin1Char('\n'));
	if (Result.IsSystemExit)
		Append(tr("SystemExit (%1)\n").arg(Result.ExitCode));
	SetBusy(false);
}
