#include "lc_global.h"
#include "lc_instructions.h"
#include "lc_instructionslayout.h"
#include "lc_model.h"
#include "lc_partimages.h"
#include "lc_piecedata.h"
#include "camera.h"
#include "piece.h"
#include "project.h"

constexpr double lcInstructionsPointsPerMillimeter = 72.0 / 25.4;
constexpr double lcInstructionsFooterHeight = 16.0;
constexpr int lcInstructionsFooterFontSize = 9;
constexpr double lcInstructionsPartScale = 0.45; // Points for each unit.
constexpr double lcInstructionsMaxPartSize = 130.0;
constexpr double lcInstructionsMaxPartsHeight = 0.4; // Of the height of a step.
constexpr double lcInstructionsMaxPartsHeightPage = 0.6; // If the step already has a page of its own.
constexpr double lcInstructionsNumberFontSize = 36.0;
constexpr double lcInstructionsTitleFontSize = 20.0;
constexpr double lcInstructionsCountFontSize = 11.0;
constexpr double lcInstructionsNameFontSize = 7.0;
constexpr double lcInstructionsPictureBorder = lcInstructionsOutlineWidth * 2.0 + 3.0;
constexpr float lcInstructionsMaxStepScale = 2.0f; // Of the one that fits the complete model.

static QSizeF lcGetTextSize(const QString& Text, int FontSize, bool Bold)
{
	const QFontMetricsF Metrics(lcInstructions::GetFont(FontSize, Bold));

	// Other devices can need a little more room.
	return QSizeF(Metrics.boundingRect(Text).width() + FontSize * 0.3, qMax(Metrics.height(), FontSize * 1.1));
}

static lcInstructionsItem lcMakeTextItem(const QRectF& Rect, const QString& Text, int FontSize, bool Bold, Qt::Alignment Alignment)
{
	lcInstructionsItem Item;

	Item.Type = lcInstructionsItemType::Text;
	Item.Rect = Rect;
	Item.Text = Text;
	Item.FontSize = FontSize;
	Item.Bold = Bold;
	Item.Alignment = Alignment;

	return Item;
}

static QString lcGetModelTitle(const lcModel* Model)
{
	const QString Name = Model->GetFileName();
	const QString Suffix = QFileInfo(Name).suffix().toLower();

	return Suffix == QLatin1String("ldr") || Suffix == QLatin1String("mpd") || Suffix == QLatin1String("dat") ? Name.left(Name.size() - Suffix.size() - 1) : Name;
}

static QString lcGetPartName(const lcPieceData* PieceData)
{
	if (PieceData->IsModel())
		return lcGetModelTitle(PieceData->GetModel());

	const QString Name = QString::fromLatin1(PieceData->mFileName);

	return Name.endsWith(QLatin1String(".dat"), Qt::CaseInsensitive) ? Name.left(Name.size() - 4) : Name;
}

lcInstructions::lcInstructions(Project* Project)
	: mProject(Project)
{
	Update();
}

QFont lcInstructions::GetFont(int Size, bool Bold)
{
	QFont Font(QLatin1String("Arial"));

	// Pages are drawn in points, so that these are not pixels. Hinting would change the size of the text with the resolution.
	Font.setStyleHint(QFont::SansSerif);
	Font.setPixelSize(Size);
	Font.setBold(Bold);
	Font.setHintingPreference(QFont::PreferNoHinting);

	return Font;
}

QSizeF lcInstructions::GetPageSize() const
{
	return QSizeF(mSettings.Width, mSettings.Height) * lcInstructionsPointsPerMillimeter;
}

size_t lcInstructions::FindPage(const lcModel* Model, lcStep Step) const
{
	size_t ModelPage = 0;

	for (size_t PageIndex = 0; PageIndex < mPages.size(); PageIndex++)
	{
		for (const lcInstructionsStep& PageStep : mPages[PageIndex].Steps)
		{
			if (PageStep.Model != Model)
				continue;

			if (PageStep.Step >= Step)
				return PageIndex;

			ModelPage = PageIndex;
		}
	}

	return ModelPage;
}

