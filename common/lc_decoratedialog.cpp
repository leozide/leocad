#include "lc_global.h"
#include "lc_decoratedialog.h"
#include "ui_lc_decoratedialog.h"
#include "lc_colors.h"
#include "lc_imagereader.h"
#include "lc_library.h"
#include "lc_model.h"
#include "lc_piecedata.h"
#include "lc_previewwidget.h"
#include "lc_qutils.h"
#include "lc_viewwidget.h"
#include "project.h"

QString lcDecorateDialog::mLastFolder;

lcDecorateDialog::lcDecorateDialog(QWidget* Parent, std::vector<std::pair<const lcPieceData*, int>> Parts)
	: QDialog(Parent), mParts(std::move(Parts)), ui(new Ui::lcDecorateDialog)
{
	ui->setupUi(this);
	lcSetupDialogHelp(this, ui->buttonBox);

	mPreview = new lcPreview();

	lcViewWidget* const ViewWidget = new lcViewWidget(ui->previewFrame, mPreview);
	ViewWidget->setAccessibleName(tr("Preview"));
	ViewWidget->setToolTip(tr("Preview of the part with the picture."));
	ViewWidget->setWhatsThis(tr("<p><b>Preview</b></p><p>Shows the part with the picture. Drag with the mouse to turn it.</p>"));
	ViewWidget->setMinimumSize(360, 300);
	ui->previewLayout->addWidget(ViewWidget);

	for (const std::pair<const lcPieceData*, int>& Part : mParts)
		ui->part->addItem(QString::fromLatin1("%1 (%2)").arg(QString::fromLatin1(Part.first->m_strDescription).simplified(), QLatin1String(Part.first->mFileName)));

	ui->fit->addItem(tr("Show the whole picture"), static_cast<int>(lcDecorationFit::Contain));
	ui->fit->addItem(tr("Cover the face"), static_cast<int>(lcDecorationFit::Cover));
	ui->fit->addItem(tr("Stretch to the face"), static_cast<int>(lcDecorationFit::Stretch));

	ui->positionY->setAccessibleName(tr("Vertical position"));
	ui->message->setTextFormat(Qt::PlainText);

	mPreviewTimer.setSingleShot(true);
	mPreviewTimer.setInterval(100);

	connect(&mPreviewTimer, &QTimer::timeout, this, &lcDecorateDialog::UpdatePreview);
	connect(ui->part, qOverload<int>(&QComboBox::currentIndexChanged), this, &lcDecorateDialog::UpdatePart);
	connect(ui->face, qOverload<int>(&QComboBox::currentIndexChanged), this, &lcDecorateDialog::UpdateFace);
	connect(ui->browse, &QPushButton::clicked, this, &lcDecorateDialog::BrowseClicked);
	connect(ui->fit, qOverload<int>(&QComboBox::currentIndexChanged), &mPreviewTimer, qOverload<>(&QTimer::start));

	for (QDoubleSpinBox* SpinBox : { ui->positionX, ui->positionY, ui->scale, ui->rotation })
		connect(SpinBox, qOverload<double>(&QDoubleSpinBox::valueChanged), &mPreviewTimer, qOverload<>(&QTimer::start));

	UpdatePart();
}

lcDecorateDialog::~lcDecorateDialog()
{
	// The preview uses the part of the project.
	mPreview->ClearPreview();
	mProject.reset();
	delete ui;
}

const lcPieceData* lcDecorateDialog::GetPieceData() const
{
	const size_t PartIndex = static_cast<size_t>(ui->part->currentIndex());

	return PartIndex < mParts.size() ? mParts[PartIndex].first : nullptr;
}

static QString lcGetFaceName(const QString& Id)
{
	const std::pair<const char*, QString> Names[] =
	{
		{ "front", lcDecorateDialog::tr("Front") }, { "back", lcDecorateDialog::tr("Back") }, { "left", lcDecorateDialog::tr("Left") },
		{ "right", lcDecorateDialog::tr("Right") }, { "top", lcDecorateDialog::tr("Top") }, { "bottom", lcDecorateDialog::tr("Bottom") }
	};

	for (const auto& [Direction, Name] : Names)
	{
		if (!Id.startsWith(QLatin1String(Direction)))
			continue;

		const QString Number = Id.mid(static_cast<int>(qstrlen(Direction)));

		return Number.isEmpty() ? Name : lcDecorateDialog::tr("%1, number %2").arg(Name, Number);
	}

	return Id;
}

