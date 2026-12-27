#pragma once

#include "lc_colors.h"
#include "lc_math.h"
#include "lc_model.h"
#include "lc_piecedata.h"

// The picture of a texture, in a file next to the scene.
struct lcPOVRayImage
{
	const lcTexture* Texture;
	QString FileName;
	QImage Image;
};

// What a scene for POV-Ray is made of. The objects are only borrowed.
struct lcPOVRayScene
{
	QString ModelName;
	QString TopModelName;
	lcPOVRayOptions Options;
	const std::vector<lcModelPartsEntry>& ModelParts;
	const std::vector<lcPOVRayImage>& Images;
	const std::vector<std::unique_ptr<lcLight>>& Lights;
	lcMatrix44 LightToWorld;
	QString CameraName;
	lcVector3 CameraPosition;
	lcVector3 CameraTarget;
	lcVector3 CameraUp;
	float CameraAngle;
	lcVector3 BackgroundColor;
	QString LGEOPath;
};

class lcPOVRayExporter
{
public:
	lcPOVRayExporter(lcFile& File, const lcPOVRayScene& Scene);

	lcResult<void> Export();

	static std::vector<lcPOVRayImage> GetImages(const std::vector<lcModelPartsEntry>& ModelParts, const QString& FileName);

	// Returns the program that is used to render scenes.
	static QString GetProgramPath();
	// Returns the folders that exist of the ones where the program looks for include files.
	static QStringList GetIncludeFolders(bool UseLGEO);
	// Models come from anywhere, so they can only name files that the user put in one of these folders.
	static bool CanInclude(const QString& FileName, bool UseLGEO);

private:
	void CalculateLimits();
	void WriteHeader();
	void WriteInclude(const QString& FileName, const char* Before, const char* After);
	void WriteSettings();
	void WriteLightMacro();
	void WriteColorMacros();
	void WriteCamera();
	void WriteLights();
	lcResult<void> LoadLgeoTables();
	void WriteColor(int ColorIndex);
	void WriteLgeoIncludes();
	void WriteMeshes();
	void WriteModel();
	void WriteFloor();

	lcFile& mFile;
	const lcPOVRayScene& mScene;
	const bool mUseLGEO;

	lcVector3 mMin;
	lcVector3 mMax;
	lcVector3 mCenter;
	float mRadius = 0.0f;

	std::map<const lcPieceData*, std::pair<char[LC_PIECE_NAME_LEN + 1], int>> mPieceTable;
	std::vector<std::array<char, LC_MAX_COLOR_NAME + 3>> mColorTable;
	std::vector<std::string> mLgeoColorTable;
	QStringList mMaterialColors;
	std::map<const lcMesh*, std::string> mMeshNames;
};