QByteArray lcInstructions::GetPageKey(size_t PageIndex) const
{
	const lcInstructionsPage& Page = mPages[PageIndex];
	QByteArray Key;
	QDataStream Stream(&Key, QIODevice::WriteOnly);

	Stream << GetPageSize() << mSettings.Highlight;

	for (const lcInstructionsStep& Step : Page.Steps)
	{
		Stream << reinterpret_cast<quint64>(Step.Model) << Step.Step << Step.FirstStep << Step.FirstOfModel;
		Stream << Step.View.Latitude << Step.View.Longitude << Step.View.Roll << Step.View.Zoom;
	}

	for (const lcInstructionsItem& Item : Page.Items)
	{
		Stream << static_cast<int>(Item.Type) << Item.Rect << reinterpret_cast<quint64>(Item.PieceData) << Item.ColorIndex;
		Stream << Item.Text << Item.FontSize << Item.Bold << Item.Gray << static_cast<int>(Item.Alignment);
	}

	return QCryptographicHash::hash(Key, QCryptographicHash::Sha1);
}

void lcInstructions::Update()
{
	mPages.clear();
	mAddedModels.clear();
	mModelPages.clear();
	mEmptyStepCount = 0;

	lcModel* const Model = mProject->GetMainModel();

	if (!Model)
		return;

	// The size of a part isn't known before it's loaded.
	Model->WaitForAssets();

	mSettings = Model->GetInstructionsData().mSettings;

	SetupPages();
	AddModel(Model, 1);

	if (mSettings.BillOfMaterials)
	{
		lcPartsList PartsList;

		Model->GetPartsList(gDefaultColor, true, false, PartsList);
		AddPartsPages(tr("Parts List"), GetParts(PartsList), true);
	}

	AddPageNumbers();
}

std::vector<lcInstructionsPart> lcInstructions::GetParts(const lcPartsList& PartsList) const
{
	std::vector<lcInstructionsPart> Parts;

	for (const lcPartImage& Image : lcGetPartImages(PartsList, true))
		Parts.push_back(lcInstructionsPart{ Image.PieceData, Image.ColorIndex, Image.Count });

	return Parts;
}

// The product can be very large if submodels are nested.
static int lcMultiplyCounts(int First, int Second)
{
	return static_cast<int>(qMin(static_cast<qint64>(First) * Second, static_cast<qint64>(std::numeric_limits<int>::max())));
}

// Adds the steps of a model, with the ones of each submodel before the step that uses it first.
void lcInstructions::AddModel(lcModel* Model, int Multiplier)
{
	mAddedModels.insert(Model);

	for (lcInstructionsStep& Step : GetModelSteps(Model, Multiplier))
	{
		for (const lcInstructionsSubModel& SubModel : Step.SubModels)
			if (mAddedModels.find(SubModel.Model) == mAddedModels.end())
				AddModel(SubModel.Model, lcMultiplyCounts(SubModel.Count, Multiplier));

		AddStep(std::move(Step));
	}
}

