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

struct lcInstructionsCalloutStepContent
{
	QSizeF Number; // Empty if there is no number.
	std::vector<lcInstructionsPartSize> Parts;
};

struct lcInstructionsCalloutContent
{
	QSizeF Title;
	std::vector<lcInstructionsCalloutStepContent> Steps;
};

struct lcInstructionsCalloutStepLayout
{
	QRectF Rect;
	QRectF Number;
	std::vector<lcInstructionsPartRects> Parts;
	QRectF Image;
};

// A box with the steps of a submodel.
struct lcInstructionsCalloutLayout
{
	QRectF Box;
	QRectF Title;
	std::vector<lcInstructionsCalloutStepLayout> Steps;
};

struct lcInstructionsCalloutsLayout
{
	bool Complete = false; // False if there is not enough room.
	std::vector<lcInstructionsCalloutLayout> Callouts;
	QRectF Image; // What is left for the picture of the step.
};

// Puts the boxes to the right of a picture or below it, whatever leaves more room for a model with these proportions. Their steps are in rows, and get smaller until everything fits.
// They don't get smaller than what can be read, and leave enough of the area for the picture. The scale is the one of the texts and parts.
lcInstructionsCalloutsLayout lcLayoutInstructionsCallouts(const QRectF& Area, const std::vector<lcInstructionsCalloutContent>& Callouts, const QSizeF& ModelSize, double Scale);

// Returns a place on a page that was saved as parts of the size of a cell. Everything stays on the page, and nothing is smaller than the minimum.
QRectF lcPlaceInstructionsRect(const QRectF& Rect, const QRectF& Cell, const QRectF& Page, const QSizeF& MinSize);

// Moves a place to lines that are closer than the distance, or only some of its edges if there are any.
QRectF lcSnapInstructionsRect(const QRectF& Rect, Qt::Edges Edges, const std::vector<double>& VerticalLines, const std::vector<double>& HorizontalLines, double Distance);

// The opposite of lcPlaceInstructionsRect().
QRectF lcGetInstructionsRelativeRect(const QRectF& Rect, const QRectF& Cell);

// Fills a parts list of this size with all parts, that are up to half as large if there is not enough room. If that isn't enough, the box gets larger.
struct lcInstructionsPartsBoxLayout
{
	QSizeF Size;
	bool Enlarged = false;
	std::vector<lcInstructionsPartRects> Parts;
};

lcInstructionsPartsBoxLayout lcLayoutInstructionsPartsBox(const std::vector<lcInstructionsPartSize>& Parts, const QSizeF& Size);

// Fills the box of a callout of this size with steps that are as large as possible. If they would be too small, the box gets larger.
struct lcInstructionsCalloutBoxLayout
{
	bool Enlarged = false;
	lcInstructionsCalloutLayout Callout; // At the origin.
};

lcInstructionsCalloutBoxLayout lcLayoutInstructionsCalloutBox(const lcInstructionsCalloutContent& Content, const QSizeF& Size, double Scale);

void lcMoveInstructionsCallout(lcInstructionsCalloutLayout& Layout, const QPointF& Offset);

// Returns the places for steps on a page in the order in which they are used.
std::vector<QRectF> lcGetInstructionsCells(const QRectF& Area, int Rows, int Columns, bool Vertical);
