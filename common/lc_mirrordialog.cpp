#include "lc_global.h"
#include "lc_mirrordialog.h"
#include "ui_lc_mirrordialog.h"
#include "lc_qutils.h"

lcMirrorDialog::lcOptions lcMirrorDialog::mOptions;

lcMirrorDialog::lcMirrorDialog(QWidget* Parent, const lcMirrorDialogBounds& Bounds)
	: QDialog(Parent), mBounds(Bounds), ui(new Ui::lcMirrorDialog)
{
	ui->setupUi(this);
	lcSetupDialogHelp(this, ui->buttonBox);

	ui->direction->addItems({ tr("Left and right"), tr("Front and back"), tr("Up and down") });
	ui->direction->setCurrentIndex(mOptions.Direction);
	ui->coordinate->setValidator(new QDoubleValidator(ui->coordinate));
	ui->coordinate->setAccessibleName(tr("Coordinate"));
	ui->copy->setChecked(mOptions.Copy);

	UpdatePlanes();

	const int PlaneIndex = ui->plane->findData(static_cast<int>(mOptions.Plane));
	ui->plane->setCurrentIndex(qMax(PlaneIndex, 0));

	UpdateCoordinate();

	connect(ui->direction, qOverload<int>(&QComboBox::currentIndexChanged), this, &lcMirrorDialog::UpdatePlanes);
	connect(ui->plane, qOverload<int>(&QComboBox::currentIndexChanged), this, &lcMirrorDialog::UpdateCoordinate);
}

lcMirrorDialog::~lcMirrorDialog()
{
	delete ui;
}

lcMirrorDialog::lcPlane lcMirrorDialog::GetPlane() const
{
	return static_cast<lcPlane>(ui->plane->currentData().toInt());
}

void lcMirrorDialog::UpdatePlanes()
{
	const QStringList MinNames = { tr("Left side of the selection"), tr("Front of the selection"), tr("Bottom of the selection") };
	const QStringList MaxNames = { tr("Right side of the selection"), tr("Back of the selection"), tr("Top of the selection") };
	const int Direction = ui->direction->currentIndex();
	const QSignalBlocker Blocker(ui->plane);
	const QVariant Plane = ui->plane->currentData();

	ui->plane->clear();
	ui->plane->addItem(tr("Center of the selection"), static_cast<int>(lcPlane::Center));
	ui->plane->addItem(MinNames[Direction], static_cast<int>(lcPlane::Min));
	ui->plane->addItem(MaxNames[Direction], static_cast<int>(lcPlane::Max));

	if (mBounds.Focus)
		ui->plane->addItem(tr("Focused piece"), static_cast<int>(lcPlane::Focus));

	ui->plane->addItem(tr("Coordinate"), static_cast<int>(lcPlane::Coordinate));

	if (Plane.isValid())
		ui->plane->setCurrentIndex(ui->plane->findData(Plane));

	UpdateCoordinate();
}

// Shows where the mirror is, but it can only be changed if it isn't at one of the pieces.
void lcMirrorDialog::UpdateCoordinate()
{
	const int Direction = ui->direction->currentIndex();
	float Coordinate = mOptions.Coordinate;

	switch (GetPlane())
	{
	case lcPlane::Center:
		Coordinate = mBounds.Center[Direction];
		break;

	case lcPlane::Min:
		Coordinate = mBounds.Min[Direction];
		break;

	case lcPlane::Max:
		Coordinate = mBounds.Max[Direction];
		break;

	case lcPlane::Focus:
		Coordinate = mBounds.Focus ? mBounds.Focus.value()[Direction] : 0.0f;
		break;

	case lcPlane::Coordinate:
		break;
	}

	ui->coordinate->setText(lcFormatFloatLocalized(Coordinate, locale()));
	ui->coordinate->setEnabled(GetPlane() == lcPlane::Coordinate);
}

void lcMirrorDialog::accept()
{
	const int Direction = ui->direction->currentIndex();
	const std::optional<float> Coordinate = lcParseFloatLocalized(ui->coordinate->text(), ui->coordinate->validator()->locale());

	if (!Coordinate || !ui->coordinate->hasAcceptableInput())
	{
		QMessageBox::information(this, windowTitle(), tr("Please enter a valid value for '%1'.").arg(ui->coordinate->accessibleName()));
		ui->coordinate->setFocus();
		return;
	}

	if (GetPlane() == lcPlane::Center && ui->copy->isChecked())
	{
		QMessageBox::information(this, windowTitle(), tr("The copies would be inside of the original pieces. Choose another place for the mirror, or don't keep the original pieces."));
		ui->plane->setFocus();
		return;
	}

	mNormal = lcVector3(0.0f, 0.0f, 0.0f);
	mNormal[Direction] = 1.0f;
	mPoint = lcVector3(0.0f, 0.0f, 0.0f);
	mPoint[Direction] = Coordinate.value();
	mCopy = ui->copy->isChecked();

	mOptions.Direction = Direction;
	mOptions.Plane = GetPlane();
	mOptions.Copy = mCopy;

	if (GetPlane() == lcPlane::Coordinate)
		mOptions.Coordinate = Coordinate.value();

	QDialog::accept();
}
