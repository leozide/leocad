#pragma once

class lcPythonConsoleInput;

class lcPythonDockWidget : public QDockWidget
{
	Q_OBJECT
public:
	explicit lcPythonDockWidget(QWidget* Parent);
	void RunScriptFile(const QString& Path, const QStringList& Arguments);

protected:
	bool eventFilter(QObject* Object, QEvent* Event) override;

private:
	void RunScript();
	void Submit();
	void Reset();
	void ShowConsoleMenu(const QPoint& Position);
	void Append(const QString& Text);
	void RememberCommand(const QString& Source);
	void SetBusy(bool Busy);
	void UpdatePrompt();
	bool HandleInputKey(QKeyEvent* Event);

	friend class lcPythonConsoleInput;

	QPlainTextEdit* mTranscript;
	lcPythonConsoleInput* mInput;
	QLabel* mPrompt;
	QAction* mRunAction;
	QAction* mResetAction;
	quint64 mNamespace = 0;
	QString mPending;
	std::deque<QString> mHistory;
	qsizetype mHistoryCharacters = 0;
	QString mDraft;
	int mDraftPosition = 0;
	size_t mHistoryIndex = 0;
	bool mBusy = false;
};
