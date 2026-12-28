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

	// Shows a modal dialog and returns at once. It can be opened by the menu of a view, which MCP clients can close with the project while the dialog is open.
	static void Open(QWidget* Parent, const lcPieceData* PieceData);

private:
	void Copy() const;

	Ui::lcPartSetsDialog* ui;
};