void lcDecorateDialog::UpdatePart()
{
	const QSignalBlocker Blocker(ui->face);
	const auto FormatSize = [this](float Size) { return lcFormatFloatLocalized(roundf(Size * 10.0f) / 10.0f, locale()); };
	lcResult<lcPartDecorator> Decorator = lcPartDecorator::Open(lcGetPiecesLibrary(), GetPieceData());

	mDecorator.reset();
	ui->face->clear();
	ui->message->clear();

	if (!Decorator)
		ui->message->setText(Decorator.error());
	else
	{
		mDecorator.emplace(std::move(Decorator.value()));

		for (const lcPartFace& Face : mDecorator->GetFaces().Faces)
			ui->face->addItem(tr("%1 (%2 x %3)").arg(lcGetFaceName(Face.Id), FormatSize(Face.Width), FormatSize(Face.Height)), Face.Id);

		if (mDecorator->GetFaces().Faces.empty())
			ui->message->setText(tr("This part has no flat face for a picture. Curved faces and faces with studs can't be decorated."));
	}

	ui->face->setEnabled(ui->face->count() > 0);
	UpdateFace();
}

void lcDecorateDialog::UpdateFace()
{
	const int FaceIndex = ui->face->currentIndex();

	// Look at the face a bit from above and from the side, with the top of the picture up.
	if (mDecorator && FaceIndex >= 0)
	{
		const lcPartFace& Face = mDecorator->GetFaces().Faces[static_cast<size_t>(FaceIndex)];
		const lcVector3 Offset = fabsf(Face.Normal.y) < 0.95f ? (Face.Right + Face.Up) * 0.3f : Face.Up * (Face.Normal.y < 0.0f ? -0.5f : 0.5f);
		const lcVector3 Direction = lcNormalize(Face.Normal + Offset);

		mPreview->SetViewpoint(lcVector3LDrawToLeoCAD(Direction) * 1250.0f);
	}

	UpdatePreview();
}

lcDecoration lcDecorateDialog::GetDecoration() const
{
	lcDecoration Decoration;

	Decoration.Image = mImage;
	Decoration.Position = QPointF(ui->positionX->value() / 100.0, ui->positionY->value() / 100.0);
	Decoration.Fit = static_cast<lcDecorationFit>(ui->fit->currentData().toInt());
	Decoration.Scale = ui->scale->value() / 100.0;
	Decoration.Rotation = ui->rotation->value();
	Decoration.Title = ui->title->text();

	return Decoration;
}

void lcDecorateDialog::UpdatePreview()
{
	mPreviewTimer.stop();

	const std::unique_ptr<Project> PreviousProject = std::move(mProject);
	lcPieceData* PieceData = const_cast<lcPieceData*>(GetPieceData());
	bool Valid = false;

	if (mDecorator && ui->face->count() && !mImage.isNull())
	{
		const lcResult<lcDecoratedPart> Part = mDecorator->Create(ui->face->currentData().toString(), GetDecoration());

		mProject = std::make_unique<Project>(true);

		const lcResult<lcModel*> Model = Part ? mProject->AddDecoratedPart(Part.value(), false) : lcUnexpected(Part.error());

		Valid = Model.has_value();
		ui->message->setText(Valid ? QString() : Model.error());

		if (Valid)
			PieceData = Model.value()->GetPieceData();
	}

	ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(Valid);

	// The previous part is only removed when nothing shows it anymore.
	if (PieceData)
		mPreview->SetCurrentPiece(PieceData, lcGetColorCode(mParts[static_cast<size_t>(ui->part->currentIndex())].second));

	mPreview->Redraw();
}

lcResult<void> lcDecorateDialog::LoadPicture(const QString& FileName)
{
	QFile File(FileName);

	if (!File.open(QIODevice::ReadOnly))
		return lcUnexpected(tr("Could not open file '%1'.").arg(FileName));

	lcResult<QImage> Image = lcReadUntrustedImage(File);

	if (!Image)
		return lcUnexpected(tr("Could not read the picture '%1': %2").arg(QFileInfo(FileName).fileName(), Image.error()));

	mImage = std::move(Image.value());
	ui->fileName->setText(QDir::toNativeSeparators(FileName));
	mLastFolder = QFileInfo(FileName).absolutePath();
	UpdatePreview();

	return lcResult<void>();
}

void lcDecorateDialog::BrowseClicked()
{
	const QString FileName = QFileDialog::getOpenFileName(this, tr("Select Picture"), mLastFolder, tr("Pictures (*.png *.jpg *.jpeg)"));

	if (FileName.isEmpty())
		return;

	if (const lcResult<void> Result = LoadPicture(FileName); !Result)
		QMessageBox::warning(this, windowTitle(), Result.error());
}

void lcDecorateDialog::accept()
{
	if (!mDecorator || mImage.isNull())
		return;

	lcResult<lcDecoratedPart> Part = mDecorator->Create(ui->face->currentData().toString(), GetDecoration());

	if (!Part)
	{
		QMessageBox::warning(this, windowTitle(), Part.error());
		return;
	}

	mPart = std::move(Part.value());
	QDialog::accept();
}
