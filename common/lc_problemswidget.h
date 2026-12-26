#pragma once

class lcProblemChecker;
struct lcProblem;
struct lcProblemSet;

// Lists the problems that lcProblemChecker found, and selects their pieces.
class lcProblemsWidget : public QWidget
{
	Q_OBJECT

public:
	lcProblemsWidget(QWidget* Parent, lcProblemChecker* Checker);

public slots:
	void Update();

protected slots:
	void SelectPieces();
	void CheckNow();

protected:
	void showEvent(QShowEvent* ShowEvent) override;
	void AddProblem(const lcProblem& Problem, const lcModel* Model);

	// The timeline takes a long time to select many pieces.
	static constexpr size_t mMaxSelectedPieces = 500;

	lcProblemChecker* const mChecker;
	QLabel* mSummary = nullptr;
	QTreeWidget* mTree = nullptr;
	QLabel* mDescription = nullptr;
	QPushButton* mSelectButton = nullptr;
	QPushButton* mCheckButton = nullptr;
	std::shared_ptr<const lcProblemSet> mProblems; // The ones in the list.
};
