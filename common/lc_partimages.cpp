#include "lc_global.h"
#include "lc_partimages.h"
#include "lc_application.h"
#include "lc_context.h"
#include "lc_model.h"
#include "lc_piecedata.h"
#include "lc_scene.h"
#include "lc_view.h"

std::vector<lcPartImage> lcGetPartImages(const lcPartsList& PartsList, bool KeepMissingParts)
{
	std::vector<lcPartImage> Images;

	for (const auto& PartIt : PartsList)
	{
		const lcPieceData* PieceData = PartIt.first;

		if (!KeepMissingParts && !PieceData->IsModel() && !PieceData->IsProject() && (PieceData->mState != lcAssetState::Loaded || !PieceData->GetMesh()))
			continue;

		for (const auto& ColorIt : PartIt.second)
		{
			Images.push_back(lcPartImage());
			lcPartImage& Image = Images.back();
			Image.PieceData = PartIt.first;
			Image.ColorIndex = ColorIt.first;
			Image.Count = ColorIt.second;
		}
	}

	auto ImageCompare = [](const lcPartImage& Image1, const lcPartImage& Image2)
	{
		if (Image1.ColorIndex != Image2.ColorIndex)
			return Image1.ColorIndex < Image2.ColorIndex;

		return strcmp(Image1.PieceData->m_strDescription, Image2.PieceData->m_strDescription) < 0;
	};

	std::sort(Images.begin(), Images.end(), ImageCompare);

	return Images;
}

lcResult<void> lcRenderPartImages(std::vector<lcPartImage>& Images, int ImageSize)
{
	lcView View(lcViewType::PartsList, nullptr);
	View.SetOffscreenContext();
	View.MakeCurrent();
	lcContext* Context = View.mContext;
	View.SetSize(ImageSize, ImageSize);

	if (!View.BeginRenderToImage(ImageSize, ImageSize))
		return lcUnexpected(lcModel::tr("Could not create the pieces list framebuffer."));

	float OrthoSize = 200.0f;

	lcMatrix44 ProjectionMatrix = lcMatrix44Ortho(-OrthoSize, OrthoSize, -OrthoSize, OrthoSize, -5000.0f, 5000.0f);
	const lcMatrix44 ViewMatrix = lcMatrix44LookAt(lcVector3(-100.0f, -100.0f, 75.0f), lcVector3(0.0f, 0.0f, 0.0f), lcVector3(0.0f, 0.0f, 1.0f));
	const int Viewport[4] = { 0, 0, ImageSize, ImageSize };

	float ExtraPixels = 0.0f;

	for (const lcPartImage& Image : Images)
	{
		const lcPieceData* PieceData = Image.PieceData;
		const lcBoundingBox& BoundingBox = PieceData->GetBoundingBox();

		lcVector3 Points[8];
		lcGetBoxCorners(BoundingBox.Min, BoundingBox.Max, Points);

		for (lcVector3& Point : Points)
		{
			Point = lcProjectPoint(Point, ViewMatrix, ProjectionMatrix, Viewport);

			ExtraPixels = qMax(ExtraPixels, -Point.x);
			ExtraPixels = qMax(ExtraPixels, Point.x - ImageSize);
			ExtraPixels = qMax(ExtraPixels, -Point.y);
			ExtraPixels = qMax(ExtraPixels, Point.y - ImageSize);
		}
	}

	if (ExtraPixels)
	{
		OrthoSize += ExtraPixels * (2.0f * OrthoSize / ImageSize);
		ProjectionMatrix = lcMatrix44Ortho(-OrthoSize, OrthoSize, -OrthoSize, OrthoSize, -5000.0f, 5000.0f);
	}

	Context->SetViewport(0, 0, ImageSize, ImageSize);
	Context->SetDefaultState();
	Context->SetProjectionMatrix(ProjectionMatrix);

	bool RenderFailed = false;

	for (lcPartImage& Image : Images)
	{
		View.BindRenderFramebuffer();
		Context->ClearColorAndDepth(lcVector4(0.0f, 0.0f, 0.0f, 0.0f));

		lcScene Scene;

		const lcPreferences& Preferences = lcGetPreferences();
		lcShadingMode ShadingMode = Preferences.mShadingMode;
		if (ShadingMode == lcShadingMode::Wireframe)
			ShadingMode = lcShadingMode::Flat;

		Scene.SetShadingMode(ShadingMode);
		Scene.SetRequireCompleteAssets(true);
		Scene.SetAllowLOD(false);
		Scene.Begin(ViewMatrix);

		Image.PieceData->AddRenderMeshes(&Scene, lcMatrix44Identity(), Image.ColorIndex, lcRenderMeshState::Default, true);

		Scene.End();

		Scene.Draw(Context, {});

		View.UnbindRenderFramebuffer();
		Image.Image = View.GetRenderFramebufferImage().convertToFormat(QImage::Format_ARGB32);

		if (Image.Image.isNull())
		{
			RenderFailed = true;
			break;
		}
	}

	View.EndRenderToImage();
	Context->ClearResources();

	if (RenderFailed)
		return lcUnexpected(lcModel::tr("Could not read the pieces list image."));

	return lcResult<void>();
}

