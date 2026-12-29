#pragma once

#include "lc_bricklink.h"

namespace Ui {
class lcBrickLinkDialog;
}

// Shows the parts that can't be ordered as they are before a Wanted List is exported.
class lcBrickLinkDialog : public QDialog
{
	Q_OBJECT

public:
	// Returned by exec() if the user wants to change the pieces in GetSelectedPieces() instead.
	static constexpr int SelectPieces = QDialog::Accepted + 1;

	// The model can change while the dialog is open. If it gets a function that checks the model again, it shows the new problems instead of closing with a
	// result that the user didn't see.
	lcBrickLinkDialog(QWidget* Parent, const lcBrickLinkReport& Report, const std::function<lcBrickLinkReport()>& GetReport = nullptr);
	virtual ~lcBrickLinkDialog();

	// Returns the pieces of the model with the problems in the selected rows, or with any problem if nothing is selected.
	std::vector<lcObjectId> GetSelectedPieces() const;

	void done(int Result) override;

private:
	void ShowReport();
	void AddIssues();

	// Returns everything of a report that the dialog shows or selects, which can still be compared after the parts of the project are gone.
	static QStringList GetContents(const lcBrickLinkReport& Report);

	lcBrickLinkReport mReport; // The parts are only valid while the report is new.
	QStringList mContents;
	std::function<lcBrickLinkReport()> mGetReport;
	QPushButton* mExportButton;
	QPushButton* mSelectButton;
	Ui::lcBrickLinkDialog* ui;
};
