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

	lcBrickLinkDialog(QWidget* Parent, const lcBrickLinkReport& Report);
	virtual ~lcBrickLinkDialog();

	// Returns the pieces of the model with the problems in the selected rows, or with any problem if nothing is selected.
	std::vector<lcObjectId> GetSelectedPieces() const;

private:
	void AddIssues();

	const lcBrickLinkReport& mReport;
	Ui::lcBrickLinkDialog* ui;
};
