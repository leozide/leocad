#include "lc_global.h"
#include "lc_instructionslayout.h"

constexpr double lcInstructionsPartSpacing = 8.0;
constexpr double lcInstructionsBoxPadding = 6.0;
constexpr double lcInstructionsCellSpacing = 12.0;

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