// Returns the steps that are shown, without the ones of submodels.
std::vector<lcInstructionsStep> lcInstructions::GetModelSteps(lcModel* Model, int Multiplier)
{
	std::vector<lcInstructionsStep> Steps;
	std::map<lcStep, std::vector<const lcPiece*>> StepPieces;
	std::set<lcStep> ChangedSteps;
	bool Animated = false;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
	{
		if (Piece->IsHidden())
			continue;

		StepPieces[Piece->GetStepShow()].push_back(Piece.get());

		if (Piece->GetStepHide() != LC_STEP_MAX)
			ChangedSteps.insert(Piece->GetStepHide());

		// Pieces with key frames can move in any step.
		Animated |= Piece->GetLastStep() > Piece->GetStepShow() && Piece->GetStepHide() == LC_STEP_MAX;
	}

	if (StepPieces.empty())
		return Steps;

	const lcInstructionsModelData& Data = Model->GetInstructionsData();
	const lcStep LastStep = StepPieces.rbegin()->first;
	const lcStep EndStep = Animated || !ChangedSteps.empty() ? qMax(Model->GetLastStep(), LastStep) : LastStep;
	lcStep FirstStep = 1;
	int Number = 1;
	bool PageBreak = false;

	for (lcStep Step = 1; Step <= EndStep; Step++)
	{
		const lcInstructionsStepData StepData = Data.GetStep(Step);
		const bool Changed = StepPieces.find(Step) != StepPieces.end() || ChangedSteps.find(Step) != ChangedSteps.end() || StepData.View || Animated;

		PageBreak |= StepData.PageBreak;

		// The last pieces must be shown somewhere.
		if ((StepData.Hidden && Step != LastStep) || !Changed)
		{
			if (!StepData.Hidden)
				mEmptyStepCount++;

			continue;
		}

		lcInstructionsStep InstructionsStep;
		lcPartsList PartsList;
		std::map<const lcModel*, size_t> SubModelIndices;

		for (auto StepIt = StepPieces.lower_bound(FirstStep); StepIt != StepPieces.end() && StepIt->first <= Step; ++StepIt)
		{
			for (const lcPiece* const Piece : StepIt->second)
			{
				const int ColorIndex = Piece->GetColorIndex();

				Piece->mPieceData->GetPartsList(ColorIndex != gDefaultColor ? ColorIndex : static_cast<int>(gDefaultColor), false, true, PartsList);

				if (!Piece->mPieceData->IsModel())
					continue;

				lcModel* const SubModel = Piece->mPieceData->GetModel();

				if (SubModel->IsInlinePart())
					continue;

				const auto [SubModelIndex, NewSubModel] = SubModelIndices.emplace(SubModel, InstructionsStep.SubModels.size());

				if (NewSubModel)
					InstructionsStep.SubModels.push_back(lcInstructionsSubModel{ SubModel, 1 });
				else
					InstructionsStep.SubModels[SubModelIndex->second].Count++;
			}
		}

		InstructionsStep.Model = Model;
		InstructionsStep.Step = Step;
		InstructionsStep.FirstStep = FirstStep;
		InstructionsStep.Number = Number;
		InstructionsStep.Multiplier = Multiplier;
		InstructionsStep.FirstOfModel = Number == 1;
		InstructionsStep.PageBreak = PageBreak;
		InstructionsStep.View = Data.GetView(Step);
		InstructionsStep.Parts = GetParts(PartsList);

		Steps.push_back(std::move(InstructionsStep));

		FirstStep = Step + 1;
		PageBreak = false;
		Number++;
	}

	return Steps;
}

static lcInstructionsExtents lcGetInstructionsExtents(const std::vector<lcVector3>& Points, const lcMatrix44& ViewMatrix)
{
	lcInstructionsExtents Extents;

	for (const lcVector3& Point : Points)
	{
		const lcVector3 ViewPoint = lcMul31(Point, ViewMatrix);

		Extents.MinX = qMin(Extents.MinX, ViewPoint.x);
		Extents.MinY = qMin(Extents.MinY, ViewPoint.y);
		Extents.MinZ = qMin(Extents.MinZ, ViewPoint.z);
		Extents.MaxX = qMax(Extents.MaxX, ViewPoint.x);
		Extents.MaxY = qMax(Extents.MaxY, ViewPoint.y);
		Extents.MaxZ = qMax(Extents.MaxZ, ViewPoint.z);
	}

	return Extents;
}

