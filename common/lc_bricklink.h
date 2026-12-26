#pragma once

#include "lc_result.h"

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
};

// Parts that have the same number and color at BrickLink are a single item.
std::vector<lcBrickLinkItem> lcGetBrickLinkItems(const lcPartsList& PartsList, const lcBrickLinkMapping& Mapping);

// Returns a Wanted List that can be uploaded to BrickLink.
QByteArray lcMakeBrickLinkXml(const std::vector<lcBrickLinkItem>& Items);

lcResult<void> lcExportBrickLink(const QString& FileName, const lcPartsList& PartsList);
