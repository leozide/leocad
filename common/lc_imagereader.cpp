#include "lc_global.h"
#include "lc_imagereader.h"

#include <QImageReader>

static QString lcImageTr(const char* Text)
{
	return QCoreApplication::translate("lcImageReader", Text);
}

static QByteArray lcGetImageFormat(const QByteArray& Data)
{
	if (Data.startsWith(QByteArray("\x89PNG\r\n\x1a\n", 8)))
		return QByteArray("png");

	if (Data.startsWith(QByteArray("\xff\xd8\xff", 3)))
		return QByteArray("jpeg");

	return QByteArray();
}

// Every scan of a progressive picture goes over all pixels again, so a small file could keep the decoder busy for a long time.
static bool lcHasTooManyScans(const QByteArray& Data)
{
	const QByteArray StartOfScan("\xff\xda", 2);
	int Count = 0;

	for (int Position = Data.indexOf(StartOfScan); Position != -1; Position = Data.indexOf(StartOfScan, Position + 2))
		if (++Count > 100)
			return true;

	return false;
}

// The decoder fills the missing part of a picture with gray, and doesn't report it as an error.
static bool lcHasEndOfImage(const QByteArray& Data)
{
	return Data.lastIndexOf(QByteArray("\xff\xd9", 2)) > Data.lastIndexOf(QByteArray("\xff\xda", 2));
}

static lcResult<QSize> lcStartReading(const QByteArray& Data, QBuffer& Buffer, QImageReader& Reader)
{
	if (Data.size() > lcImageLimits::MaxFileSize)
		return lcUnexpected(lcImageTr("The picture has more than %1 MiB.").arg(lcImageLimits::MaxFileSize / (1024 * 1024)));

	const QByteArray Format = lcGetImageFormat(Data);

	if (Format.isEmpty())
		return lcUnexpected(lcImageTr("The picture is not a PNG or JPEG file."));

	if (Format == "jpeg" && lcHasTooManyScans(Data))
		return lcUnexpected(lcImageTr("The picture has too many scans."));

	Buffer.setData(Data);
	Buffer.open(QIODevice::ReadOnly);
	Reader.setAutoDetectImageFormat(false);
	Reader.setFormat(Format);
	Reader.setDevice(&Buffer);

	const QSize Size = Reader.size();

	if (Size.isEmpty())
		return lcUnexpected(lcImageTr("The size of the picture can't be read, the file is damaged."));

	if (Size.width() > lcImageLimits::MaxSide || Size.height() > lcImageLimits::MaxSide || static_cast<qint64>(Size.width()) * Size.height() > lcImageLimits::MaxPixels)
	{
		return lcUnexpected(lcImageTr("The picture has %1 x %2 pixels, more than %3 on a side or %4 megapixels can't be read.")
			.arg(QString::number(Size.width()), QString::number(Size.height()), QString::number(lcImageLimits::MaxSide), QString::number(lcImageLimits::MaxPixels / (1024 * 1024))));
	}

	return Size;
}

lcResult<QSize> lcReadUntrustedImageSize(const QByteArray& Data)
{
	QBuffer Buffer;
	QImageReader Reader;

	return lcStartReading(Data, Buffer, Reader);
}

static lcResult<QImage> lcReadImage(const QByteArray& Data, bool ApplyOrientation)
{
	QBuffer Buffer;
	QImageReader Reader;
	const lcResult<QSize> Size = lcStartReading(Data, Buffer, Reader);

	if (!Size)
		return lcUnexpected(Size.error());

	Reader.setAutoTransform(ApplyOrientation);

	QImage Image;

	const bool Complete = Reader.format() != "jpeg" || lcHasEndOfImage(Data);

	// The size of the result is checked as well, so that nothing depends on the decoder using the header that was read before.
	if (!Complete || !Reader.read(&Image) || (Image.size() != Size.value() && !(ApplyOrientation && Image.size() == Size.value().transposed())))
		return lcUnexpected(lcImageTr("The picture can't be read, the file is damaged."));

	return Image;
}

lcResult<QImage> lcReadUntrustedImage(const QByteArray& Data)
{
	return lcReadImage(Data, false);
}

lcResult<QImage> lcReadPicture(const QByteArray& Data)
{
	return lcReadImage(Data, true);
}

lcResult<QImage> lcReadPictureFile(const QString& FileName)
{
	const QFileInfo Info(FileName);

	if (!Info.isFile())
		return lcUnexpected(Info.exists() ? lcImageTr("The picture is not a file.") : lcImageTr("The file does not exist."));

	QFile File(FileName);

	if (!File.open(QIODevice::ReadOnly))
		return lcUnexpected(lcImageTr("The file can't be opened."));

	return lcReadPicture(File.read(lcImageLimits::MaxFileSize + 1));
}

lcResult<QImage> lcReadUntrustedImage(QIODevice& Device)
{
	// Pipes and devices have no size, and could go on forever.
	if (Device.isSequential())
		return lcUnexpected(lcImageTr("The picture is not a file."));

	const qint64 Position = Device.pos();
	const QByteArray Data = Device.read(lcImageLimits::MaxFileSize + 1);

	if (!Device.seek(Position))
		return lcUnexpected(lcImageTr("The picture can't be read."));

	return lcReadUntrustedImage(Data);
}
