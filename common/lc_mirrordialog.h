#pragma once

#include "lc_math.h"

namespace Ui {
class lcMirrorDialog;
}

// Places of the selected pieces that can be used for the mirror.
struct lcMirrorDialogBounds
{
	lcVector3 Min;
	lcVector3 Max;
	lcVector3 Center;
	std::optional<lcVector3> Focus;
};

class lcMirrorDialog : public QDialog
{
	Q_OBJECT

public:
	lcMirrorDialog(QWidget* Parent, const lcMirrorDialogBounds& Bounds);
	virtual ~lcMirrorDialog();

	lcVector3 mNormal = lcVector3(1.0f, 0.0f, 0.0f);
	lcVector3 mPoint = lcVector3(0.0f, 0.0f, 0.0f);
	bool mCopy = false;

public slots:
	void accept() override;

private slots:
	void UpdatePlanes();
	void UpdateCoordinate();

private:
	enum class lcPlane
	{
		Center,
		Min,
		Max,
		Focus,
		Coordinate
	};

	// The last values are used the next time.
	struct lcOptions
	{
		int Direction = 0;
		lcPlane Plane = lcPlane::Max;
		float Coordinate = 0.0f;
		bool Copy = true;
	};

	lcPlane GetPlane() const;

	const lcMirrorDialogBounds mBounds;
	Ui::lcMirrorDialog* ui;

	static lcOptions mOptions;
};
