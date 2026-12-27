#pragma once

#include <QRectF>
#include <vector>

// Places things on the pages of the building instructions, in points. It knows nothing about models, so it can be tested without them.

struct lcInstructionsPartSize
{
	QSizeF Image;
	QSizeF Text; // Below the image.
};

struct lcInstructionsPartRects
{
	QRectF Image;
	QRectF Text;
};

struct lcInstructionsPartsLayout
{
	std::vector<lcInstructionsPartRects> Parts;
	QSizeF Size;
};

// Puts parts next to each other in rows, until the height is full. There is always at least one, and none is larger than the area.
lcInstructionsPartsLayout lcLayoutInstructionsParts(const std::vector<lcInstructionsPartSize>& Parts, size_t First, const QSizeF& Area, double Scale);

struct lcInstructionsCellContent
{
	double TitleHeight = 0.0; // 0 if there is no title.
	QSizeF Number; // Empty if there is no number.
	std::vector<lcInstructionsPartSize> Parts;
};

struct lcInstructionsCellLayout
{
	bool Complete = false; // False if there is not enough room for all parts.
	QRectF Title;
	QRectF Number;
	QRectF PartsBox;
	std::vector<lcInstructionsPartRects> Parts;
	QRectF Image;
};

// Places the contents of a step: a title, the number with the parts next to it, and the picture in the rest. Makes the parts up to half as large if they need more than a part of the height.
lcInstructionsCellLayout lcLayoutInstructionsCell(const QRectF& Cell, const lcInstructionsCellContent& Content, double MaxPartsHeight);

// Returns the places for steps on a page in the order in which they are used.
std::vector<QRectF> lcGetInstructionsCells(const QRectF& Area, int Rows, int Columns, bool Vertical);
