#include "lc_global.h"
#include "lc_instructionslayout.h"

constexpr double lcInstructionsPartSpacing = 8.0;
constexpr double lcInstructionsBoxPadding = 6.0;
constexpr double lcInstructionsCellSpacing = 12.0;
constexpr double lcInstructionsCalloutWidth = 130.0; // Of the picture of a step in a callout, if there is enough room.
constexpr double lcInstructionsCalloutMinWidth = 60.0; // About 2 cm, also on small pages.
constexpr double lcInstructionsCalloutHeight = 0.8; // Of the width.
constexpr double lcInstructionsMinPicture = 0.4; // Of the area next to the callouts that is left for the picture of the step.
constexpr double lcInstructionsMinPictureGain = 1.4; // How much larger it must get if the pictures in the callouts get smaller.
constexpr double lcInstructionsUnlimited = 1.0e6;

lcInstructionsPartsLayout lcLayoutInstructionsParts(const std::vector<lcInstructionsPartSize>& Parts, size_t First, const QSizeF& Area, double Scale)
{
	lcInstructionsPartsLayout Layout;
	double Top = 0.0;
	double Width = 0.0;
	size_t RowStart = First;

	while (RowStart < Parts.size())
	{
		std::vector<QSizeF> Images;
		double RowWidth = 0.0, ImageHeight = 0.0, TextHeight = 0.0;

		for (size_t Index = RowStart; Index < Parts.size(); Index++)
		{
			const lcInstructionsPartSize& Part = Parts[Index];
			QSizeF Image = Part.Image * Scale;
			const QSizeF MaxImage(Area.width(), qMax(Area.height() - Part.Text.height(), Area.height() / 4.0));

			if (Image.width() > MaxImage.width() || Image.height() > MaxImage.height())
				Image.scale(MaxImage, Qt::KeepAspectRatio);

			const double PartWidth = qMin(qMax(Image.width(), Part.Text.width()), Area.width());
			const double NewWidth = RowWidth + (Images.empty() ? 0.0 : lcInstructionsPartSpacing) + PartWidth;

			if (!Images.empty() && NewWidth > Area.width())
				break;

			Images.push_back(Image);
			RowWidth = NewWidth;
			ImageHeight = qMax(ImageHeight, Image.height());
			TextHeight = qMax(TextHeight, Part.Text.height());
		}

		if (RowStart != First && Top + ImageHeight + TextHeight > Area.height())
			break;

		double Left = 0.0;

		for (size_t Index = 0; Index < Images.size(); Index++)
		{
			const QSizeF& Image = Images[Index];
			const QSizeF& Text = Parts[RowStart + Index].Text;
			const double PartWidth = qMin(qMax(Image.width(), Text.width()), Area.width());

			// The texts of a row are next to each other, with the images on top of them.
			Layout.Parts.push_back({ QRectF(QPointF(Left + (PartWidth - Image.width()) / 2.0, Top + ImageHeight - Image.height()), Image),
				QRectF(Left, Top + ImageHeight, PartWidth, Text.height()) });

			Left += PartWidth + lcInstructionsPartSpacing;
		}

		Width = qMax(Width, RowWidth);
		Layout.Size = QSizeF(Width, Top + ImageHeight + TextHeight);
		Top = Layout.Size.height() + lcInstructionsPartSpacing;
		RowStart += Images.size();
	}

	return Layout;
}