lcInstructionsStepFit lcInstructions::GetStepFit(const lcInstructionsStep& Step, const std::vector<lcVector3>& ModelPoints)
{
	const QSizeF Border(lcInstructionsPictureBorder, lcInstructionsPictureBorder);
	const QSizeF FitSize = Step.ImageRect.size() - Border;
	lcInstructionsStepFit Fit;

	if (FitSize.width() < 1.0 || FitSize.height() < 1.0)
		return Fit;

	// The direction only, the position doesn't matter for an orthographic camera.
	lcCamera Camera(true);

	Camera.SetProjection(lcCameraProjection::Orthographic);
	Camera.SetAngles(Step.View.Latitude, Step.View.Longitude, 1.0f);

	Fit.Front = lcNormalize(Camera.mPosition - Camera.mTargetPosition);
	Fit.Up = lcMul(Camera.mUpVector, lcMatrix33FromAxisAngle(Fit.Front, Step.View.Roll * LC_DTOR));

	const lcMatrix44 ViewMatrix = lcMatrix44LookAt(Fit.Front, lcVector3(0.0f, 0.0f, 0.0f), Fit.Up);

	Fit.Extents = lcGetInstructionsExtents(Step.Model->GetStepBoundingBoxPoints(Step.Step), ViewMatrix);

	if (!Fit.Extents.IsValid())
		return Fit;

	const lcInstructionsExtents ModelExtents = lcGetInstructionsExtents(ModelPoints, ViewMatrix);

	Fit.Scale = Fit.Extents.GetScale(FitSize);

	if (ModelExtents.IsValid())
		Fit.Scale = qMin(Fit.Scale, static_cast<double>(ModelExtents.GetScale(FitSize) * lcInstructionsMaxStepScale));

	Fit.Scale *= Step.View.Zoom;
	Fit.Size = (QSizeF(Fit.Extents.MaxX - Fit.Extents.MinX, Fit.Extents.MaxY - Fit.Extents.MinY) * Fit.Scale + Border).boundedTo(Step.ImageRect.size());

	return Fit;
}

void lcInstructions::SetupPages()
{
	const QSizeF PageSize = GetPageSize();

	mArea = QRectF(QPointF(0.0, 0.0), PageSize).adjusted(mSettings.MarginLeft * lcInstructionsPointsPerMillimeter, mSettings.MarginTop * lcInstructionsPointsPerMillimeter,
		-mSettings.MarginRight * lcInstructionsPointsPerMillimeter, -mSettings.MarginBottom * lcInstructionsPointsPerMillimeter);
	mArea.setHeight(mArea.height() - qMin(lcInstructionsFooterHeight, mArea.height() / 4.0));
	mCells = lcGetInstructionsCells(mArea, mSettings.Rows, mSettings.Columns, mSettings.Vertical);
	mScale = qBound(0.35, qMin(mCells.front().width() / 400.0, mCells.front().height() / 500.0), 1.0);
	mUsedCells = 0;
	mLastModel = nullptr;
}

