#pragma once

class lcRenderTarget
{
public:
	bool Initialize(int Width, int Height, bool Multisample = true);
	bool IsValid() const;
	bool Bind() const;

	QSize GetImageSize() const
	{
		return mImage.size();
	}

	int GetTileColumnCount() const;
	int GetTileRowCount() const;
	QRect GetTile(int Column, int Row) const;

	QImage ReadFramebuffer() const;
	bool ReadTile(const QRect& Tile);

	const QImage& GetImage() const
	{
		return mImage;
	}

private:
	QImage mImage;
	std::unique_ptr<QOpenGLFramebufferObject> mFramebuffer;
	QPointer<QOpenGLContext> mContext;
	QSize mTileSize;
};
