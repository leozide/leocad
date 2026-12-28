#include "lc_global.h"
#include "lc_rendertarget.h"
#include "lc_context.h"

bool lcRenderTarget::Initialize(int Width, int Height, bool Multisample)
{
	QOpenGLContext* Context = QOpenGLContext::currentContext();

	if (!Context || Width <= 0 || Height <= 0)
		return false;

	if (IsValid())
		return mContext == Context && mImage.size() == QSize(Width, Height);

	QImage Image(Width, Height, QImage::Format_ARGB32_Premultiplied);

	if (Image.isNull())
		return false;

	GLint MaxTextureSize = 0;
	Context->functions()->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &MaxTextureSize);
	int TileLimit = qMin(static_cast<int>(MaxTextureSize), 2048);
	const int Samples = !Multisample ? 0 : QSurfaceFormat::defaultFormat().samples();

	if (Samples > 1)
		TileLimit /= Samples;

	if (TileLimit <= 0)
		return false;

	const QSize TileSize(qMin(Width, TileLimit), qMin(Height, TileLimit));
	const lcScopedGLContextState GLState;
	QOpenGLFramebufferObjectFormat Format;
	Format.setAttachment(QOpenGLFramebufferObject::Depth);

	if (Samples > 1)
		Format.setSamples(Samples);

	std::unique_ptr<QOpenGLFramebufferObject> Framebuffer = std::make_unique<QOpenGLFramebufferObject>(TileSize, Format);

	if (!Framebuffer->isValid())
		return false;

	mImage = std::move(Image);
	mFramebuffer = std::move(Framebuffer);
	mContext = Context;
	mTileSize = TileSize;
	return true;
}

bool lcRenderTarget::IsValid() const
{
	return mFramebuffer && mContext;
}

bool lcRenderTarget::Bind() const
{
	return IsValid() && QOpenGLContext::currentContext() == mContext && mFramebuffer->bind();
}

int lcRenderTarget::GetTileColumnCount() const
{
	return (mImage.width() - 1) / mTileSize.width() + 1;
}

int lcRenderTarget::GetTileRowCount() const
{
	return (mImage.height() - 1) / mTileSize.height() + 1;
}

QRect lcRenderTarget::GetTile(int Column, int Row) const
{
	const int X = Column * mTileSize.width();
	const int Y = Row * mTileSize.height();
	return QRect(X, Y, qMin(mTileSize.width(), mImage.width() - X), qMin(mTileSize.height(), mImage.height() - Y));
}

QImage lcRenderTarget::ReadFramebuffer() const
{
	if (!IsValid() || QOpenGLContext::currentContext() != mContext)
		return QImage();

	const lcScopedGLContextState GLState;
	return mFramebuffer->toImage();
}

bool lcRenderTarget::ReadTile(const QRect& Tile)
{
	if (!IsValid() || !Tile.isValid() || Tile.left() < 0 || Tile.top() < 0 ||
		Tile.right() >= mImage.width() || Tile.bottom() >= mImage.height())
		return false;

	// Check endpoints before calculating extents, which QRect stores as ints.
	const int Width = Tile.width();
	const int Height = Tile.height();
	const QSize FramebufferSize = mFramebuffer->size();

	if (Width > FramebufferSize.width() || Height > FramebufferSize.height())
		return false;

	const QImage TileImage = ReadFramebuffer().convertToFormat(QImage::Format_ARGB32_Premultiplied);

	if (TileImage.isNull() || Width > TileImage.width() || Height > TileImage.height())
		return false;

	const QImage OriginalImage = mImage.isDetached() ? QImage() : mImage;
	uchar* ImageData = mImage.bits();

	if (!ImageData)
	{
		if (!OriginalImage.isNull())
			mImage = OriginalImage;

		return false;
	}

	// The tile origin is in GL coordinates, while both images are stored top down.
	const int SourceY = TileImage.height() - Height;
	const int DestinationY = mImage.height() - Tile.y() - Height;
	const qsizetype RowBytes = mImage.bytesPerLine();

	for (int Row = 0; Row < Height; Row++)
		memcpy(ImageData + (DestinationY + Row) * RowBytes + static_cast<qsizetype>(Tile.x()) * 4,
			TileImage.constScanLine(SourceY + Row), static_cast<size_t>(Width) * 4);

	return true;
}