void lcInstructions::AddStep(lcInstructionsStep Step)
{
	const int NumberFontSize = qRound(lcInstructionsNumberFontSize * mScale);
	const int TitleFontSize = qRound(lcInstructionsTitleFontSize * mScale);
	const QString Number = QString::number(Step.Number);
	const bool HasTitle = Step.FirstOfModel && Step.Model != mProject->GetMainModel();
	lcInstructionsCellContent Content;

	if (HasTitle)
		Content.TitleHeight = lcGetTextSize(QLatin1String("X"), TitleFontSize, true).height() + 6.0 * mScale;

	if (mSettings.StepNumber)
		Content.Number = lcGetTextSize(Number, NumberFontSize, true);

	if (mSettings.PartsList)
		Content.Parts = GetPartSizes(Step.Parts, false);

	bool NewPage = mPages.empty() || mPages.back().Steps.empty() || mUsedCells >= mCells.size() || Step.PageBreak || mPages.back().Steps.back().Model != Step.Model;
	QRectF Cell = mCells[NewPage ? 0 : mUsedCells];
	lcInstructionsCellLayout Layout = lcLayoutInstructionsCell(Cell, Content, lcInstructionsMaxPartsHeight);

	if (!Layout.Complete)
	{
		Cell = mArea;
		NewPage = true;
		Layout = lcLayoutInstructionsCell(Cell, Content, lcInstructionsMaxPartsHeight);

		if (!Layout.Complete)
			Layout = lcLayoutInstructionsCell(Cell, Content, lcInstructionsMaxPartsHeightPage);

		if (!Layout.Complete)
		{
			if (HasTitle)
				mModelPages.emplace(Step.Model, mPages.size());

			AddPartsPages(tr("Parts for Step %1").arg(Number), Step.Parts, false);

			Content.Parts.clear();
			Layout = lcLayoutInstructionsCell(Cell, Content, lcInstructionsMaxPartsHeight);
		}
	}

	if (NewPage)
	{
		mPages.emplace_back();
		mUsedCells = 0;
	}

	lcInstructionsPage& Page = mPages.back();

	mUsedCells = Cell == mArea ? mCells.size() : mUsedCells + 1;

	if (HasTitle)
	{
		mModelPages.emplace(Step.Model, mPages.size() - 1);

		const QString Title = lcGetModelTitle(Step.Model);

		Page.Items.push_back(lcMakeTextItem(Layout.Title, Step.Multiplier > 1 ? QString::number(Step.Multiplier) + QChar(0x00d7) + QLatin1Char(' ') + Title : Title, TitleFontSize, true, Qt::AlignLeft | Qt::AlignTop));
	}

	Step.Rect = Cell;
	Step.ImageRect = Layout.Image;

	lcInstructionsItem Image;

	Image.Type = lcInstructionsItemType::StepImage;
	Image.Rect = Layout.Image;
	Image.StepIndex = Page.Steps.size();
	Page.Items.push_back(Image);

	if (!Layout.Number.isEmpty())
		Page.Items.push_back(lcMakeTextItem(Layout.Number, Number, NumberFontSize, true, Qt::AlignLeft | Qt::AlignTop));

	if (!Layout.Parts.empty())
	{
		lcInstructionsItem Box;

		Box.Type = lcInstructionsItemType::Box;
		Box.Rect = Layout.PartsBox;
		Page.Items.push_back(Box);

		AddParts(Page, Step.Parts, 0, Layout.Parts, false);
	}

	mLastModel = Step.Model;
	Page.Steps.push_back(std::move(Step));
}

QString lcInstructions::GetPartText(const lcInstructionsPart& Part) const
{
	const QString Count = QString::number(Part.Count) + QChar(0x00d7);

	if (!Part.PieceData->IsModel())
		return Count;

	const auto ModelPage = mModelPages.find(Part.PieceData->GetModel());

	// The step comes right after the pages of the submodel.
	if (ModelPage == mModelPages.end() || ModelPage->first == mLastModel)
		return Count;

	return tr("%1 (page %2)").arg(Count, QString::number(ModelPage->second + 1));
}

std::vector<lcInstructionsPartSize> lcInstructions::GetPartSizes(const std::vector<lcInstructionsPart>& Parts, bool AddNames) const
{
	const int CountFontSize = qMax(qRound(lcInstructionsCountFontSize * mScale), 6);
	const int NameFontSize = qMax(qRound(lcInstructionsNameFontSize * mScale), 5);
	const double MaxSize = lcInstructionsMaxPartSize * mScale;
	std::vector<lcInstructionsPartSize> Sizes;

	for (const lcInstructionsPart& Part : Parts)
	{
		QSizeF Image = lcGetPartImageSize(Part.PieceData) * lcInstructionsPartScale * mScale;
		QSizeF Text = lcGetTextSize(GetPartText(Part), CountFontSize, true);

		if (Image.width() > MaxSize || Image.height() > MaxSize)
			Image.scale(MaxSize, MaxSize, Qt::KeepAspectRatio);

		if (AddNames)
		{
			const QSizeF Name = lcGetTextSize(lcGetPartName(Part.PieceData), NameFontSize, false);

			Text = QSizeF(qMax(Text.width(), Name.width()), Text.height() + Name.height());
		}

		Sizes.push_back({ Image, Text });
	}

	return Sizes;
}

