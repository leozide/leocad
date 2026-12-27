#pragma once

#include "lc_instructionsdata.h"

constexpr double lcInstructionsOutlineWidth = 1.8; // Points, of new pieces.

struct lcInstructionsPart
{
	const lcPieceData* PieceData;
	int ColorIndex;
	int Count;
};

struct lcInstructionsSubModel
{
	lcModel* Model;
	int Count;
};

// A step in the order in which it is built.
struct lcInstructionsStep
{
	lcModel* Model;
	lcStep Step;
	lcStep FirstStep; // Before the step if some steps are left out, their pieces are new in this one.
	int Number; // On the page.
	int Multiplier; // How often the model is built for the step that uses it first, also if that is in a submodel that is built several times.
	bool FirstOfModel;
	bool PageBreak;
	lcInstructionsStepData::lcStepView View;
	std::vector<lcInstructionsPart> Parts;
	std::vector<lcInstructionsSubModel> SubModels; // Used by the new pieces, in the order of these.
	QRectF Rect; // The place on the page.
	QRectF ImageRect;
};

// The extents of some points along the axes of a view, in units.
struct lcInstructionsExtents
{
	float MinX = FLT_MAX, MinY = FLT_MAX, MinZ = FLT_MAX;
	float MaxX = -FLT_MAX, MaxY = -FLT_MAX, MaxZ = -FLT_MAX;

	bool IsValid() const
	{
		return MinX <= MaxX;
	}

	// Returns the scale that makes everything fit.
	float GetScale(const QSizeF& Size) const
	{
		return qMin(static_cast<float>(Size.width()) / qMax(MaxX - MinX, 1.0f), static_cast<float>(Size.height()) / qMax(MaxY - MinY, 1.0f));
	}
};

// How the model is shown in the picture of a step.
struct lcInstructionsStepFit
{
	lcVector3 Front; // From the model to the camera.
	lcVector3 Up;
	lcInstructionsExtents Extents; // Not valid if there is nothing to see.
	double Scale = 0.0; // Points for each unit.
	QSizeF Size; // Of the part of the picture with the model.
};

enum class lcInstructionsItemType
{
	Box,
	StepImage,
	Part,
	Text
};

// Something that is drawn on a page. All types have a place, in points from the top left corner of the page.
struct lcInstructionsItem
{
	lcInstructionsItemType Type;
	QRectF Rect;

	const lcPieceData* PieceData = nullptr; // Part.
	int ColorIndex = 0;

	size_t StepIndex = 0; // StepImage, in the steps of the page.

	QString Text;
	int FontSize = 0;
	bool Bold = false;
	bool Gray = false;
	Qt::Alignment Alignment = Qt::AlignLeft | Qt::AlignTop;
};

struct lcInstructionsPage
{
	std::vector<lcInstructionsStep> Steps; // Empty for a page that only has a list of parts.
	std::vector<lcInstructionsItem> Items;
	QString Title; // Of a list of parts.
};

// The pages of the building instructions of a project: which steps are on them, and where everything is. Has no pictures, they are drawn by lcInstructionsRenderer.
// It has pointers to the models, so it must be updated after they change.
class lcInstructions
{
	Q_DECLARE_TR_FUNCTIONS(lcInstructions)

public:
	explicit lcInstructions(Project* Project);

	lcInstructions(const lcInstructions&) = delete;
	lcInstructions& operator=(const lcInstructions&) = delete;

	void Update();

	const std::vector<lcInstructionsPage>& GetPages() const
	{
		return mPages;
	}

	const lcInstructionsSettings& GetSettings() const
	{
		return mSettings;
	}

	Project* GetProject() const
	{
		return mProject;
	}

	// In points.
	QSizeF GetPageSize() const;

	// Returns the page with a step, or with the next one that isn't left out.
	size_t FindPage(const lcModel* Model, lcStep Step) const;

	// Steps without anything new that are left out.
	size_t GetEmptyStepCount() const
	{
		return mEmptyStepCount;
	}

	// Returns what is on a page, to find out if it changed. Only for as long as the models don't.
	QByteArray GetPageKey(size_t PageIndex) const;

	// Shows a step from another direction until the next update.
	void SetStepView(size_t PageIndex, size_t StepIndex, const lcInstructionsStepData::lcStepView& View)
	{
		mPages[PageIndex].Steps[StepIndex].View = View;
	}

	static QFont GetFont(int Size, bool Bold);

	// ModelPoints has the corners of the pieces of the complete model.
	static lcInstructionsStepFit GetStepFit(const lcInstructionsStep& Step, const std::vector<lcVector3>& ModelPoints);

protected:
	void SetupPages();
	void AddModel(lcModel* Model, int Multiplier);
	std::vector<lcInstructionsStep> GetModelSteps(lcModel* Model, int Multiplier);
	std::vector<lcInstructionsPart> GetParts(const lcPartsList& PartsList) const;
	void AddStep(lcInstructionsStep Step);
	void AddPartsPages(const QString& Title, const std::vector<lcInstructionsPart>& Parts, bool AddNames);
	void AddParts(lcInstructionsPage& Page, const std::vector<lcInstructionsPart>& Parts, size_t First, const std::vector<struct lcInstructionsPartRects>& Rects, bool AddNames) const;
	std::vector<struct lcInstructionsPartSize> GetPartSizes(const std::vector<lcInstructionsPart>& Parts, bool AddNames) const;
	QString GetPartText(const lcInstructionsPart& Part) const;
	void AddPageNumbers();

	Project* mProject;
	lcInstructionsSettings mSettings;
	std::vector<lcInstructionsPage> mPages;
	std::set<const lcModel*> mAddedModels;
	std::map<const lcModel*, size_t> mModelPages; // The first page of each submodel.
	size_t mEmptyStepCount = 0;

	std::vector<QRectF> mCells;
	QRectF mArea; // Inside of the margins, without the page number.
	size_t mUsedCells = 0; // On the last page.
	const lcModel* mLastModel = nullptr; // Of the step before.
	double mScale = 1.0; // Of texts and parts, smaller if there is less room for a step.
};