lcInstructionsCellLayout lcLayoutInstructionsCell(const QRectF& Cell, const lcInstructionsCellContent& Content, double MaxPartsHeight)
{
	lcInstructionsCellLayout Layout;
	QRectF Area = Cell;

	if (Content.TitleHeight > 0.0)
	{
		Layout.Title = QRectF(Area.left(), Area.top(), Area.width(), qMin(Content.TitleHeight, Area.height() / 4.0));
		Area.setTop(Layout.Title.bottom());
	}

	double HeaderHeight = 0.0;
	double PartsLeft = Area.left();

	if (!Content.Number.isEmpty())
	{
		Layout.Number = QRectF(Area.topLeft(), Content.Number.boundedTo(QSizeF(Area.width(), Area.height() / 3.0)));
		HeaderHeight = Layout.Number.height();
		PartsLeft = Layout.Number.right() + lcInstructionsPartSpacing;
	}

	Layout.Complete = Content.Parts.empty();

	if (!Layout.Complete)
	{
		const QSizeF Padding(lcInstructionsBoxPadding * 2.0, lcInstructionsBoxPadding * 2.0);
		const QSizeF PartsArea = QSizeF(Area.right() - PartsLeft, Area.height() * MaxPartsHeight) - Padding;

		if (PartsArea.width() > 1.0 && PartsArea.height() > 1.0)
		{
			for (const double Scale : { 1.0, 0.85, 0.7, 0.6, 0.5 })
			{
				const lcInstructionsPartsLayout Parts = lcLayoutInstructionsParts(Content.Parts, 0, PartsArea, Scale);

				if (Parts.Parts.size() != Content.Parts.size() || Parts.Size.height() > PartsArea.height())
					continue;

				Layout.Complete = true;
				Layout.PartsBox = QRectF(QPointF(PartsLeft, Area.top()), Parts.Size + Padding);
				Layout.Parts = Parts.Parts;

				for (lcInstructionsPartRects& Part : Layout.Parts)
				{
					Part.Image.translate(Layout.PartsBox.topLeft() + QPointF(lcInstructionsBoxPadding, lcInstructionsBoxPadding));
					Part.Text.translate(Layout.PartsBox.topLeft() + QPointF(lcInstructionsBoxPadding, lcInstructionsBoxPadding));
				}

				HeaderHeight = qMax(HeaderHeight, Layout.PartsBox.height());
				break;
			}
		}
	}

	if (HeaderHeight > 0.0)
		Area.setTop(qMin(Area.top() + HeaderHeight + lcInstructionsPartSpacing, Area.bottom() - Area.height() / 4.0));

	Layout.Image = Area;

	return Layout;
}

// Places the steps of a callout in rows, with the size that they need. The parts are next to the number of their step, and the picture is below them.
static lcInstructionsCalloutLayout lcLayoutInstructionsCallout(const lcInstructionsCalloutContent& Content, int Columns, const QSizeF& ImageSize, double PartsScale)
{
	double CellWidth = ImageSize.width();

	// No part is smaller than the others, so the widest one can need more room.
	for (const lcInstructionsCalloutStepContent& Step : Content.Steps)
		for (const lcInstructionsPartSize& Part : Step.Parts)
			CellWidth = qMax(CellWidth, (Step.Number.isEmpty() ? 0.0 : Step.Number.width() + lcInstructionsPartSpacing) + qMax(Part.Image.width() * PartsScale, Part.Text.width()));

	const int UsedColumns = qMin(Columns, static_cast<int>(Content.Steps.size()));
	const double Spacing = (UsedColumns - 1) * lcInstructionsCellSpacing;

	// Makes some room for a long name.
	CellWidth = qMax(CellWidth, (qMin(Content.Title.width(), ImageSize.width() * 1.5) - Spacing) / UsedColumns);

	const double Width = UsedColumns * CellWidth + Spacing;
	lcInstructionsCalloutLayout Layout;
	double Top = lcInstructionsBoxPadding;

	if (!Content.Title.isEmpty())
	{
		Layout.Title = QRectF(lcInstructionsBoxPadding, Top, Width, Content.Title.height());
		Top = Layout.Title.bottom() + lcInstructionsPartSpacing / 2.0;
	}

	for (size_t RowStart = 0; RowStart < Content.Steps.size(); RowStart += UsedColumns)
	{
		const size_t RowEnd = qMin(RowStart + UsedColumns, Content.Steps.size());
		double HeaderHeight = 0.0;

		for (size_t Index = RowStart; Index < RowEnd; Index++)
		{
			const lcInstructionsCalloutStepContent& Step = Content.Steps[Index];
			const double Left = lcInstructionsBoxPadding + (Index - RowStart) * (CellWidth + lcInstructionsCellSpacing);
			lcInstructionsCalloutStepLayout StepLayout;
			double PartsLeft = Left;

			if (!Step.Number.isEmpty())
			{
				StepLayout.Number = QRectF(QPointF(Left, Top), Step.Number);
				HeaderHeight = qMax(HeaderHeight, Step.Number.height());
				PartsLeft = StepLayout.Number.right() + lcInstructionsPartSpacing;
			}

			if (!Step.Parts.empty())
			{
				// Rounding must not break a row.
				const QSizeF PartsArea(Left + CellWidth - PartsLeft + 0.001, lcInstructionsUnlimited);
				lcInstructionsPartsLayout Parts = lcLayoutInstructionsParts(Step.Parts, 0, PartsArea, PartsScale);

				for (lcInstructionsPartRects& Part : Parts.Parts)
				{
					Part.Image.translate(PartsLeft, Top);
					Part.Text.translate(PartsLeft, Top);
				}

				StepLayout.Parts = std::move(Parts.Parts);
				HeaderHeight = qMax(HeaderHeight, Parts.Size.height());
			}

			StepLayout.Rect = QRectF(Left, Top, CellWidth, 0.0);
			Layout.Steps.push_back(std::move(StepLayout));
		}

		const double ImageTop = Top + (HeaderHeight > 0.0 ? HeaderHeight + lcInstructionsPartSpacing / 2.0 : 0.0);

		// The pictures of a row are next to each other.
		for (size_t Index = RowStart; Index < RowEnd; Index++)
		{
			lcInstructionsCalloutStepLayout& Step = Layout.Steps[Index];

			Step.Image = QRectF(Step.Rect.left(), ImageTop, CellWidth, ImageSize.height());
			Step.Rect.setBottom(Step.Image.bottom());
		}

		Top = ImageTop + ImageSize.height() + lcInstructionsPartSpacing;
	}

	Layout.Box = QRectF(0.0, 0.0, Width + lcInstructionsBoxPadding * 2.0, Top - lcInstructionsPartSpacing + lcInstructionsBoxPadding);

	return Layout;
}

