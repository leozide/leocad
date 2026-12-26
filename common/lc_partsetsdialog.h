#pragma once

class lcPieceData;

namespace Ui {
class lcPartSetsDialog;
}

// Shows the sets that the parts library knows for a part.
class lcPartSetsDialog : public QDialog
{
	Q_OBJECT

public:
	lcPartSetsDialog(QWidget* Parent, const lcPieceData* PieceData);
	virtual ~lcPartSetsDialog();

private:
	void Copy() const;

	Ui::lcPartSetsDialog* ui;
};
