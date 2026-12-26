#pragma once

#include "lc_math.h"

class lcStepSuggestion;

namespace Ui {
class lcStepSuggestionDialog;
}

// Shows the steps that are suggested for a model. Doesn't change it.
class lcStepSuggestionDialog : public QDialog
{
	Q_OBJECT

public:
	// Shows a message if there can't be a suggestion for the model, then HasSteps() returns false.
	lcStepSuggestionDialog(QWidget* Parent, const lcModel* Model);
	virtual ~lcStepSuggestionDialog();

	bool HasSteps() const
	{
		return mSuggestion != nullptr;
	}

	// The step of each piece, in the order of the model.
	const std::vector<lcStep>& GetSteps() const;

private slots:
	void UpdateSteps();

private:
	// The last values are used the next time.
	struct lcOptions
	{
		int MaxPieces = 8;
		bool UseConnections = true;
	};

	void UpdateList();
	QString GetReportText() const;

	const lcModel* const mModel;
	std::unique_ptr<lcStepSuggestion> mSuggestion;
	Ui::lcStepSuggestionDialog* ui;

	static lcOptions mOptions;
};
