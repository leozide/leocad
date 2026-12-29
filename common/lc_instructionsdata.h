#pragma once

#include "lc_math.h"

constexpr float lcInstructionsMinPageSize = 20.0f; // Millimeters.
constexpr float lcInstructionsMaxPageSize = 2000.0f;
constexpr int lcInstructionsMaxRows = 10;
constexpr float lcInstructionsMinZoom = 0.05f;
constexpr float lcInstructionsMaxZoom = 20.0f;
constexpr float lcInstructionsMinCellSize = 20.0f; // Of the room for a step.
constexpr float lcInstructionsMaxLatitude = 90.0f;
constexpr float lcInstructionsMaxAngle = 360.0f;

constexpr lcStep lcInstructionsMaxStep = 10000; // Later steps have no data.
constexpr int lcInstructionsMaxUnknownLines = 1000; // Of a model.
constexpr int lcInstructionsMaxCallouts = 20; // Of a step.
constexpr float lcInstructionsMaxRect = 20.0f; // Of the size of the room for a step.

// A submodel that has another name now, or none if it was deleted.
struct lcInstructionsRename
{
	QString OldName;
	QString NewName;
};

// Something on a page that belongs to a step and can be moved.
enum class lcInstructionsElementType
{
	StepImage,
	StepNumber,
	PartsList,
	Callout
};

struct lcInstructionsElementId
{
	lcInstructionsElementType Type;
	QString Model; // Only for callouts.

	bool operator==(const lcInstructionsElementId& Other) const
	{
		return Type == Other.Type && Model == Other.Model;
	}

	bool operator<(const lcInstructionsElementId& Other) const
	{
		return std::tie(Type, Model) < std::tie(Other.Type, Other.Model);
	}
};

// A place, as parts of the size of the room for the step. So it stays about the same if the paper changes.
struct lcInstructionsRect
{
	float Left = 0.0f;
	float Top = 0.0f;
	float Width = 1.0f;
	float Height = 1.0f;

	bool operator==(const lcInstructionsRect& Other) const
	{
		return Left == Other.Left && Top == Other.Top && Width == Other.Width && Height == Other.Height;
	}
};

// How the building instructions show a step. Everything that isn't set comes from the defaults.
struct lcInstructionsStepData
{
	struct lcStepView
	{
		// Degrees.
		float Latitude = 30.0f;
		float Longitude = 45.0f;
		float Roll = 0.0f;
		float Zoom = 1.0f; // 1 fits the model.
		bool ThisStepOnly = false; // Otherwise it's used until the next step that has a view.

		bool operator==(const lcStepView& Other) const
		{
			return Latitude == Other.Latitude && Longitude == Other.Longitude && Roll == Other.Roll && Zoom == Other.Zoom && ThisStepOnly == Other.ThisStepOnly;
		}
	};

	std::optional<lcStepView> View;
	bool PageBreak = false; // The step starts a new page.
	bool Hidden = false; // The pieces appear with the next step that is shown.
	QStringList Callouts; // Submodels that are built in a box next to the step, instead of on pages of their own.
	std::map<lcInstructionsElementId, lcInstructionsRect> Rects; // What was moved by the user, the rest is placed automatically.
	QStringList UnknownLines; // From later versions, what comes after the number of the step.

	bool HasCallout(const QString& Model) const
	{
		return Callouts.contains(Model, Qt::CaseInsensitive);
	}

	void SetCallout(const QString& Model, bool Callout);

	// The place is rounded to what is saved. Without one, it's automatic again.
	void SetRect(const lcInstructionsElementId& Element, const std::optional<lcInstructionsRect>& Rect);

	bool operator==(const lcInstructionsStepData& Other) const
	{
		return View == Other.View && PageBreak == Other.PageBreak && Hidden == Other.Hidden && Callouts == Other.Callouts && Rects == Other.Rects && UnknownLines == Other.UnknownLines;
	}
};

// How much of the data is removed when a model gets other steps.
struct lcInstructionsRemovedData
{
	int Callouts = 0;
	int Rects = 0;
	int Views = 0;
	int PageBreaks = 0;
	int HiddenSteps = 0;
	int UnknownLines = 0;

	bool IsEmpty() const
	{
		return !Callouts && !Rects && !Views && !PageBreaks && !HiddenSteps && !UnknownLines;
	}
};

// The pages, only used from the main model of a project.
struct lcInstructionsSettings
{
	// Millimeters.
	float Width = 210.0f;
	float Height = 297.0f;
	float MarginLeft = 12.7f;
	float MarginTop = 12.7f;
	float MarginRight = 12.7f;
	float MarginBottom = 12.7f;

	int Rows = 1;
	int Columns = 1;
	bool Vertical = false; // The steps go down a column before the next one starts.

