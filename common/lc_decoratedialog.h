#pragma once

#include "lc_partdecorator.h"

class lcPreview;
class Project;

namespace Ui {
class lcDecorateDialog;
}

// Chooses a picture for a face of one of the parts, and shows the decorated part.
class lcDecorateDialog : public QDialog
{
	Q_OBJECT

public:
	// The parts must be in the library. Each one has the color for its preview.
	lcDecorateDialog(QWidget* Parent, std::vector<std::pair<const lcPieceData*, int>> Parts);
	virtual ~lcDecorateDialog();

	const lcPieceData* GetPieceData() const;

	const lcDecoratedPart& GetPart() const
	{
		return mPart;
	}

	lcResult<void> LoadPicture(const QString& FileName);

public slots:
	void accept() override;

private slots:
	void UpdatePart();
	void UpdateFace();
	void UpdatePreview();
	void BrowseClicked();

private:
	lcDecoration GetDecoration() const;

	const std::vector<std::pair<const lcPieceData*, int>> mParts;
	std::optional<lcPartDecorator> mDecorator;
	QImage mImage;
	lcDecoratedPart mPart;
	// The decorated part of the preview is in a project of its own, so nothing is left if the dialog is canceled.
	std::unique_ptr<Project> mProject;
	lcPreview* mPreview = nullptr;
	QTimer mPreviewTimer;
	Ui::lcDecorateDialog* ui;

	static QString mLastFolder;
};
