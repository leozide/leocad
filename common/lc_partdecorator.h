#pragma once

#include "lc_math.h"
#include "lc_result.h"

class lcPiecesLibrary;
class lcPieceData;

// A flat face of a part where a picture can be printed on, in LDraw coordinates.
struct lcPartFace
{
	QString Id;
	lcVector3 Center;
	lcVector3 Right;
	lcVector3 Up;
	lcVector3 Normal;
	float Width = 0.0f;
	float Height = 0.0f;
	float Area = 0.0f;
};

struct lcPartFaces
{
	// The largest one is first.
	std::vector<lcPartFace> Faces;
	// Set if curved faces were left out.
	bool Curved = false;
};

enum class lcDecorationFit
{
	Contain,
	Cover,
	Stretch
};

// Limits for the parts of a project, so that it can be saved, sent and opened again.
constexpr qint64 LC_DECORATOR_MAX_PICTURES = 64;
constexpr qint64 LC_DECORATOR_MAX_PICTURES_SIZE = 32 * 1024 * 1024;
constexpr int LC_DECORATOR_MAX_TITLE_LENGTH = 200;

struct lcDecoration
{
	QImage Image;
	// The center of the picture on the face, from 0,0 for the top left corner to 1,1 for the bottom right corner.
	QPointF Position = QPointF(0.5, 0.5);
	lcDecorationFit Fit = lcDecorationFit::Contain;
	// Multiplies the size that the picture has after it was fit into the face.
	double Scale = 1.0;
	// Clockwise, in degrees.
	double Rotation = 0.0;
	// The file name of the part, or empty for one that only depends on the other settings.
	QString Name;
	// The description of the part, or empty for a default one.
	QString Title;
};

struct lcDecoratedPart
{
	QString Name;
	QString Title;
	QString Base;
	lcPartFace Face;
	QString PictureName;
	QByteArray Picture;
	// The lines of the part, without a FILE line and without the picture.
	QByteArray LDraw;
};

struct lcDecoratorLine;

// Prints pictures on the flat faces of library parts.
class lcPartDecorator
{
	Q_DECLARE_TR_FUNCTIONS(lcPartDecorator)

public:
	// Reads the geometry of a part of the library.
	static lcResult<lcPartDecorator> Open(lcPiecesLibrary* Library, const lcPieceData* PieceData);
	~lcPartDecorator();
	lcPartDecorator(lcPartDecorator&&);
	lcPartDecorator& operator=(lcPartDecorator&&);

	const QString& GetBase() const
	{
		return mBase;
	}

	const QString& GetDescription() const
	{
		return mDescription;
	}

	const lcPartFaces& GetFaces() const
	{
		return mFaces;
	}

	// Returns the size in pixels of the picture for a face.
	static constexpr int MaxPictureSize = 1024;
	static constexpr int MaxPhotoSize = 512; // For pictures with many details, which make the file of the project much larger.
	static constexpr int MaxPictureFileSize = 384 * 1024;

	static QSize GetPictureSize(const lcPartFace& Face, int MaxSize = MaxPictureSize);
	static lcResult<QImage> ComposePicture(const lcPartFace& Face, const lcDecoration& Decoration, int MaxSize = MaxPictureSize);

	// The title is a line of its own in the file, so it can't be anything that is read as a command.
	static lcResult<void> CheckTitle(const QString& Title);
	static lcResult<void> CheckName(const QString& Name);

	lcResult<lcDecoratedPart> Create(const QString& FaceId, const lcDecoration& Decoration) const;

protected:
	lcPartDecorator();

	lcResult<void> ReadFile(lcPiecesLibrary* Library, const QByteArray& Name, const lcMatrix44& Transform, const QByteArray& Color, bool Invert, bool Stud, std::vector<QByteArray>& ParentNames);
	void FindFaces();
	void WriteLines(QTextStream& Stream, const std::set<size_t>& FaceLines, bool Printed, QLatin1String Prefix) const;

	QString mBase;
	QString mDescription;
	QByteArray mAuthor;
	QByteArray mLicense;
	bool mCertified = true;
	std::vector<lcDecoratorLine> mLines;
	lcPartFaces mFaces;
	// The indices of the lines of each face.
	std::vector<std::vector<size_t>> mFaceLines;
};
