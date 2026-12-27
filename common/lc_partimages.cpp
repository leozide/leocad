#include "lc_global.h"
#include "lc_partimages.h"
#include "lc_application.h"
#include "lc_context.h"
#include "lc_model.h"
#include "lc_piecedata.h"
#include "lc_renderoptions.h"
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

static lcMatrix44 lcGetPartImageViewMatrix()
{
	return lcMatrix44LookAt(lcVector3(-100.0f, -100.0f, 75.0f), lcVector3(0.0f, 0.0f, 0.0f), lcVector3(0.0f, 0.0f, 1.0f));
}

// Returns the bounds of a part as it's seen in the picture, with room for its lines.
static lcBoundingBox lcGetPartImageBounds(const lcPieceData* PieceData)
{
	lcBoundingBox Bounds = lcTransformBox(PieceData->GetBoundingBox(), lcGetPartImageViewMatrix());

	if (PieceData->IsModel())
	{
		// The box around all pieces is a lot larger than what is seen of them.
		const std::vector<lcVector3> Points = PieceData->GetModel()->GetStepBoundingBoxPoints(LC_STEP_MAX);

		if (!Points.empty())
		{
			const lcMatrix44 ViewMatrix = lcGetPartImageViewMatrix();

			Bounds = { lcVector3(FLT_MAX, FLT_MAX, FLT_MAX), lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX) };

			for (const lcVector3& Point : Points)
			{
				const lcVector3 ViewPoint = lcMul31(Point, ViewMatrix);

				Bounds.Min = lcMin(Bounds.Min, ViewPoint);
				Bounds.Max = lcMax(Bounds.Max, ViewPoint);
			}
		}
	}

	Bounds.Min -= lcVector3(1.0f, 1.0f, 1.0f);
	Bounds.Max += lcVector3(1.0f, 1.0f, 1.0f);

	return Bounds;
}

QSizeF lcGetPartImageSize(const lcPieceData* PieceData)
{
	const lcBoundingBox Bounds = lcGetPartImageBounds(PieceData);

	return QSizeF(Bounds.Max.x - Bounds.Min.x, Bounds.Max.y - Bounds.Min.y);
}

lcResult<QImage> lcRenderPartImage(const lcPieceData* PieceData, int ColorIndex, const QSize& Size, const lcRenderOptions& Options)
{
	lcScopedGLContextState GLState;

	if (!lcContext::GetGlobalOffscreenContext())
		return lcUnexpected(lcModel::tr("Could not create the pieces list framebuffer."));

	const lcBoundingBox Bounds = lcGetPartImageBounds(PieceData);
	lcView View(lcViewType::PartsList, nullptr);

	View.SetRenderOptions(Options);
	View.SetOffscreenContext();
	View.MakeCurrent();

	if (!View.BeginRenderToImage(Size.width(), Size.height()))
		return lcUnexpected(lcModel::tr("Could not create the pieces list framebuffer."));

	lcContext* const Context = View.mContext;
	lcScene Scene;

	Context->SetViewport(0, 0, Size.width(), Size.height());
	Context->SetDefaultState();
	Context->SetProjectionMatrix(lcMatrix44Ortho(Bounds.Min.x, Bounds.Max.x, Bounds.Min.y, Bounds.Max.y, -Bounds.Max.z - 10.0f, -Bounds.Min.z + 10.0f));
	Context->ClearColorAndDepth(lcVector4(0.0f, 0.0f, 0.0f, 0.0f));

	Scene.SetRenderOptions(Options);
	Scene.SetRequireCompleteAssets(true);
	Scene.SetAllowLOD(false);
	Scene.Begin(lcGetPartImageViewMatrix());

	PieceData->AddRenderMeshes(&Scene, lcMatrix44Identity(), ColorIndex, lcRenderMeshState::Default, true);

	Scene.End();

	Context->SetLineWidth(Options.LineWidth.value_or(1.0f));
	Scene.Draw(Context, {});
	View.UnbindRenderFramebuffer();

	const QImage Image = View.GetRenderFramebufferImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);

	View.EndRenderToImage();
	Context->ClearResources();

	if (Image.isNull())
		return lcUnexpected(lcModel::tr("Could not read the pieces list image."));

	return Image;
}
