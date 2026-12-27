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

protected:
	lcPartDecorator();

	lcResult<void> ReadFile(lcPiecesLibrary* Library, const QByteArray& Name, const lcMatrix44& Transform, const QByteArray& Color, bool Invert, bool Stud, std::vector<QByteArray>& ParentNames);
	void FindFaces();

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
