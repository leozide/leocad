#pragma once

#include "lc_instructionsdata.h"

struct lcInstructionsPart
{
	const lcPieceData* PieceData;
	int ColorIndex;
	int Count;
};

// A step in the order in which it is built.
struct lcInstructionsStep
{
	lcModel* Model;
	lcStep Step;
	lcStep FirstStep; // Before the step if some steps are left out, their pieces are new in this one.
	int Number; // On the page.
	int Multiplier; // How often the model is needed where it's used first.
	bool FirstOfModel;
	bool PageBreak;
	lcInstructionsStepData::lcStepView View;
	std::vector<lcInstructionsPart> Parts;
	QRectF Rect; // The place on the page.
	QRectF ImageRect;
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

protected:
	void AddModel(lcModel* Model, int Multiplier, std::set<const lcModel*>& AddedModels);
	std::vector<lcInstructionsPart> GetParts(const lcPartsList& PartsList) const;
	void CreatePages();
	void AddStep(lcInstructionsStep Step);
	void AddPartsPages(const QString& Title, const std::vector<lcInstructionsPart>& Parts, bool AddNames);
	void AddParts(lcInstructionsPage& Page, const std::vector<lcInstructionsPart>& Parts, size_t First, const std::vector<struct lcInstructionsPartRects>& Rects, bool AddNames) const;
	std::vector<struct lcInstructionsPartSize> GetPartSizes(const std::vector<lcInstructionsPart>& Parts, bool AddNames) const;
	QString GetPartText(const lcInstructionsPart& Part) const;
	void AddPageNumbers();

	Project* mProject;
	lcInstructionsSettings mSettings;
	std::vector<lcInstructionsStep> mSteps;
	std::vector<lcInstructionsPage> mPages;
	std::map<const lcModel*, size_t> mModelPages; // The first page of each submodel.
	size_t mEmptyStepCount = 0;

	std::vector<QRectF> mCells;
	QRectF mArea; // Inside of the margins, without the page number.
	size_t mUsedCells = 0; // On the last page.
	const lcModel* mLastModel = nullptr; // Of the step before.
	double mScale = 1.0; // Of texts and parts, smaller if there is less room for a step.
};
