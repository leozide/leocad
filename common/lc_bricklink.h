#pragma once

#include "lc_result.h"

enum class lcObjectId : uint32_t;

struct lcBrickLinkPart
{
	QString Id;
	bool Confirmed; // False if it's only the number of the LDraw file, which is the same for most ordinary parts.
};

// The numbers that BrickLink uses for parts and colors.
class lcBrickLinkMapping
{
public:
	// Reads the table that comes with LeoCAD, and the file ldraw2bl.txt in the folder of the library if there is one.
	lcBrickLinkMapping();

	// Looks for the number in the user's table, the keywords of the part and the table of LeoCAD. Parts that were moved to another number use the
	// ones of the new part if they have none.
	lcBrickLinkPart GetPart(const lcPieceData* PieceData) const;

	// Returns nothing if BrickLink has no such color, or if it isn't known which one it is.
	std::optional<int> GetColor(int ColorIndex) const;

protected:
	struct Table
	{
		QJsonObject Parts;
		QJsonObject Colors;
	};

	static Table LoadTable(const QString& FileName);
	QString FindPart(const lcPieceData* PieceData) const;

	Table mUserTable;
	Table mTable;
};

struct lcBrickLinkItem
{
	QString Id;
	std::optional<int> Color;
	int Count;
	bool Confirmed;
};

enum class lcBrickLinkIssueType
{
	MissingPart,  // Not in the parts library, isn't exported.
	CustomPart,   // Drawn in the project, isn't exported.
	NoNumber,     // Printed parts, stickers and parts with a number that LDraw made up have another number at BrickLink, but it isn't known.
	HelperPart,   // Only a piece of another part, or a printed leg without the other one.
	OtherBrand,   // Not made by LEGO.
	NoColor,      // Exported without a color.
	ColorUnknown, // Never made in this color, only found if there is data for that.
	Sticker,      // Exported as the sheet that it's on.
	Count
};

enum class lcBrickLinkIssueLevel
{
	Error,   // Not in the list.
	Warning, // Probably wrong in the list.
	Info
};

lcBrickLinkIssueLevel lcGetBrickLinkIssueLevel(lcBrickLinkIssueType Type);

struct lcBrickLinkIssue
{
	lcBrickLinkIssueType Type;
	const lcPieceData* PieceData;
	int ColorIndex;
	int Count;                         // Including the ones in submodels.
	std::vector<lcObjectId> Pieces;    // Pieces of the model that was checked.
	std::vector<lcObjectId> Submodels; // Pieces of the model that are submodels with this part.
};

struct lcBrickLinkReport
{
	std::vector<lcBrickLinkItem> Items;
	std::vector<lcBrickLinkIssue> Issues; // Sorted by type, description and color.
	int Unconfirmed = 0;                  // Items with the LDraw number, because nothing says that it's another one.

	bool HasWarnings() const;
};

// Returns if a part was made in a color, or nothing if the part isn't known.
using lcPartColorCheck = std::function<std::optional<bool>(const lcPieceData* PieceData, int ColorIndex)>;

// Counts the parts of a model and its submodels, and finds the ones that can't be ordered as they are.
lcBrickLinkReport lcCheckBrickLink(const lcModel* Model, const lcPartColorCheck& ColorCheck = lcPartColorCheck());

// Parts that have the same number and color at BrickLink are a single item, and so are a left and a right leg that BrickLink only has together.
std::vector<lcBrickLinkItem> lcGetBrickLinkItems(const lcPartsList& PartsList, const lcBrickLinkMapping& Mapping);

// Returns true if an item is a sheet of stickers, which single stickers are exported as.
bool lcIsStickerSheet(const QString& Id);

// Returns a Wanted List that can be uploaded to BrickLink.
QByteArray lcMakeBrickLinkXml(const std::vector<lcBrickLinkItem>& Items);

lcResult<void> lcSaveBrickLinkXml(const QString& FileName, const std::vector<lcBrickLinkItem>& Items);