void lcMoveInstructionsCallout(lcInstructionsCalloutLayout& Layout, const QPointF& Offset)
{
	Layout.Box.translate(Offset);
	Layout.Title.translate(Offset);

	for (lcInstructionsCalloutStepLayout& Step : Layout.Steps)
	{
		Step.Rect.translate(Offset);
		Step.Number.translate(Offset);
		Step.Image.translate(Offset);

		for (lcInstructionsPartRects& Part : Step.Parts)
		{
			Part.Image.translate(Offset);
			Part.Text.translate(Offset);
		}
	}
}

// Moves the boxes to the right or the bottom side of the area. They are above each other on the right, and next to each other at the bottom.
static lcInstructionsCalloutsLayout lcPlaceInstructionsCallouts(const QRectF& Area, std::vector<lcInstructionsCalloutLayout> Callouts, bool Right)
{
	const double MaxWidth = Right ? 0.0 : Area.width();
	std::vector<QPointF> Positions;
	double Left = 0.0, Top = 0.0, RowHeight = 0.0, Width = 0.0;

	for (const lcInstructionsCalloutLayout& Callout : Callouts)
	{
		if (Left > 0.0 && Left + Callout.Box.width() > MaxWidth)
		{
			Left = 0.0;
			Top += RowHeight + lcInstructionsPartSpacing;
			RowHeight = 0.0;
		}

		Positions.emplace_back(Left, Top);
		RowHeight = qMax(RowHeight, Callout.Box.height());
		Width = qMax(Width, Left + Callout.Box.width());
		Left += Callout.Box.width() + lcInstructionsPartSpacing;
	}

	const QSizeF Size(Width, Top + RowHeight);
	lcInstructionsCalloutsLayout Layout;

	Layout.Image = Right ? Area.adjusted(0.0, 0.0, -Size.width() - lcInstructionsCellSpacing, 0.0) : Area.adjusted(0.0, 0.0, 0.0, -Size.height() - lcInstructionsCellSpacing);

	if (Size.width() > Area.width() || Size.height() > Area.height() || Layout.Image.width() < Area.width() * lcInstructionsMinPicture || Layout.Image.height() < Area.height() * lcInstructionsMinPicture)
		return Layout;

	const QPointF Corner(Right ? Area.right() - Size.width() : Area.left(), Right ? Area.top() : Area.bottom() - Size.height());

	for (size_t Index = 0; Index < Callouts.size(); Index++)
		lcMoveInstructionsCallout(Callouts[Index], Corner + Positions[Index]);

	Layout.Callouts = std::move(Callouts);
	Layout.Complete = true;

	return Layout;
}

