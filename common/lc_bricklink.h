#pragma once

#include "lc_result.h"

// The numbers that BrickLink uses for parts and colors.
class lcBrickLinkMapping
{
public:
	// Uses the file ldraw2bl.txt in the folder of the library, or the table that comes with LeoCAD if there isn't one.
	lcBrickLinkMapping();

	std::string GetPart(const lcPieceData* PieceData) const;
	int GetColor(int ColorIndex) const;

protected:
	QJsonObject mParts;
	QJsonObject mColors;
};

struct lcBrickLinkItem
{
	std::string Id;
	int Color;
	int Count;
};

// Parts that have the same number and color at BrickLink are a single item.
std::vector<lcBrickLinkItem> lcGetBrickLinkItems(const lcPartsList& PartsList, const lcBrickLinkMapping& Mapping);

// Returns a Wanted List that can be uploaded to BrickLink.
QByteArray lcMakeBrickLinkXml(const std::vector<lcBrickLinkItem>& Items);

lcResult<void> lcExportBrickLink(const QString& FileName, const lcPartsList& PartsList);
