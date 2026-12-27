#pragma once

#include "lc_result.h"

// A picture of a part for a list of parts.
struct lcPartImage
{
	const lcPieceData* PieceData;
	int ColorIndex;
	int Count;
	QImage Image;
	QRect Bounds; // The part of the image that isn't transparent.
	QPoint Position;
};

// Returns the parts sorted by color and description, without pictures.
std::vector<lcPartImage> lcGetPartImages(const lcPartsList& PartsList, bool KeepMissingParts);

// Draws all parts at the same scale, which is smaller than usual if one of them is larger than the images.
lcResult<void> lcRenderPartImages(std::vector<lcPartImage>& Images, int ImageSize);

// Finds the bounds. Missing parts are removed, or get an empty square.
void lcCropPartImages(std::vector<lcPartImage>& Images, int ImageSize, bool KeepMissingParts);

// Puts the parts and their counts in columns, and returns the size of all of them.
QSize lcArrangePartImages(std::vector<lcPartImage>& Images, int MaxWidth, int TextHeight);

// Returns the size of a part in units, as it's drawn by the next function.
QSizeF lcGetPartImageSize(const lcPieceData* PieceData);

// Draws a part so that it fills an image of this size, with a transparent background. The options must have a shading mode and a line width.
lcResult<QImage> lcRenderPartImage(const lcPieceData* PieceData, int ColorIndex, const QSize& Size, const lcRenderOptions& Options);