lcInstructionsCalloutsLayout lcLayoutInstructionsCallouts(const QRectF& Area, const std::vector<lcInstructionsCalloutContent>& Callouts, const QSizeF& ModelSize, double Scale)
{
	const double MaxWidth = qMax(lcInstructionsCalloutWidth * Scale, lcInstructionsCalloutMinWidth);
	lcInstructionsCalloutsLayout Best;
	double BestScale = 0.0;
	size_t MaxColumns = 1;

	for (const lcInstructionsCalloutContent& Callout : Callouts)
		MaxColumns = qMax(MaxColumns, Callout.Steps.size());

	for (const double Size : { 1.0, 0.85, 0.7, 0.55 })
	{
		const QSizeF ImageSize(MaxWidth * Size, MaxWidth * Size * lcInstructionsCalloutHeight);

		if (ImageSize.width() < lcInstructionsCalloutMinWidth)
			break;

		// Smaller pictures in the callouts must make the one of the step noticeably larger.
		double MinScale = BestScale * lcInstructionsMinPictureGain;
		double BestArea = 0.0;

		for (size_t Columns = 1; Columns <= MaxColumns; Columns++)
		{
			std::vector<lcInstructionsCalloutLayout> Boxes;

			for (const lcInstructionsCalloutContent& Callout : Callouts)
				Boxes.push_back(lcLayoutInstructionsCallout(Callout, static_cast<int>(Columns), ImageSize, qMin(1.0, Size + 0.15)));

			for (const bool Right : { true, false })
			{
				lcInstructionsCalloutsLayout Layout = lcPlaceInstructionsCallouts(Area, Boxes, Right);
				const double PictureScale = qMin(Layout.Image.width() / qMax(ModelSize.width(), 1.0), Layout.Image.height() / qMax(ModelSize.height(), 1.0));
				const double PictureArea = Layout.Image.width() * Layout.Image.height();

				// If the model has the same size, the one that leaves more room looks better.
				if (!Layout.Complete || PictureScale < MinScale * 0.999 || (PictureScale < MinScale * 1.001 && PictureArea <= BestArea))
					continue;

				MinScale = BestScale = PictureScale;
				BestArea = PictureArea;
				Best = std::move(Layout);
			}
		}
	}

	return Best;
}

QRectF lcPlaceInstructionsRect(const QRectF& Rect, const QRectF& Cell, const QRectF& Page, const QSizeF& MinSize)
{
	const QSizeF Size = QSizeF(Rect.width() * Cell.width(), Rect.height() * Cell.height()).expandedTo(MinSize).boundedTo(Page.size());
	const double Left = Cell.left() + Rect.left() * Cell.width();
	const double Top = Cell.top() + Rect.top() * Cell.height();

	return QRectF(QPointF(qBound(Page.left(), Left, Page.right() - Size.width()), qBound(Page.top(), Top, Page.bottom() - Size.height())), Size);
}

// Returns how far the closest of the positions is from a line, or nothing if all of them are too far away.
static double lcGetInstructionsSnapOffset(const std::vector<double>& Positions, const std::vector<double>& Lines, double Distance)
{
	double Offset = 0.0;
	double Closest = Distance;

	for (const double Position : Positions)
	{
		for (const double Line : Lines)
		{
			if (qAbs(Line - Position) >= Closest)
				continue;

			Closest = qAbs(Line - Position);
			Offset = Line - Position;
		}
	}

	return Offset;
}

QRectF lcSnapInstructionsRect(const QRectF& Rect, Qt::Edges Edges, const std::vector<double>& VerticalLines, const std::vector<double>& HorizontalLines, double Distance)
{
	QRectF Snapped = Rect;

	if (!Edges)
	{
		Snapped.translate(lcGetInstructionsSnapOffset({ Rect.left(), Rect.right() }, VerticalLines, Distance), lcGetInstructionsSnapOffset({ Rect.top(), Rect.bottom() }, HorizontalLines, Distance));

		return Snapped;
	}

	if (Edges & Qt::LeftEdge)
		Snapped.setLeft(Rect.left() + lcGetInstructionsSnapOffset({ Rect.left() }, VerticalLines, Distance));

	if (Edges & Qt::RightEdge)
		Snapped.setRight(Rect.right() + lcGetInstructionsSnapOffset({ Rect.right() }, VerticalLines, Distance));

	if (Edges & Qt::TopEdge)
		Snapped.setTop(Rect.top() + lcGetInstructionsSnapOffset({ Rect.top() }, HorizontalLines, Distance));

	if (Edges & Qt::BottomEdge)
		Snapped.setBottom(Rect.bottom() + lcGetInstructionsSnapOffset({ Rect.bottom() }, HorizontalLines, Distance));

	return Snapped;
}

QRectF lcGetInstructionsRelativeRect(const QRectF& Rect, const QRectF& Cell)
{
	return QRectF((Rect.left() - Cell.left()) / Cell.width(), (Rect.top() - Cell.top()) / Cell.height(), Rect.width() / Cell.width(), Rect.height() / Cell.height());
}

