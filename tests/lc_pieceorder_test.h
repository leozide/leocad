#pragma once

// Integration tests for the order of the pieces in a model, run by the model instance test executable.
class lcPieceOrderTests : public QObject
{
	Q_OBJECT

private slots:
	void PieceOrderLoad();
	void PieceOrderChanges();
	void PieceOrderEdits();
	void PieceOrderPaste();
	void PieceOrderMerge();
	void PieceOrderSubmodels();
	void PieceOrderReplaceContents();
	void PieceOrderHideStep();
	void PieceOrderTimelineLimit();
	void PieceOrderRemoveLaterStep();
	void PieceListFind();
	void PieceOrderRandomChanges_data();
	void PieceOrderRandomChanges();
};
