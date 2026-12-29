#pragma once

#include "lc_result.h"

// Pictures in models, in the folders of models and from MCP clients can come from anywhere. They are only read with the functions in this file.
struct lcImageLimits
{
	static constexpr qint64 MaxFileSize = 8 * 1024 * 1024;
	static constexpr int MaxSide = 8192;
	static constexpr qint64 MaxPixels = 32 * 1024 * 1024;
	// Of all embedded pictures of a project.
	static constexpr qint64 MaxProjectPixels = 256 * 1024 * 1024;
	static constexpr int MaxProjectPictures = 4096;
};

// Returns the size of a PNG or JPEG picture without decoding it, or an error if it's too large to be read.
lcResult<QSize> lcReadUntrustedImageSize(const QByteArray& Data);

// Decodes a PNG or JPEG picture.
lcResult<QImage> lcReadUntrustedImage(const QByteArray& Data);

// The same for a picture that the user or a client takes in, like it's shown by other programs. Cameras only write down how the picture has to be turned.
lcResult<QImage> lcReadPicture(const QByteArray& Data);

// Only opens regular files that aren't too large, because the program would wait for the other side of a pipe.
lcResult<QImage> lcReadPictureFile(const QString& FileName);

// Decodes the rest of a file, and leaves it at its position.
lcResult<QImage> lcReadUntrustedImage(QIODevice& Device);
