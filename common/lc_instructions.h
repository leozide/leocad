#pragma once

#include "lc_instructionsdata.h"
#include "lc_instructionslayout.h"

constexpr double lcInstructionsOutlineWidth = 1.8; // Points, of new pieces.
constexpr int lcInstructionsMaxCalloutSteps = 6;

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

struct lcInstructionsCallout;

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
	std::vector<lcInstructionsCallout> Callouts; // Of the submodels, the others have pages of their own.
	std::optional<size_t> Parent; // In the steps of the page, for the steps of a callout.
	QRectF Rect; // The place on the page.
	QRectF ImageRect;
};

// A submodel that is built in a box next to the step that uses it.
struct lcInstructionsCallout
{
	lcModel* Model;
	int Count; // How often it's built for the step.
	std::vector<lcInstructionsStep> Steps; // Moved to the page once this is placed.
	std::vector<size_t> StepIndices; // In the steps of the page.
	QRectF Rect; // The place on the page.
};

// Something that isn't shown as it was asked for.
struct lcInstructionsIssue
{
	const lcModel* Model;
	lcStep Step;
	QString Text;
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
	CalloutBox,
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

// Something on a page that can be moved.
struct lcInstructionsElement
{
	lcInstructionsElementId Id;
	size_t StepIndex; // The step that it belongs to, in the steps of the page.
	QRectF Rect;
	QRectF UsedRect; // The part with something to see, the picture of a step can have room around the model.
	bool Moved; // By the user, otherwise the place is automatic.
};

struct lcInstructionsPage
{
	std::vector<lcInstructionsStep> Steps; // Empty for a page that only has a list of parts.
	std::vector<lcInstructionsItem> Items;
	std::vector<lcInstructionsElement> Elements;
	std::vector<QRectF> Titles; // The texts that belong to no step.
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

	// Forgets the pages, for when the models that they point to are deleted.
	void Clear();

	// There are no pages until the next update. The project can be nullptr.
	void SetProject(Project* Project)
	{
		mProject = Project;
		Clear();
	}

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

	// The page without its margins.
	// Returns the room for items that were moved. It includes most of the margins, but not the line with the number of the page.
	QRectF GetMoveArea() const;

	const QRectF& GetPageArea() const
	{
		return mArea;
	}

	// Returns true if a model has pages, or is a callout.
	bool HasSteps(const lcModel* Model) const;

	// Returns the page with a step, or with the next one that isn't left out.
	size_t FindPage(const lcModel* Model, lcStep Step) const;

	// Steps without anything new that are left out.
	size_t GetEmptyStepCount() const
	{
		return mEmptyStepCount;
	}

	const std::vector<lcInstructionsIssue>& GetIssues() const
	{
		return mIssues;
	}

	// Returns the steps of a model with new pieces that use a submodel.
	static std::vector<lcStep> GetSubModelSteps(const lcModel* Model, const lcModel* SubModel);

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
	// The layout of a step, and where it goes.
	struct lcStepLayout
	{
		bool NewPage = false;
		bool Complete = false; // False if the callouts don't fit.
		QRectF Cell;
		lcInstructionsCellLayout Contents;
		lcInstructionsCalloutsLayout Callouts;
		int NumberFontSize = 0;
		std::set<lcInstructionsElementId> MovedElements;
	};

	void SetupPages();
	lcStepLayout LayoutStep(const lcInstructionsStep& Step) const;
	std::vector<lcInstructionsPart> GetStepParts(const lcInstructionsStep& Step) const;
	void AddModel(lcModel* Model, int Multiplier);
	std::vector<lcInstructionsStep> GetModelSteps(lcModel* Model, int Multiplier);
	const std::vector<lcInstructionsStep>& GetCalloutSteps(lcModel* Model);
	void FindCallouts(lcInstructionsStep& Step);
	void AddIssue(const lcModel* Model, lcStep Step, const QString& Text);
	std::vector<lcInstructionsPart> GetParts(const lcPartsList& PartsList) const;
	void AddStep(lcInstructionsStep Step);
	lcInstructionsCalloutContent GetCalloutContent(const lcInstructionsCallout& Callout) const;
	void AddCallout(lcInstructionsPage& Page, size_t ParentIndex, size_t CalloutIndex, const lcInstructionsCalloutLayout& Layout);
	void RemoveLastCallout(lcInstructionsStep& Step);
	void MoveElements(const lcInstructionsStep& Step, lcStepLayout& Layout);
	void AddElement(lcInstructionsPage& Page, size_t StepIndex, const lcInstructionsElementId& Id, const QRectF& Rect, bool Moved) const;
	void CheckOverlaps();
	void AddPartsPages(const QString& Title, const std::vector<lcInstructionsPart>& Parts, bool AddNames);
	void AddParts(lcInstructionsPage& Page, const std::vector<lcInstructionsPart>& Parts, size_t First, const std::vector<lcInstructionsPartRects>& Rects, bool AddNames) const;
	std::vector<lcInstructionsPartSize> GetPartSizes(const std::vector<lcInstructionsPart>& Parts, bool AddNames) const;
	QString GetPartText(const lcInstructionsPart& Part) const;
	void AddPageNumbers();

	Project* mProject;
	lcInstructionsSettings mSettings;
	std::vector<lcInstructionsPage> mPages;
	std::set<const lcModel*> mAddedModels;
	std::map<const lcModel*, size_t> mModelPages; // The first page of each submodel, or the one with its first callout.
	std::set<const lcModel*> mCountedModels; // For the steps that are left out.
	std::map<const lcModel*, std::vector<lcInstructionsStep>> mCalloutSteps;
	std::vector<lcInstructionsIssue> mIssues;
	size_t mEmptyStepCount = 0;

	std::vector<QRectF> mCells;
	QRectF mArea; // Inside of the margins, without the page number.
	size_t mUsedCells = 0; // On the last page.
	const lcModel* mLastModel = nullptr; // Of the step before.
	double mScale = 1.0; // Of texts and parts, smaller if there is less room for a step.
};
