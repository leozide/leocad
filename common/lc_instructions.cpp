#include "lc_global.h"
#include "lc_instructions.h"
#include "lc_model.h"
#include "lc_partimages.h"
#include "lc_piecedata.h"
#include "camera.h"
#include "piece.h"
#include "project.h"

constexpr double lcInstructionsPointsPerMillimeter = 72.0 / 25.4;
constexpr double lcInstructionsFooterHeight = 16.0;
constexpr double lcInstructionsPrinterMargin = 5.0 * lcInstructionsPointsPerMillimeter; // Most printers can't print closer to the edges.
constexpr int lcInstructionsFooterFontSize = 9;
constexpr double lcInstructionsPartScale = 0.45; // Points for each unit.
constexpr double lcInstructionsMaxPartSize = 130.0;
constexpr double lcInstructionsMaxPartsHeight = 0.4; // Of the height of a step.
constexpr double lcInstructionsMaxPartsHeightPage = 0.6; // If the step already has a page of its own.
constexpr double lcInstructionsNumberFontSize = 36.0;
constexpr double lcInstructionsTitleFontSize = 20.0;
constexpr double lcInstructionsCountFontSize = 11.0;
constexpr double lcInstructionsNameFontSize = 7.0;
constexpr double lcInstructionsCalloutNumberFontSize = 18.0;
constexpr double lcInstructionsCalloutTitleFontSize = 12.0;
constexpr double lcInstructionsMinStepImageSize = 40.0;
constexpr int lcInstructionsMinNumberFontSize = 8;
constexpr double lcInstructionsMinOverlap = 1.0;
constexpr size_t lcInstructionsMaxIssues = 200;
constexpr double lcInstructionsCalloutPartScale = 0.8; // Of the parts of other steps.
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

static QString lcGetTitleWithCount(const lcModel* Model, int Count)
{
	const QString Title = lcGetModelTitle(Model);

	return Count > 1 ? QString::number(Count) + QChar(0x00d7) + QLatin1Char(' ') + Title : Title;
}

static int lcGetCalloutFontSize(double Size, double Scale)
{
	return qMax(qRound(Size * Scale), 7);
}