void lcCropPartImages(std::vector<lcPartImage>& Images, int ImageSize, bool KeepMissingParts)
{
	auto CalculateImageBounds = [](lcPartImage& Image)
	{
		const QImage& Thumbnail = Image.Image;
		const int Width = Thumbnail.width();
		const int Height = Thumbnail.height();

		int MinX = Width;
		int MinY = Height;
		int MaxX = 0;
		int MaxY = 0;

		for (int x = 0; x < Width; x++)
		{
			for (int y = 0; y < Height; y++)
			{
				if (qAlpha(Thumbnail.pixel(x, y)))
				{
					MinX = qMin(x, MinX);
					MinY = qMin(y, MinY);
					MaxX = qMax(x, MaxX);
					MaxY = qMax(y, MaxY);
				}
			}
		}

		Image.Bounds = QRect(QPoint(MinX, MinY), QPoint(MaxX, MaxY));
	};

	QtConcurrent::blockingMap(Images, CalculateImageBounds);

	if (KeepMissingParts)
	{
		for (lcPartImage& Image : Images)
			if (Image.Bounds.isEmpty())
				Image.Bounds = QRect(0, 0, qMin(64, ImageSize), qMin(64, ImageSize));
	}
	else
	{
		Images.erase(std::remove_if(Images.begin(), Images.end(), [](const lcPartImage& Image)
		{
			return Image.Bounds.isEmpty();
		}), Images.end());
	}
}

QSize lcArrangePartImages(std::vector<lcPartImage>& Images, int MaxWidth, int TextHeight)
{
	int CurrentHeight = 0;
	int ImageWidth = MaxWidth;

	for (const lcPartImage& Image : Images)
		CurrentHeight = qMax(Image.Bounds.height() + TextHeight, CurrentHeight);

	for (;;)
	{
		int CurrentWidth = 0;
		int CurrentX = 0;
		int CurrentY = 0;
		int ColumnWidth = 0;
		constexpr int Spacing = 20;
		int NextHeightIncrease = INT_MAX;

		for (lcPartImage& Image : Images)
		{
			if (CurrentY + Image.Bounds.height() + TextHeight > CurrentHeight)
			{
				const int NeededSpace = Image.Bounds.height() + TextHeight - (CurrentHeight - CurrentY);
				NextHeightIncrease = qMin(NeededSpace, NextHeightIncrease);

				CurrentY = 0;
				CurrentX += ColumnWidth + Spacing;
				ColumnWidth = 0;
			}

			Image.Position = QPoint(CurrentX, CurrentY);
			CurrentY += Image.Bounds.height() + TextHeight + Spacing;
			CurrentWidth = qMax(CurrentWidth, CurrentX + Image.Bounds.width());
			ColumnWidth = qMax(ColumnWidth, Image.Bounds.width());
		}

		if (CurrentWidth <= MaxWidth)
		{
			ImageWidth = CurrentWidth;
			break;
		}

		CurrentHeight += NextHeightIncrease;
	}

	return QSize(ImageWidth, CurrentHeight);
}