	bool StepNumber = true;
	bool PartsList = true;
	bool BillOfMaterials = true;
	bool Highlight = true;

	bool IsPageEqual(const lcInstructionsSettings& Other) const
	{
		return Width == Other.Width && Height == Other.Height && MarginLeft == Other.MarginLeft && MarginTop == Other.MarginTop && MarginRight == Other.MarginRight && MarginBottom == Other.MarginBottom &&
			Rows == Other.Rows && Columns == Other.Columns && Vertical == Other.Vertical;
	}

	bool IsShowEqual(const lcInstructionsSettings& Other) const
	{
		return StepNumber == Other.StepNumber && PartsList == Other.PartsList && BillOfMaterials == Other.BillOfMaterials && Highlight == Other.Highlight;
	}

	// Returns why the pages can't have these settings, or nothing if they can.
	QString GetError() const;

	bool operator==(const lcInstructionsSettings& Other) const
	{
		return IsPageEqual(Other) && IsShowEqual(Other);
	}
};

enum class lcInstructionsLineResult
{
	Read,
	TooMuch, // For steps or in numbers above the limits.
	Invalid // Something in it makes no sense.
};

// The building instructions of a model. They are saved as "0 !LEOCAD INSTRUCTIONS" lines, but only what isn't the default.
class lcInstructionsModelData
{
public:
	lcInstructionsModelData() = default;
	lcInstructionsModelData(const lcInstructionsModelData&) = default; // There is no move, it would leave nothing for the steps.
	lcInstructionsModelData& operator=(const lcInstructionsModelData&) = default;

	lcInstructionsSettings mSettings;

	const std::map<lcStep, lcInstructionsStepData>& GetSteps() const
	{
		return *mSteps;
	}

	lcInstructionsStepData GetStep(lcStep Step) const;
	void SetStep(lcStep Step, const lcInstructionsStepData& Data); // Does nothing after the last step that can have data.

	// Returns the view of a step, which can be the one of an earlier step.
	lcInstructionsStepData::lcStepView GetView(lcStep Step) const;

	void ClearSteps();

	// Removes what belongs to the old steps when all of them are replaced. Lines of later versions stay with the number of their step if the new steps have it, because nobody here knows what they are for.
	lcInstructionsRemovedData ReplaceSteps(lcStep OldLastStep, lcStep NewLastStep);

	bool HasCallouts() const;

	// Changes the names of callouts after submodels were renamed or deleted. All of them at once, since they can swap their names. Returns the names of the ones that were removed.
	QStringList RenameCallouts(const std::vector<lcInstructionsRename>& Renames);

	// These do the same as the functions of the model that insert and remove a step. A view that is used until the next one isn't lost with its step, and callouts go where the pieces go.
	void InsertStep(lcStep Step);
	void RemoveStep(lcStep Step, lcStep LastStep);

	// Changes the views for a model that is mirrored along an axis of its own, 0 to 2.
	void Mirror(int Axis);

	void SaveSettings(QTextStream& Stream) const;
	void SaveSteps(QTextStream& Stream, lcStep LastStep) const;

	// Reads what comes after INSTRUCTIONS. Ignores numbers that make no sense, and keeps lines that it doesn't know to save them again. Returns if something was ignored.
	lcInstructionsLineResult ParseLDrawLine(QTextStream& Stream);

	bool operator==(const lcInstructionsModelData& Other) const
	{
		return mSettings == Other.mSettings && mUnknownLines == Other.mUnknownLines && (mSteps == Other.mSteps || *mSteps == *Other.mSteps);
	}

protected:
	lcInstructionsLineResult ParsePageLine(QTextStream& Stream);
	lcInstructionsLineResult ParseShowLine(QTextStream& Stream);
	lcInstructionsLineResult ParseStepLine(QTextStream& Stream);
	lcInstructionsLineResult ParseRect(lcInstructionsStepData& Data, QTextStream& Stream);
	lcInstructionsLineResult AddUnknownLine(QStringList& Lines, const QString& Token, QTextStream& Stream);

	using lcStepMap = std::map<lcStep, lcInstructionsStepData>;

	// Returns the steps to change them.
	lcStepMap& EditSteps()
	{
		if (mSteps.use_count() > 1)
			mSteps = std::make_shared<lcStepMap>(*mSteps);

		return *mSteps;
	}

	// Every edit of a model has a copy for undo, so they share the steps as long as these are the same.
	std::shared_ptr<lcStepMap> mSteps = std::make_shared<lcStepMap>(); // Only the ones that have something.
	QStringList mUnknownLines; // From later versions, the ones that aren't for a step.
	int mUnknownLineCount = 0; // With the ones for steps.
};