static lcInstructionsItem lcMakeStepImageItem(const QRectF& Rect, size_t StepIndex)
{
	lcInstructionsItem Item;

	Item.Type = lcInstructionsItemType::StepImage;
	Item.Rect = Rect;
	Item.StepIndex = StepIndex;

	return Item;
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

bool lcInstructions::HasSteps(const lcModel* Model) const
{
	return std::any_of(mPages.begin(), mPages.end(), [Model](const lcInstructionsPage& Page)
	{
		return std::any_of(Page.Steps.begin(), Page.Steps.end(), [Model](const lcInstructionsStep& Step) { return Step.Model == Model; });
	});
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

void lcInstructions::Clear()
{
	mPages.clear();
	mAddedModels.clear();
	mModelPages.clear();
	mCountedModels.clear();
	mCalloutSteps.clear();
	mIssues.clear();
	mEmptyStepCount = 0;
	mLastModel = nullptr;
}

void lcInstructions::Update()
{
	Clear();

	lcModel* const Model = mProject ? mProject->GetMainModel() : nullptr;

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
	CheckOverlaps();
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

	const auto AddSubModel = [this](const lcInstructionsSubModel& SubModel, int ParentCount)
	{
		if (mAddedModels.find(SubModel.Model) == mAddedModels.end())
			AddModel(SubModel.Model, lcMultiplyCounts(SubModel.Count, ParentCount));
	};
	lcStep LastStep = 0;

	for (lcInstructionsStep& Step : GetModelSteps(Model, Multiplier))
	{
		LastStep = Step.Step;
		FindCallouts(Step);

		for (const lcInstructionsSubModel& SubModel : Step.SubModels)
		{
			const auto Callout = std::find_if(Step.Callouts.begin(), Step.Callouts.end(), [&SubModel](const lcInstructionsCallout& Candidate) { return Candidate.Model == SubModel.Model; });

			if (Callout == Step.Callouts.end())
			{
				AddSubModel(SubModel, Multiplier);
				continue;
			}

			// There are no callouts in callouts.
			for (const lcInstructionsStep& CalloutStep : Callout->Steps)
				for (const lcInstructionsSubModel& CalloutSubModel : CalloutStep.SubModels)
					AddSubModel(CalloutSubModel, Callout->Count);
		}

		for (const lcInstructionsCallout& Callout : Step.Callouts)
			mAddedModels.insert(Callout.Model);

		AddStep(std::move(Step));
	}

	// Steps after the last piece aren't shown.
	for (auto DataIt = Model->GetInstructionsData().GetSteps().upper_bound(LastStep); DataIt != Model->GetInstructionsData().GetSteps().end() && DataIt->first <= Model->GetLastStep(); ++DataIt)
		for (const QString& Callout : DataIt->second.Callouts)
			AddIssue(Model, DataIt->first, tr("There is no callout for %1, because the step doesn't use it.").arg(Callout));
}

// Finds the submodels that are shown in a box next to the step. Keeps the reasons why others are not.
void lcInstructions::FindCallouts(lcInstructionsStep& Step)
{
	const std::map<lcStep, lcInstructionsStepData>& Steps = Step.Model->GetInstructionsData().GetSteps();

	for (auto DataIt = Steps.lower_bound(Step.FirstStep); DataIt != Steps.end() && DataIt->first <= Step.Step; ++DataIt)
	{
		for (const QString& Name : DataIt->second.Callouts)
		{
			const auto SubModel = std::find_if(Step.SubModels.begin(), Step.SubModels.end(), [&Name](const lcInstructionsSubModel& Candidate) { return Candidate.Model->GetFileName().compare(Name, Qt::CaseInsensitive) == 0; });

			if (SubModel == Step.SubModels.end())
			{
				AddIssue(Step.Model, DataIt->first, tr("There is no callout for %1, because the step doesn't use it.").arg(Name));
				continue;
			}

			// The steps that are left out can have the same ones.
			if (std::any_of(Step.Callouts.begin(), Step.Callouts.end(), [&SubModel](const lcInstructionsCallout& Candidate) { return Candidate.Model == SubModel->Model; }))
				continue;

			lcInstructionsCallout Callout;

			Callout.Model = SubModel->Model;
			Callout.Count = lcMultiplyCounts(SubModel->Count, Step.Multiplier);
			Callout.Steps = GetCalloutSteps(SubModel->Model);

			if (Callout.Steps.empty())
				AddIssue(Step.Model, Step.Step, tr("There is no callout for %1, because it has no visible pieces.").arg(Name));
			else if (Callout.Steps.size() > static_cast<size_t>(lcInstructionsMaxCalloutSteps))
				AddIssue(Step.Model, Step.Step, tr("%1 has %2 steps, but callouts can only have %3. It has pages of its own.").arg(Name, QString::number(Callout.Steps.size()), QString::number(lcInstructionsMaxCalloutSteps)));
			else
				Step.Callouts.push_back(std::move(Callout));
		}
	}

	while (!Step.Callouts.empty() && !LayoutStep(Step).Complete)
		RemoveLastCallout(Step);

	for (const lcInstructionsCallout& Callout : Step.Callouts)
		if (Callout.Model->GetInstructionsData().HasCallouts())
			AddIssue(Step.Model, Step.Step, tr("The callouts in %1 are not shown, because it's a callout itself.").arg(Callout.Model->GetFileName()));
}

// The same submodel can be a callout in many steps, so the steps are only made once.
const std::vector<lcInstructionsStep>& lcInstructions::GetCalloutSteps(lcModel* Model)
{
	const auto Existing = mCalloutSteps.find(Model);

	return Existing != mCalloutSteps.end() ? Existing->second : mCalloutSteps.emplace(Model, GetModelSteps(Model, 1)).first->second;
}

void lcInstructions::AddIssue(const lcModel* Model, lcStep Step, const QString& Text)
{
	if (mIssues.size() >= lcInstructionsMaxIssues)
		return;

	const bool Known = std::any_of(mIssues.begin(), mIssues.end(), [&](const lcInstructionsIssue& Issue) { return Issue.Model == Model && Issue.Step == Step && Issue.Text == Text; });

	if (!Known)
		mIssues.push_back(lcInstructionsIssue{ Model, Step, Text });
}

std::vector<lcStep> lcInstructions::GetSubModelSteps(const lcModel* Model, const lcModel* SubModel)
{
	std::vector<lcStep> Steps;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		if (!Piece->IsHidden() && Piece->mPieceData->IsModel() && Piece->mPieceData->GetModel() == SubModel && (Steps.empty() || Steps.back() != Piece->GetStepShow()))
			Steps.push_back(Piece->GetStepShow());

	return Steps;
}

// Returns the steps that are shown, without the ones of submodels.
std::vector<lcInstructionsStep> lcInstructions::GetModelSteps(lcModel* Model, int Multiplier)
{
	const bool FirstUse = mCountedModels.insert(Model).second;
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
			if (!StepData.Hidden && FirstUse)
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

	Fit.Extents = lcGetInstructionsExtents(Step.Model->GetPiecesBoundingBoxPointsAtStep(Step.Step, lcGeometryBoundsMode::AvailableOnly), ViewMatrix);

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

// Returns the parts that are listed for a step. The ones of a callout are listed for its steps.
std::vector<lcInstructionsPart> lcInstructions::GetStepParts(const lcInstructionsStep& Step) const
{
	std::vector<lcInstructionsPart> Parts;

	for (const lcInstructionsPart& Part : Step.Parts)
		if (std::none_of(Step.Callouts.begin(), Step.Callouts.end(), [&Part](const lcInstructionsCallout& Callout) { return Part.PieceData == Callout.Model->GetPieceData(); }))
			Parts.push_back(Part);

	return Parts;
}

lcInstructions::lcStepLayout lcInstructions::LayoutStep(const lcInstructionsStep& Step) const
{
	lcInstructionsCellContent Content;

	if (Step.FirstOfModel && Step.Model != mProject->GetMainModel())
		Content.TitleHeight = lcGetTextSize(QLatin1String("X"), qRound(lcInstructionsTitleFontSize * mScale), true).height() + 6.0 * mScale;

	if (mSettings.StepNumber)
		Content.Number = lcGetTextSize(QString::number(Step.Number), qRound(lcInstructionsNumberFontSize * mScale), true);

	if (mSettings.PartsList)
		Content.Parts = GetPartSizes(GetStepParts(Step), false);

	std::vector<lcInstructionsCalloutContent> Callouts;
	QSizeF ModelSize;

	for (const lcInstructionsCallout& Callout : Step.Callouts)
		Callouts.push_back(GetCalloutContent(Callout));

	if (!Callouts.empty())
	{
		lcInstructionsStep FitStep;

		FitStep.Model = Step.Model;
		FitStep.Step = Step.Step;
		FitStep.View = Step.View;
		FitStep.ImageRect = mArea;

		ModelSize = GetStepFit(FitStep, std::vector<lcVector3>()).Size;
	}

	lcStepLayout Layout;
	const auto LayoutCallouts = [&]()
	{
		if (Callouts.empty())
			Layout.Complete = true;
		else
		{
			Layout.Callouts = lcLayoutInstructionsCallouts(Layout.Contents.Image, Callouts, ModelSize, mScale);
			Layout.Complete = Layout.Callouts.Complete;

			if (Layout.Complete)
				Layout.Contents.Image = Layout.Callouts.Image;
		}
	};

	Layout.NewPage = mPages.empty() || mPages.back().Steps.empty() || mUsedCells >= mCells.size() || Step.PageBreak || mLastModel != Step.Model;
	Layout.Cell = mCells[Layout.NewPage ? 0 : mUsedCells];
	Layout.Contents = lcLayoutInstructionsCell(Layout.Cell, Content, lcInstructionsMaxPartsHeight);

	if (Layout.Contents.Complete)
	{
		LayoutCallouts();

		if (Layout.Complete)
			return Layout;
	}

	// The step gets a page of its own.
	Layout.Cell = mArea;
	Layout.NewPage = true;
	Layout.Contents = lcLayoutInstructionsCell(Layout.Cell, Content, lcInstructionsMaxPartsHeight);

	if (!Layout.Contents.Complete)
		Layout.Contents = lcLayoutInstructionsCell(Layout.Cell, Content, lcInstructionsMaxPartsHeightPage);

	if (!Layout.Contents.Complete)
	{
		// The parts are on pages before the step.
		Content.Parts.clear();
		Layout.Contents = lcLayoutInstructionsCell(Layout.Cell, Content, lcInstructionsMaxPartsHeight);
	}

	LayoutCallouts();

	return Layout;
}

void lcInstructions::AddStep(lcInstructionsStep Step)
{
	lcStepLayout Layout = LayoutStep(Step);

	// This was checked before, but the numbers of pages in the texts can need more room now.
	while (!Layout.Complete)
	{
		lcModel* const Model = Step.Callouts.back().Model;
		const int Count = Step.Callouts.back().Count;

		RemoveLastCallout(Step);

		if (mModelPages.find(Model) == mModelPages.end())
			AddModel(Model, Count);

		Layout = LayoutStep(Step);
	}

	const int TitleFontSize = qRound(lcInstructionsTitleFontSize * mScale);
	const QString Number = QString::number(Step.Number);
	const bool HasTitle = !Layout.Contents.Title.isEmpty();

	MoveElements(Step, Layout);

	Step.Parts = GetStepParts(Step);

	if (mSettings.PartsList && !Step.Parts.empty() && Layout.Contents.Parts.empty())
	{
		if (HasTitle)
			mModelPages.emplace(Step.Model, mPages.size());

		AddPartsPages(tr("Parts for Step %1").arg(Number), Step.Parts, false);
	}

	if (Layout.NewPage)
	{
		mPages.emplace_back();
		mUsedCells = 0;
	}

	lcInstructionsPage& Page = mPages.back();

	mUsedCells = Layout.Cell == mArea ? mCells.size() : mUsedCells + 1;

	if (HasTitle)
	{
		mModelPages.emplace(Step.Model, mPages.size() - 1);

		const QString Title = lcGetTitleWithCount(Step.Model, Step.Multiplier);

		Page.Items.push_back(lcMakeTextItem(Layout.Contents.Title, Title, TitleFontSize, true, Qt::AlignLeft | Qt::AlignTop));
		Page.Titles.push_back(QRectF(Layout.Contents.Title.topLeft(), lcGetTextSize(Title, TitleFontSize, true).boundedTo(Layout.Contents.Title.size())));
	}

	Step.Rect = Layout.Cell;
	Step.ImageRect = Layout.Contents.Image;

	// The pictures come before everything else, so that one that was moved doesn't cover the parts of another step.
	const auto FirstItem = std::find_if(Page.Items.begin(), Page.Items.end(), [](const lcInstructionsItem& Item) { return Item.Type != lcInstructionsItemType::StepImage; });

	Page.Items.insert(FirstItem, lcMakeStepImageItem(Step.ImageRect, Page.Steps.size()));

	if (!Layout.Contents.Number.isEmpty())
		Page.Items.push_back(lcMakeTextItem(Layout.Contents.Number, Number, Layout.NumberFontSize, true, Qt::AlignLeft | Qt::AlignTop));

	if (!Layout.Contents.Parts.empty())
	{
		lcInstructionsItem Box;

		Box.Type = lcInstructionsItemType::Box;
		Box.Rect = Layout.Contents.PartsBox;
		Page.Items.push_back(Box);

		AddParts(Page, Step.Parts, 0, Layout.Contents.Parts, false);
	}

	const size_t StepIndex = Page.Steps.size();

	const auto AddStepElement = [&](const lcInstructionsElementId& Id, const QRectF& Rect)
	{
		if (!Rect.isEmpty())
			AddElement(Page, StepIndex, Id, Rect, Layout.MovedElements.find(Id) != Layout.MovedElements.end());
	};

	mLastModel = Step.Model;
	Page.Steps.push_back(std::move(Step));

	AddStepElement(lcInstructionsElementId{ lcInstructionsElementType::StepImage, QString() }, Layout.Contents.Image);
	AddStepElement(lcInstructionsElementId{ lcInstructionsElementType::StepNumber, QString() }, Layout.Contents.Number);
	AddStepElement(lcInstructionsElementId{ lcInstructionsElementType::PartsList, QString() }, Layout.Contents.PartsBox);

	for (size_t CalloutIndex = 0; CalloutIndex < Layout.Callouts.Callouts.size(); CalloutIndex++)
		AddStepElement(lcInstructionsElementId{ lcInstructionsElementType::Callout, Page.Steps[StepIndex].Callouts[CalloutIndex].Model->GetFileName() }, Layout.Callouts.Callouts[CalloutIndex].Box);

	for (size_t CalloutIndex = 0; CalloutIndex < Layout.Callouts.Callouts.size(); CalloutIndex++)
		AddCallout(Page, StepIndex, CalloutIndex, Layout.Callouts.Callouts[CalloutIndex]);
}

QRectF lcInstructions::GetMoveArea() const
{
	const QSizeF PageSize = GetPageSize();
	const double Left = qMin(mArea.left(), lcInstructionsPrinterMargin), Top = qMin(mArea.top(), lcInstructionsPrinterMargin);

	return QRectF(QPointF(Left, Top), QPointF(qMax(mArea.right(), PageSize.width() - lcInstructionsPrinterMargin), mArea.bottom()));
}

// Puts what was moved by the user to its place. The rest stays where it is, so that nothing jumps around.
void lcInstructions::MoveElements(const lcInstructionsStep& Step, lcStepLayout& Layout)
{
	const lcInstructionsStepData Data = Step.Model->GetInstructionsData().GetStep(Step.Step);
	const QRectF MoveArea = GetMoveArea();

	Layout.NumberFontSize = qRound(lcInstructionsNumberFontSize * mScale);

	const auto Place = [&](const lcInstructionsElementId& Id, const lcInstructionsRect& Rect, const QSizeF& MinSize)
	{
		Layout.MovedElements.insert(Id);

		return lcPlaceInstructionsRect(QRectF(Rect.Left, Rect.Top, Rect.Width, Rect.Height), Layout.Cell, MoveArea, MinSize);
	};
	const auto Enlarge = [&](const QRectF& Rect, const QSizeF& Size, const QString& Text)
	{
		AddIssue(Step.Model, Step.Step, Text);

		return lcPlaceInstructionsRect(QRectF(0.0, 0.0, 1.0, 1.0), QRectF(Rect.topLeft(), Size), MoveArea, QSizeF());
	};

	for (const auto& [Id, Rect] : Data.Rects)
	{
		switch (Id.Type)
		{
		case lcInstructionsElementType::StepImage:
			Layout.Contents.Image = Place(Id, Rect, QSizeF(lcInstructionsMinStepImageSize, lcInstructionsMinStepImageSize));
			break;

		case lcInstructionsElementType::StepNumber:
			if (!Layout.Contents.Number.isEmpty())
			{
				const QString Number = QString::number(Step.Number);
				const QSizeF NormalSize = lcGetTextSize(Number, 100, true);
				const QRectF NumberRect = Place(Id, Rect, lcGetTextSize(Number, lcInstructionsMinNumberFontSize, true));

				Layout.NumberFontSize = qMax(lcInstructionsMinNumberFontSize, qFloor(100.0 * qMin(NumberRect.width() / NormalSize.width(), NumberRect.height() / NormalSize.height()) + 0.01));

				// The size of a font is a whole number, so the text can need a little more.
				while (Layout.NumberFontSize > lcInstructionsMinNumberFontSize && (lcGetTextSize(Number, Layout.NumberFontSize, true).width() > NumberRect.width() + 0.01 || lcGetTextSize(Number, Layout.NumberFontSize, true).height() > NumberRect.height() + 0.01))
					Layout.NumberFontSize--;

				Layout.Contents.Number = NumberRect;
			}
			break;

		case lcInstructionsElementType::PartsList:
			if (!Layout.Contents.Parts.empty())
			{
				QRectF Box = Place(Id, Rect, QSizeF());
				lcInstructionsPartsBoxLayout Parts = lcLayoutInstructionsPartsBox(GetPartSizes(GetStepParts(Step), false), Box.size());

				if (Parts.Size.width() > MoveArea.width() || Parts.Size.height() > MoveArea.height())
				{
					AddIssue(Step.Model, Step.Step, tr("The parts list can't be moved, there is not enough room on the page for this shape."));
					Layout.MovedElements.erase(Id);
					break;
				}

				if (Parts.Enlarged)
					Box = Enlarge(Box, Parts.Size, tr("The parts list needs more room than it was given, so it's larger."));

				for (lcInstructionsPartRects& Part : Parts.Parts)
				{
					Part.Image.translate(Box.topLeft());
					Part.Text.translate(Box.topLeft());
				}

				Layout.Contents.PartsBox = Box;
				Layout.Contents.Parts = std::move(Parts.Parts);
			}
			break;

		case lcInstructionsElementType::Callout:
			for (size_t CalloutIndex = 0; CalloutIndex < Layout.Callouts.Callouts.size(); CalloutIndex++)
			{
				const lcInstructionsCallout& Callout = Step.Callouts[CalloutIndex];
				const lcInstructionsElementId CalloutId{ Id.Type, Callout.Model->GetFileName() };

				if (CalloutId.Model.compare(Id.Model, Qt::CaseInsensitive) != 0)
					continue;

				QRectF Box = Place(CalloutId, Rect, QSizeF());
				lcInstructionsCalloutBoxLayout CalloutBox = lcLayoutInstructionsCalloutBox(GetCalloutContent(Callout), Box.size(), mScale);
				const QSizeF Size = CalloutBox.Callout.Box.size();

				if (Size.width() > MoveArea.width() || Size.height() > MoveArea.height())
				{
					AddIssue(Step.Model, Step.Step, tr("The callout for %1 can't be moved, there is not enough room on the page for this shape.").arg(CalloutId.Model));
					Layout.MovedElements.erase(CalloutId);
					break;
				}

				if (CalloutBox.Enlarged)
					Box = Enlarge(Box, Size, tr("The callout for %1 needs more room than it was given, so it's larger.").arg(CalloutId.Model));

				lcMoveInstructionsCallout(CalloutBox.Callout, Box.topLeft());
				Layout.Callouts.Callouts[CalloutIndex] = std::move(CalloutBox.Callout);
			}
			break;
		}
	}
}

void lcInstructions::AddElement(lcInstructionsPage& Page, size_t StepIndex, const lcInstructionsElementId& Id, const QRectF& Rect, bool Moved) const
{
	lcInstructionsElement Element{ Id, StepIndex, Rect, Rect, Moved };

	Page.Elements.push_back(std::move(Element));
}

// Finds everything that was moved on top of something else. What is placed automatically never overlaps.
void lcInstructions::CheckOverlaps()
{
	for (lcInstructionsPage& Page : mPages)
	{
		if (std::none_of(Page.Elements.begin(), Page.Elements.end(), [](const lcInstructionsElement& Element) { return Element.Moved; }))
			continue;

		// The room around the model in the picture is empty.
		for (lcInstructionsElement& Element : Page.Elements)
		{
			if (Element.Id.Type != lcInstructionsElementType::StepImage)
				continue;

			const lcInstructionsStep& Step = Page.Steps[Element.StepIndex];
			const QSizeF Size = GetStepFit(Step, Step.Model->GetPiecesBoundingBoxPointsAtStep(LC_STEP_MAX, lcGeometryBoundsMode::AvailableOnly)).Size;

			Element.UsedRect = QRectF(Element.Rect.center() - QPointF(Size.width() / 2.0, Size.height() / 2.0), Size);
		}

		const auto Overlaps = [](const QRectF& First, const QRectF& Second)
		{
			const QRectF Both = First & Second;

			return Both.width() > lcInstructionsMinOverlap && Both.height() > lcInstructionsMinOverlap;
		};
		const auto GetName = [&Page](const lcInstructionsElement& Element)
		{
			switch (Element.Id.Type)
			{
			case lcInstructionsElementType::StepImage:
				return tr("the picture of step %1").arg(Page.Steps[Element.StepIndex].Number);
			case lcInstructionsElementType::StepNumber:
				return tr("the number of step %1").arg(Page.Steps[Element.StepIndex].Number);
			case lcInstructionsElementType::PartsList:
				return tr("the parts list of step %1").arg(Page.Steps[Element.StepIndex].Number);
			case lcInstructionsElementType::Callout:
				return tr("the callout for %1").arg(Element.Id.Model);
			}

			return QString();
		};

		for (size_t FirstIndex = 0; FirstIndex < Page.Elements.size(); FirstIndex++)
		{
			const lcInstructionsElement& First = Page.Elements[FirstIndex];
			const lcInstructionsStep& Step = Page.Steps[First.StepIndex];

			for (size_t SecondIndex = FirstIndex + 1; SecondIndex < Page.Elements.size(); SecondIndex++)
			{
				const lcInstructionsElement& Second = Page.Elements[SecondIndex];

				if ((First.Moved || Second.Moved) && Overlaps(First.UsedRect, Second.UsedRect))
					AddIssue(Step.Model, Step.Step, tr("These overlap: %1 and %2.").arg(GetName(First), GetName(Second)));
			}

			if (First.Moved && std::any_of(Page.Titles.begin(), Page.Titles.end(), [&](const QRectF& Title) { return Overlaps(First.UsedRect, Title); }))
				AddIssue(Step.Model, Step.Step, tr("These overlap: %1 and the title or the number of the page.").arg(GetName(First)));
		}
	}
}

lcInstructionsCalloutContent lcInstructions::GetCalloutContent(const lcInstructionsCallout& Callout) const
{
	lcInstructionsCalloutContent Content;

	Content.Title = lcGetTextSize(lcGetTitleWithCount(Callout.Model, Callout.Count), lcGetCalloutFontSize(lcInstructionsCalloutTitleFontSize, mScale), true);

	for (const lcInstructionsStep& Step : Callout.Steps)
	{
		lcInstructionsCalloutStepContent StepContent;

		if (mSettings.StepNumber && Callout.Steps.size() > 1)
			StepContent.Number = lcGetTextSize(QString::number(Step.Number), lcGetCalloutFontSize(lcInstructionsCalloutNumberFontSize, mScale), true);

		if (mSettings.PartsList)
			StepContent.Parts = GetPartSizes(Step.Parts, false);

		for (lcInstructionsPartSize& Part : StepContent.Parts)
			Part.Image *= lcInstructionsCalloutPartScale;

		Content.Steps.push_back(std::move(StepContent));
	}

	return Content;
}

// Adds the box of a callout, and its steps after the one that it belongs to.
void lcInstructions::AddCallout(lcInstructionsPage& Page, size_t ParentIndex, size_t CalloutIndex, const lcInstructionsCalloutLayout& Layout)
{
	lcInstructionsCallout& Callout = Page.Steps[ParentIndex].Callouts[CalloutIndex];
	std::vector<lcInstructionsStep> Steps = std::move(Callout.Steps);
	lcInstructionsItem Box;

	mModelPages.emplace(Callout.Model, mPages.size() - 1);

	Box.Type = lcInstructionsItemType::CalloutBox;
	Box.Rect = Layout.Box;
	Page.Items.push_back(Box);
	Page.Items.push_back(lcMakeTextItem(Layout.Title, lcGetTitleWithCount(Callout.Model, Callout.Count), lcGetCalloutFontSize(lcInstructionsCalloutTitleFontSize, mScale), true, Qt::AlignLeft | Qt::AlignTop));

	Callout.Steps.clear();
	Callout.Rect = Layout.Box;

	for (size_t Index = 0; Index < Steps.size(); Index++)
		Callout.StepIndices.push_back(Page.Steps.size() + Index);

	for (size_t Index = 0; Index < Steps.size(); Index++)
	{
		const lcInstructionsCalloutStepLayout& StepLayout = Layout.Steps[Index];
		lcInstructionsStep& Step = Steps[Index];

		Step.Parent = ParentIndex;
		Step.Rect = StepLayout.Rect;
		Step.ImageRect = StepLayout.Image;

		Page.Items.push_back(lcMakeStepImageItem(Step.ImageRect, Page.Steps.size()));

		if (!StepLayout.Number.isEmpty())
			Page.Items.push_back(lcMakeTextItem(StepLayout.Number, QString::number(Step.Number), lcGetCalloutFontSize(lcInstructionsCalloutNumberFontSize, mScale), true, Qt::AlignLeft | Qt::AlignTop));

		AddParts(Page, Step.Parts, 0, StepLayout.Parts, false);
		Page.Steps.push_back(std::move(Step));
	}
}

// Shows the last callout of a step on pages of its own instead.
void lcInstructions::RemoveLastCallout(lcInstructionsStep& Step)
{
	AddIssue(Step.Model, Step.Step, tr("The callout for %1 needs more room than there is on a page, so it has pages of its own.").arg(Step.Callouts.back().Model->GetFileName()));
	Step.Callouts.pop_back();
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

		const QString Number = QString::number(PageIndex + 1);
		const QSizeF NumberSize = lcGetTextSize(Number, FontSize, false);

		Page.Items.push_back(lcMakeTextItem(Footer, Number, FontSize, false, Qt::AlignRight | Qt::AlignBottom));
		Page.Titles.push_back(QRectF(Footer.bottomRight() - QPointF(NumberSize.width(), NumberSize.height()), NumberSize));

		if (Page.Steps.empty() || Page.Steps.front().Model == mProject->GetMainModel())
			continue;

		// The title is only on the first page of a submodel.
		const QString Title = lcGetModelTitle(Page.Steps.front().Model);
		const QSizeF TitleSize = lcGetTextSize(Title, FontSize, false).boundedTo(Footer.size());
		lcInstructionsItem Name = lcMakeTextItem(Footer, Title, FontSize, false, Qt::AlignLeft | Qt::AlignBottom);

		Page.Titles.push_back(QRectF(Footer.bottomLeft() - QPointF(0.0, TitleSize.height()), TitleSize));

		Name.Gray = true;
		Page.Items.push_back(Name);
	}
}