lcInstructionsPartsBoxLayout lcLayoutInstructionsPartsBox(const std::vector<lcInstructionsPartSize>& Parts, const QSizeF& Size)
{
	constexpr double MinScale = 0.5;
	const QSizeF Padding(lcInstructionsBoxPadding * 2.0, lcInstructionsBoxPadding * 2.0);
	QSizeF Area = Size - Padding;
	lcInstructionsPartsBoxLayout Layout;
	lcInstructionsPartsLayout PartsLayout;

	for (const lcInstructionsPartSize& Part : Parts)
		Area.setWidth(qMax(Area.width(), qMax(Part.Image.width() * MinScale, Part.Text.width())));

	Layout.Enlarged = Area.width() > Size.width() - Padding.width() + 0.001;

	for (const double Scale : { 1.0, 0.85, 0.7, 0.6, MinScale })
	{
		// The height has no limit, so that a part doesn't get smaller than the others.
		PartsLayout = lcLayoutInstructionsParts(Parts, 0, QSizeF(Area.width(), lcInstructionsUnlimited), Scale);

		const bool Wide = std::any_of(Parts.begin(), Parts.end(), [&](const lcInstructionsPartSize& Part) { return Part.Image.width() * Scale > Area.width() + 0.001; });

		if (!Wide && PartsLayout.Size.height() <= Area.height() + 0.001)
			break;
	}

	if (PartsLayout.Size.height() > Area.height() + 0.001)
	{
		Area.setHeight(PartsLayout.Size.height());
		Layout.Enlarged = true;
	}

	Layout.Size = Area + Padding;
	Layout.Parts = std::move(PartsLayout.Parts);

	for (lcInstructionsPartRects& Part : Layout.Parts)
	{
		Part.Image.translate(lcInstructionsBoxPadding, lcInstructionsBoxPadding);
		Part.Text.translate(lcInstructionsBoxPadding, lcInstructionsBoxPadding);
	}

	return Layout;
}

lcInstructionsCalloutBoxLayout lcLayoutInstructionsCalloutBox(const lcInstructionsCalloutContent& Content, const QSizeF& Size, double Scale)
{
	const double MaxWidth = qMax(lcInstructionsCalloutWidth * Scale, lcInstructionsCalloutMinWidth);
	const int MaxColumns = static_cast<int>(Content.Steps.size());
	lcInstructionsCalloutBoxLayout Layout;
	double BestExcess = 0.0;

	for (const double ImageScale : { 3.0, 2.5, 2.0, 1.7, 1.5, 1.3, 1.15, 1.0, 0.85, 0.7, 0.55 })
	{
		const double Width = qMax(MaxWidth * ImageScale, lcInstructionsCalloutMinWidth);

		for (int Columns = 1; Columns <= MaxColumns; Columns++)
		{
			lcInstructionsCalloutLayout Callout = lcLayoutInstructionsCallout(Content, Columns, QSizeF(Width, Width * lcInstructionsCalloutHeight), qMin(1.0, ImageScale + 0.15));
			const double Excess = qMax(Callout.Box.width() - Size.width(), 0.0) + qMax(Callout.Box.height() - Size.height(), 0.0);

			if (!Layout.Callout.Steps.empty() && Excess >= BestExcess)
				continue;

			BestExcess = Excess;
			Layout.Callout = std::move(Callout);
		}

		if (BestExcess < 0.001)
			break;
	}

	Layout.Enlarged = BestExcess >= 0.001;
	Layout.Callout.Box.setSize(Layout.Callout.Box.size().expandedTo(Size));

	return Layout;
}

std::vector<QRectF> lcGetInstructionsCells(const QRectF& Area, int Rows, int Columns, bool Vertical)
{
	// Small pages can have more spaces than room for them.
	const double HorizontalSpacing = qMin(lcInstructionsCellSpacing, Area.width() / Columns / 10.0);
	const double VerticalSpacing = qMin(lcInstructionsCellSpacing, Area.height() / Rows / 10.0);
	const double Width = (Area.width() - (Columns - 1) * HorizontalSpacing) / Columns;
	const double Height = (Area.height() - (Rows - 1) * VerticalSpacing) / Rows;
	std::vector<QRectF> Cells;

	for (int Index = 0; Index < Rows * Columns; Index++)
	{
		const int Row = Vertical ? Index % Rows : Index / Columns;
		const int Column = Vertical ? Index / Rows : Index % Columns;

		Cells.emplace_back(Area.left() + Column * (Width + HorizontalSpacing), Area.top() + Row * (Height + VerticalSpacing), Width, Height);
	}

	return Cells;
}