void lcInstructions::AddParts(lcInstructionsPage& Page, const std::vector<lcInstructionsPart>& Parts, size_t First, const std::vector<lcInstructionsPartRects>& Rects, bool AddNames) const
{
	const int CountFontSize = qMax(qRound(lcInstructionsCountFontSize * mScale), 6);
	const int NameFontSize = qMax(qRound(lcInstructionsNameFontSize * mScale), 5);

	for (size_t Index = 0; Index < Rects.size(); Index++)
	{
		const lcInstructionsPart& Part = Parts[First + Index];
		lcInstructionsItem Item;

		Item.Type = lcInstructionsItemType::Part;
		Item.Rect = Rects[Index].Image;
		Item.PieceData = Part.PieceData;
		Item.ColorIndex = Part.ColorIndex;

		Page.Items.push_back(Item);
		Page.Items.push_back(lcMakeTextItem(Rects[Index].Text, GetPartText(Part), CountFontSize, true, Qt::AlignHCenter | Qt::AlignTop));

		if (AddNames)
		{
			lcInstructionsItem Name = lcMakeTextItem(Rects[Index].Text, lcGetPartName(Part.PieceData), NameFontSize, false, Qt::AlignHCenter | Qt::AlignBottom);

			Name.Gray = true;
			Page.Items.push_back(Name);
		}
	}
}

// Adds as many pages as a list of parts needs.
void lcInstructions::AddPartsPages(const QString& Title, const std::vector<lcInstructionsPart>& Parts, bool AddNames)
{
	const int TitleFontSize = qRound(lcInstructionsTitleFontSize * mScale);
	const double TitleHeight = qMin(lcGetTextSize(Title, TitleFontSize, true).height() + 12.0 * mScale, mArea.height() / 4.0);
	const std::vector<lcInstructionsPartSize> Sizes = GetPartSizes(Parts, AddNames);
	const QRectF Area = mArea.adjusted(0.0, TitleHeight, 0.0, 0.0);
	size_t First = 0;

	while (First < Parts.size())
	{
		lcInstructionsPartsLayout Layout = lcLayoutInstructionsParts(Sizes, First, Area.size(), 1.0);

		for (lcInstructionsPartRects& Part : Layout.Parts)
		{
			Part.Image.translate(Area.topLeft());
			Part.Text.translate(Area.topLeft());
		}

		lcInstructionsPage Page;

		Page.Title = Title;
		Page.Items.push_back(lcMakeTextItem(QRectF(mArea.left(), mArea.top(), mArea.width(), TitleHeight), Title, TitleFontSize, true, Qt::AlignLeft | Qt::AlignTop));
		AddParts(Page, Parts, First, Layout.Parts, AddNames);

		First += Layout.Parts.size();
		mPages.push_back(std::move(Page));
	}
}

void lcInstructions::AddPageNumbers()
{
	const QRectF Footer(mArea.left(), mArea.bottom(), mArea.width(), qMin(lcInstructionsFooterHeight, mArea.height() / 3.0));
	const int FontSize = qMin(lcInstructionsFooterFontSize, qMax(qRound(Footer.height() * 0.7), 1));

	for (size_t PageIndex = 0; PageIndex < mPages.size(); PageIndex++)
	{
		lcInstructionsPage& Page = mPages[PageIndex];

		Page.Items.push_back(lcMakeTextItem(Footer, QString::number(PageIndex + 1), FontSize, false, Qt::AlignRight | Qt::AlignBottom));

		if (Page.Steps.empty() || Page.Steps.front().Model == mProject->GetMainModel())
			continue;

		// The title is only on the first page of a submodel.
		lcInstructionsItem Name = lcMakeTextItem(Footer, lcGetModelTitle(Page.Steps.front().Model), FontSize, false, Qt::AlignLeft | Qt::AlignBottom);

		Name.Gray = true;
		Page.Items.push_back(Name);
	}
}
