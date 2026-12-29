#include "lc_global.h"
#include "lc_povrayexport.h"
#include "lc_qutils.h"
#include "camera.h"
#include "lc_application.h"
#include "lc_file.h"
#include "lc_library.h"
#include "lc_mesh.h"
#include "lc_profile.h"
#include "lc_string.h"
#include "lc_texture.h"
#include "light.h"
#include "project.h"

enum
{
	LGEO_PIECE_LGEO  = 0x01,
	LGEO_PIECE_AR    = 0x02,
	LGEO_PIECE_SLOPE = 0x04
};

// The color of the parts that have none.
static constexpr int LC_POVRAY_TOP_MODEL_COLOR = 7;

static QString lcMakePovIdentifier(const QString& Name, const QString& Fallback)
{
	QString Identifier;

	for (QChar Character : Name)
	{
		const ushort Value = Character.unicode();

		if ((Value >= 'A' && Value <= 'Z') || (Value >= 'a' && Value <= 'z') || (Value >= '0' && Value <= '9') || Value == '_')
			Identifier.append(Character);
		else
			Identifier.append('_');
	}

	return Identifier.isEmpty() ? Fallback : Identifier.left(48);
}

// Different scenes have pictures with different names. POV-Ray reads names in other encodings in its own way, so these only have plain characters.
static QString lcGetPovImageBaseName(const QString& SceneName)
{
	constexpr int MaxLength = 150;
	const QByteArray Name = QUrl::toPercentEncoding(SceneName);

	if (Name.size() <= MaxLength)
		return QString::fromLatin1(Name);

	return QString::fromLatin1(Name.left(MaxLength - 33) + '-' + QCryptographicHash::hash(Name, QCryptographicHash::Sha256).toHex().left(32));
}

lcPOVRayExporter::lcPOVRayExporter(lcFile& File, const lcPOVRayScene& Scene)
	: mFile(File), mScene(Scene), mUseLGEO(Scene.Options.UseLGEO && !Scene.LGEOPath.isEmpty()), mColorTable(gColorList.size()), mLgeoColorTable(gColorList.size())
{
}

std::vector<lcPOVRayImage> lcPOVRayExporter::GetImages(const std::vector<lcModelPartsEntry>& ModelParts, const QString& FileName)
{
	const QFileInfo FileInfo(FileName);
	const QString BaseName = lcGetPovImageBaseName(FileInfo.completeBaseName());
	std::vector<lcPOVRayImage> Images;
	std::set<const lcTexture*> Textures;

	for (const lcModelPartsEntry& ModelPart : ModelParts)
	{
		const lcMesh* Mesh = ModelPart.Mesh ? ModelPart.Mesh : ModelPart.PieceData->GetMesh();

		if (!Mesh)
			continue;

		for (int SectionIdx = 0; SectionIdx < Mesh->mLods[LC_MESH_LOD_HIGH].NumSections; SectionIdx++)
		{
			const lcMeshSection& Section = Mesh->mLods[LC_MESH_LOD_HIGH].Sections[SectionIdx];
			const lcTexture* Texture = Section.Texture.Get();

			if (Section.PrimitiveType != LC_MESH_TEXTURED_TRIANGLES || !Texture || !Textures.insert(Texture).second)
				continue;

			// The texture itself doesn't keep its pixels. The part has only its color if they can't be read.
			QImage Image = lcGetPiecesLibrary()->BuildTextureData(Texture->mSource).DecodedImage;

			if (!Image.isNull())
				Images.push_back({ Texture, QDir(FileInfo.absolutePath()).absoluteFilePath(QString::fromLatin1("%1-texture-%2.png").arg(BaseName, QString::number(Images.size() + 1))), std::move(Image) });
		}
	}

	return Images;
}

QString lcPOVRayExporter::GetProgramPath()
{
#if LC_ENABLE_SYSTEM_POVRAY
	return lcGetProfileString(LC_PROFILE_POVRAY_PATH);
#elif defined(Q_OS_WIN)
	return QDir::cleanPath(QCoreApplication::applicationDirPath() + QLatin1String("/povconsole32-sse2.exe"));
#else
	return QDir::cleanPath(QCoreApplication::applicationDirPath() + QLatin1String("/povray"));
#endif
}

QStringList lcPOVRayExporter::GetIncludeFolders(bool UseLGEO)
{
	QStringList Folders;
	const auto AddFolders = [&Folders](const QString& Path, const QStringList& Names)
	{
		for (const QString& Name : Names)
		{
			const QString Folder = QDir::cleanPath(Path + QLatin1Char('/') + Name);

			if (QFileInfo::exists(Folder))
				Folders.append(Folder);
		}
	};

	QString ProgramPath = GetProgramPath();

	// A program without a path is found like in a terminal, it isn't in the current folder.
	if (!ProgramPath.isEmpty() && !QFileInfo(ProgramPath).isAbsolute())
		ProgramPath = QStandardPaths::findExecutable(ProgramPath);

	if (!ProgramPath.isEmpty())
		AddFolders(QFileInfo(ProgramPath).absolutePath(), { QLatin1String("include"), QLatin1String("ini") });

	const QString LGEOPath = UseLGEO ? lcGetProfileString(LC_PROFILE_POVRAY_LGEO_PATH) : QString();

	if (!LGEOPath.isEmpty())
		AddFolders(LGEOPath, { QLatin1String("lg"), QLatin1String("ar"), QLatin1String("stl") });

	return Folders;
}

bool lcPOVRayExporter::CanInclude(const QString& FileName, bool UseLGEO)
{
	const auto IsInvalid = [](QChar Character) { return Character.unicode() < 32 || Character.unicode() > 255 || Character == QLatin1Char('"'); };

	if (FileName.isEmpty() || !lcPiecesLibrary::IsPlainFileName(FileName) || lcIsDeviceName(FileName) || std::any_of(FileName.begin(), FileName.end(), IsInvalid))
		return false;

	const QStringList Folders = GetIncludeFolders(UseLGEO);

	return std::any_of(Folders.begin(), Folders.end(), [&FileName](const QString& Folder) { return QFileInfo(QDir(Folder), FileName).isFile(); });
}

lcResult<void> lcPOVRayExporter::Export()
{
	CalculateLimits();
	FindUsedColors();

	WriteHeader();
	WriteInclude(mScene.Options.HeaderIncludeFile, "", "\n\n");
	WriteSettings();
	WriteLightMacro();
	WriteColorMacros();
	WriteCamera();
	WriteLights();

	mFile.WriteLine("#ifndef (lg_quality) #declare lg_quality = Quality; #end\n\n");

	if (mUseLGEO)
	{
		const lcResult<void> Result = LoadLgeoTables();

		if (!Result)
			return Result;
	}

	for (int ColorIndex : mUsedColors)
		WriteColor(ColorIndex);

	WriteLgeoIncludes();
	WriteMeshes();
	WriteModel();
	WriteFloor();
	WriteInclude(mScene.Options.FooterIncludeFile, "\n", "\n");

	return lcResult<void>();
}

void lcPOVRayExporter::CalculateLimits()
{
	mMin = lcVector3(FLT_MAX, FLT_MAX, FLT_MAX);
	mMax = lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX);

	if (mScene.ModelParts.empty())
	{
		mMin = lcVector3(-10.0f, -10.0f, -10.0f);
		mMax = lcVector3(10.0f, 10.0f, 10.0f);
	}

	for (const lcModelPartsEntry& ModelPart : mScene.ModelParts)
	{
		lcVector3 Points[8];

		const lcMesh* Mesh = ModelPart.Mesh ? ModelPart.Mesh : ModelPart.PieceData->GetMesh();
		lcGetBoxCorners(Mesh->mBoundingBox, Points);

		for (int PointIdx = 0; PointIdx < 8; PointIdx++)
		{
			lcVector3 Point = lcMul31(Points[PointIdx], ModelPart.WorldMatrix);

			mMin = lcMin(Point, mMin);
			mMax = lcMax(Point, mMax);
		}
	}

	mCenter = (mMin + mMax) / 2.0f;
	mRadius = (mMax - mCenter).Length() / 25.0f;
	mCenter = lcVector3(mCenter[1], mCenter[0], mCenter[2]) / 25.0f;
}

void lcPOVRayExporter::WriteHeader()
{
	constexpr int MaxNameLength = 200;
	QString ModelName = mScene.ModelName;

	if (ModelName.size() > MaxNameLength)
		ModelName = ModelName.left(MaxNameLength) + QLatin1String("...");

	// The name comes from a file, and the comment must end where the line ends.
	for (QChar& Character : ModelName)
		if (Character.unicode() < 32 || (Character.unicode() >= 127 && Character.unicode() < 160))
			Character = QLatin1Char(' ');

	mFile.WriteLine("// Generated By: LeoCAD " LC_VERSION_TEXT "\n");
	mFile.WriteLine(QByteArray("// LDraw File: " + ModelName.toLatin1() + '\n').constData());
	mFile.WriteLine(QByteArray("// Date: " + QDateTime::currentDateTime().toString(Qt::ISODate).toLatin1() + "\n\n").constData());

	mFile.WriteLine("#version 3.7;\n\n");

	mFile.WriteLine("global_settings { assumed_gamma 1.0 }\n\n");
}

void lcPOVRayExporter::WriteInclude(const QString& FileName, const char* Before, const char* After)
{
	if (!CanInclude(FileName, mScene.Options.UseLGEO))
		return;

	mFile.WriteLine(QByteArray(QByteArray(Before) + "#include \"" + FileName.toLatin1() + '"' + After).constData());
}

void lcPOVRayExporter::WriteSettings()
{
	char Line[2048];

	lcVector3 FloorColor = mScene.Options.FloorColor;
	float FloorAmbient = mScene.Options.FloorAmbient;
	float FloorDiffuse = mScene.Options.FloorDiffuse;
	const char* FloorLocation;
	const char* FloorAxis;

	// The option has an axis of LDraw, where Y points down. In the scene Z points up, and the two others are swapped.
	if (mScene.Options.FloorAxis == 0)
	{
		FloorAxis = "y";
		FloorLocation = "MaxY";
	}
	else if (mScene.Options.FloorAxis == 1)
	{
		FloorAxis = "z";
		FloorLocation = "MinZ";
	}
	else
	{
		FloorAxis = "x";
		FloorLocation = "MaxX";
	}

	for (const std::unique_ptr<lcLight>& Light : mScene.Lights)
	{
		if (Light->GetLightType() == lcLightType::Area)
		{
			if (FloorColor == lcVector3(0.8f,0.8f,0.8f))
				FloorColor = {1.0f,1.0f,1.0f};
			if (FloorAmbient == 0.4f)
				FloorAmbient = 0.0f;
			if (FloorDiffuse == 0.4f)
				FloorDiffuse = 0.9f;
			break;
		}
	}

	const lcVector3& Position = mScene.Camera.mPosition;
	const lcVector3& Target = mScene.Camera.mTargetPosition;
	const lcVector3& Up = mScene.Camera.mUpVector;

	// The scene has 25 LDU for each unit.
	const lcVector3 Min = lcVector3(mMin[1], mMin[0], mMin[2]) / 25.0f;
	const lcVector3 Max = lcVector3(mMax[1], mMax[0], mMax[2]) / 25.0f;

	snprintf(Line, sizeof(Line),
			"#ifndef (MinX) #declare MinX = %g; #end\n"
			"#ifndef (MinY) #declare MinY = %g; #end\n"
			"#ifndef (MinZ) #declare MinZ = %g; #end\n"
			"#ifndef (MaxX) #declare MaxX = %g; #end\n"
			"#ifndef (MaxY) #declare MaxY = %g; #end\n"
			"#ifndef (MaxZ) #declare MaxZ = %g; #end\n"
			"#ifndef (CenterX) #declare CenterX = %g; #end\n"
			"#ifndef (CenterY) #declare CenterY = %g; #end\n"
			"#ifndef (CenterZ) #declare CenterZ = %g; #end\n"
			"#ifndef (Center) #declare Center = <CenterX,CenterY,CenterZ>; #end\n"
			"#ifndef (Radius) #declare Radius = %g; #end\n",
			Min[0], Min[1], Min[2], Max[0], Max[1], Max[2], mCenter[0], mCenter[1], mCenter[2], mRadius);
	mFile.WriteLine(Line);
	snprintf(Line, sizeof(Line),
			"#ifndef (CameraSky) #declare CameraSky = <%g,%g,%g>; #end\n"
			"#ifndef (CameraLocation) #declare CameraLocation = <%g, %g, %g>; #end\n"
			"#ifndef (CameraTarget) #declare CameraTarget = <%g, %g, %g>; #end\n"
			"#ifndef (CameraAngle) #declare CameraAngle = %g; #end\n",
			Up[1], Up[0], Up[2], Position[1] / 25.0f, Position[0] / 25.0f, Position[2] / 25.0f, Target[1] / 25.0f, Target[0] / 25.0f, Target[2] / 25.0f, mScene.Camera.m_fovy);
	mFile.WriteLine(Line);
	snprintf(Line, sizeof(Line),
			"#ifndef (BackgroundColor) #declare BackgroundColor = <%1g, %1g, %1g>; #end\n"
			"#ifndef (Background) #declare Background = %s; #end\n",
			mScene.BackgroundColor[0], mScene.BackgroundColor[1], mScene.BackgroundColor[2], (mScene.Options.ExcludeBackground ? "false" : "true"));
	mFile.WriteLine(Line);
	snprintf(Line, sizeof(Line),
			"#ifndef (FloorAxis) #declare FloorAxis = %s; #end\n"
			"#ifndef (FloorLocation) #declare FloorLocation = %s; #end\n"
			"#ifndef (FloorColor) #declare FloorColor = <%1g, %1g, %1g>; #end\n"
			"#ifndef (FloorAmbient) #declare FloorAmbient = %1g; #end\n"
			"#ifndef (FloorDiffuse) #declare FloorDiffuse = %1g; #end\n"
			"#ifndef (Floor) #declare Floor = %s; #end\n",
			FloorAxis, FloorLocation, FloorColor[0], FloorColor[1], FloorColor[2], FloorAmbient, FloorDiffuse, (mScene.Options.ExcludeFloor ? "false" : "true"));
	mFile.WriteLine(Line);
	snprintf(Line, sizeof(Line),
			"#ifndef (Ambient) #declare Ambient = 0.4; #end\n"
			"#ifndef (Diffuse) #declare Diffuse = 0.4; #end\n"
			"#ifndef (Reflection) #declare Reflection = 0.08; #end\n"
			"#ifndef (Phong) #declare Phong = 0.5; #end\n"
			"#ifndef (PhongSize) #declare PhongSize = 40; #end\n"
			"#ifndef (TransReflection) #declare TransReflection = 0.2; #end\n"
			"#ifndef (TransFilter) #declare TransFilter = 0.85; #end\n"
			"#ifndef (TransIoR) #declare TransIoR = 1.25; #end\n"
			"#ifndef (RubberReflection) #declare RubberReflection = 0; #end\n"
			"#ifndef (RubberPhong) #declare RubberPhong = 0.1; #end\n"
			"#ifndef (RubberPhongS) #declare RubberPhongS = 10; #end\n"
			"#ifndef (ChromeReflection) #declare ChromeReflection = 0.85; #end\n"
			"#ifndef (ChromeBrilliance) #declare ChromeBrilliance = 5; #end\n"
			"#ifndef (ChromeSpecular) #declare ChromeSpecular = 0.8; #end\n"
			"#ifndef (ChromeRough) #declare ChromeRough = 0.01; #end\n"
			"#ifndef (OpaqueNormal) #declare OpaqueNormal = normal { bumps 0.001 scale 0.5 }; #end\n"
			"#ifndef (TransNormal) #declare TransNormal = normal { bumps 0.001 scale 0.5 }; #end\n");
	mFile.WriteLine(Line);
	snprintf(Line, sizeof(Line),
			"#ifndef (Quality) #declare Quality = 3; #end\n"
			"#ifndef (Studs) #declare Studs = 1; #end\n"
			"#ifndef (LgeoLibrary) #declare LgeoLibrary = %s; #end\n"
			"#ifndef (ModelReflection) #declare ModelReflection = %i; #end\n"
			"#ifndef (ModelShadow) #declare ModelShadow = %i; #end\n\n",
			(mUseLGEO ? "true" : "false"), (mScene.Options.NoReflection ? 0 : 1), (mScene.Options.NoShadow ? 0 : 1));
	mFile.WriteLine(Line);
}

void lcPOVRayExporter::WriteLightMacro()
{
	char Line[2048];

	snprintf(Line, sizeof(Line),
			"#ifndef (SkipWriteLightMacro)\n"
			"#macro WriteLight(Type, Shadowless, Location, Target, Color, Power, FadeDistance, FadePower, SpotRadius, SpotFalloff, SpotTightness, AreaCircle, AreaWidth, AreaHeight, AreaRows, AreaColumns)\n"
			"  #local PointLight = %i;\n"
			"  #local Spotlight = %i;\n"
			"  #local DirectionalLight = %i;\n"
			"  #local AreaLight = %i;\n"
			"  light_source {\n"
			"    Location\n"
			"    color rgb Color*Power\n"
			"    #if (Shadowless > 0)\n"
			"      shadowless\n"
			"    #end\n"
			"    #if (FadeDistance > 0)\n"
			"    fade_distance FadeDistance\n"
			"    #end\n"
			"    #if (FadePower > 0)\n"
			"    fade_power FadePower\n"
			"    #end\n"
			"    #if (Type = Spotlight)\n"
			"      spotlight\n"
			"      radius SpotRadius\n"
			"      falloff SpotFalloff\n"
			"      tightness SpotTightness\n"
			"      point_at Target\n"
			"    #elseif (Type = DirectionalLight)\n"
			"      parallel\n"
			"      point_at Target\n"
			"    #elseif (Type = AreaLight)\n"
			"      area_light AreaWidth, AreaHeight, AreaRows, AreaColumns\n"
			"      jitter\n"
			"      #if (AreaCircle > 0 & AreaRows > 1 & AreaColumns > 1)\n"
			"        circular \n"
			"        #if (AreaWidth = AreaHeight & AreaRows = AreaColumns)\n"
			"          orient\n"
			"        #end\n"
			"      #end\n"
			"    #end\n"
			"  }\n"
			"#end\n"
			"#end\n\n",
			static_cast<int>(lcLightType::Point), static_cast<int>(lcLightType::Spot), static_cast<int>(lcLightType::Directional), static_cast<int>(lcLightType::Area));
	mFile.WriteLine(Line);
}

void lcPOVRayExporter::FindUsedColors()
{
	std::set<const lcMesh*> VisitedMeshes;

	mUsedColors.insert(lcGetColorIndex(LC_POVRAY_TOP_MODEL_COLOR));

	for (const lcModelPartsEntry& ModelPart : mScene.ModelParts)
	{
		mUsedColors.insert(ModelPart.ColorIndex);
		const lcMesh* Mesh = ModelPart.Mesh ? ModelPart.Mesh : ModelPart.PieceData->GetMesh();

		if (!Mesh || !VisitedMeshes.insert(Mesh).second)
			continue;

		const lcMeshLod& Lod = Mesh->mLods[LC_MESH_LOD_HIGH];
		for (int SectionIdx = 0; SectionIdx < Lod.NumSections; SectionIdx++)
		{
			const lcMeshSection& Section = Lod.Sections[SectionIdx];
			if (Section.ColorIndex != gDefaultColor && (Section.PrimitiveType == LC_MESH_TRIANGLES || Section.PrimitiveType == LC_MESH_TEXTURED_TRIANGLES))
				mUsedColors.insert(Section.ColorIndex);
		}
	}
}

void lcPOVRayExporter::WriteColorMacros()
{
	char Line[2048];

	QStringList ColorMacros;

	for (int ColorIdx : mUsedColors)
	{
		if (lcIsColorTranslucent(ColorIdx))
		{
			if (!ColorMacros.contains("TranslucentColor"))
			{
				snprintf(Line, sizeof(Line),
						"#ifndef (SkipTranslucentColorMacro)\n"
						"#macro TranslucentColor(r, g, b, f)\n"
						"  material {\n"
						"    texture {\n"
						"      pigment { srgbf <r,g,b,f> }\n"
						"      finish { emission 0 ambient Ambient diffuse Diffuse }\n"
						"      finish { phong Phong phong_size PhongSize reflection TransReflection }\n"
						"      normal { TransNormal }\n"
						"    }\n"
						"    interior { ior TransIoR }\n"
						"  }\n"
						"#end\n"
						"#end\n\n");
				mFile.WriteLine(Line);
				ColorMacros.append("TranslucentColor");
			}
		}
		else if (lcIsColorChrome(ColorIdx))
		{
			if (!ColorMacros.contains("ChromeColor"))
			{
				snprintf(Line, sizeof(Line),
						"#ifndef (SkipChromeColorMacro)\n"
						"#macro ChromeColor(r, g, b)\n"
						"#if (LgeoLibrary) material { #end\n"
						"  texture {\n"
						"    pigment { srgbf <r,g,b,0> }\n"
						"    finish { emission 0 ambient Ambient diffuse Diffuse }\n"
						"    finish { phong Phong phong_size PhongSize reflection ChromeReflection brilliance ChromeBrilliance metallic specular ChromeSpecular roughness ChromeRough }\n"
						"  }\n"
						"#if (LgeoLibrary) } #end\n"
						"#end\n"
						"#end\n\n");
				mFile.WriteLine(Line);
				ColorMacros.append("ChromeColor");
			}
		}
		else if (lcIsColorRubber(ColorIdx))
		{
			if (!ColorMacros.contains("RubberColor"))
			{
				snprintf(Line, sizeof(Line),
						"#ifndef (SkipRubberColorMacro)\n"
						"#macro RubberColor(r, g, b)\n"
						"#if (LgeoLibrary) material { #end\n"
						"  texture {\n"
						"    pigment { srgbf <r,g,b,0> }\n"
						"    finish { emission 0 ambient Ambient diffuse Diffuse }\n"
						"    finish { phong RubberPhong phong_size RubberPhongS reflection RubberReflection }\n"
						"  }\n"
						"#if (LgeoLibrary) } #end\n"
						"#end\n"
						"#end\n\n");
				mFile.WriteLine(Line);
				ColorMacros.append("RubberColor");
			}
		}
		else
		{
			if (!ColorMacros.contains("OpaqueColor"))
			{
				snprintf(Line, sizeof(Line),
						"#ifndef (SkipOpaqueColorMacro)\n"
						"#macro OpaqueColor(r, g, b)\n"
						"#if (LgeoLibrary) material { #end\n"
						"  texture {\n"
						"    pigment { srgbf <r,g,b,0> }\n"
						"    finish { emission 0 ambient Ambient diffuse Diffuse }\n"
						"    finish { phong Phong phong_size PhongSize reflection Reflection }\n"
						"    normal { OpaqueNormal }\n"
						"  }\n"
						"#if (LgeoLibrary) } #end\n"
						"#end\n"
						"#end\n\n");
				mFile.WriteLine(Line);
				ColorMacros.append("OpaqueColor");
			}
		}
	}
}

void lcPOVRayExporter::WriteCamera()
{
	char Line[2048];

	const QString CameraName = lcMakePovIdentifier(mScene.Camera.GetName(), QLatin1String("Camera"));

	snprintf(Line, sizeof(Line), "#if (Background)\n  background {\n    color rgb BackgroundColor\n  }\n#end\n\n");
	mFile.WriteLine(Line);

	snprintf(Line, sizeof(Line), "#ifndef (Skip%s)\n  camera {\n", CameraName.toLatin1().constData());
	mFile.WriteLine(Line);

	const bool Orthographic = mScene.Camera.GetProjection() == lcCameraProjection::Orthographic;

	if (Orthographic)
	{
		const float Height = mScene.Camera.GetOrthoHeight() / 25.0f;
		snprintf(Line, sizeof(Line), "    orthographic\n    right x * %g * image_width / image_height\n    up y * %g\n", Height, Height);
		mFile.WriteLine(Line);
	}
	else
		mFile.WriteLine("    perspective\n    right x * image_width / image_height\n");

	mFile.WriteLine("    sky CameraSky\n    location CameraLocation\n    look_at CameraTarget\n");

	// CameraAngle is the vertical one, but POV-Ray wants the horizontal one.
	if (!Orthographic)
		mFile.WriteLine("    angle degrees(2 * atan(tan(radians(CameraAngle) / 2) * image_width / image_height))\n");

	mFile.WriteLine("  }\n#end\n\n");
}

void lcPOVRayExporter::WriteLights()
{
	char Line[2048];

	lcVector3 AreaX(1.0f, 0.0f, 0.0f), AreaY(0.0f, 1.0f, 0.0f);
	lcVector2i AreaGrid(1, 1);
	int AreaCircle = 0, Shadowless = 0;
	lcLightType LightType = lcLightType::Area;
	float Power = 0.0f, FadeDistance = 0.0f, FadePower = 0.0f, SpotRadius = 0.0f, SpotFalloff = 0.0f, SpotTightness = 0.0f;

	if (mScene.Lights.empty())
	{
		const lcVector3 LightTarget(0.0f, 0.0f, 0.0f), LightColor(1.0f, 1.0f, 1.0f);
		lcVector3 Location[4];

		// None is below the center, because the floor would hide it.
		Location[0] = mCenter + lcVector3(-1.5f, 0.0f, 1.5f) * mRadius;
		Location[1] = mCenter + lcVector3(0.866026f, 1.5f, 1.0f) * mRadius;
		Location[2] = mCenter + lcVector3(0.0f, 0.0f, 2.0f) * mRadius;
		Location[3] = mCenter + lcVector3(-2.0f, 2.0f, 0.0f) * mRadius;

		for (int Idx = 0; Idx < 4; Idx++)
		{
			Power = Idx < 2 ? 0.75f : 0.5f;
			snprintf(Line, sizeof(Line),
					"#ifndef (SkipLight%i)\nWriteLight(%i, %i, <%g, %g, %g>, <%g, %g, %g>, <%g, %g, %g>, %g, %g, %g, %g, %g, %g, %i, <%g, %g, %g>, <%g, %g, %g>, %i, %i)\n#end\n\n",
					Idx,
					static_cast<int>(LightType),
					Shadowless,
					Location[Idx][0], Location[Idx][1], Location[Idx][2],
					LightTarget[0], LightTarget[1], LightTarget[2],
					LightColor[0], LightColor[1], LightColor[2],
					Power,
					FadeDistance, FadePower,
					SpotRadius, SpotFalloff, SpotTightness,
					AreaCircle, AreaX[0], AreaX[1], AreaX[2], AreaY[0], AreaY[1], AreaY[2], AreaGrid.x, AreaGrid.y);
			mFile.WriteLine(Line);
		}
	}
	else
	{
		std::set<QString> UsedLightNames;
		const lcMatrix44 LightToWorld = mScene.LightToWorld;

		for (const std::unique_ptr<lcLight>& Light : mScene.Lights)
		{
			const lcMatrix44 LightWorldMatrix = lcMul(Light->GetWorldMatrix(), LightToWorld);
			const lcVector3 LightPosition = LightWorldMatrix.GetTranslation();
			const lcVector3 LightTarget = LightPosition - lcVector3(LightWorldMatrix[2]);
			const lcVector3 LightColor = Light->GetColor();
			const QString BaseLightName = lcMakePovIdentifier(QString(Light->GetName()), QLatin1String("Light"));
			QString LightName = BaseLightName;
			int LightSuffix = 1;

			while (!UsedLightNames.insert(LightName).second)
				LightName = BaseLightName + '_' + QString::number(LightSuffix++);

			LightType = Light->GetLightType();
			Shadowless = Light->GetCastShadow() ? 0 : 1;
			Power = Light->GetPOVRayPower();
			FadeDistance = Light->GetPOVRayFadeDistance();
			FadePower = Light->GetPOVRayFadePower();
			SpotFalloff = Light->GetSpotConeAngle() / 2.0f;
			SpotRadius = SpotFalloff - Light->GetSpotPenumbraAngle();
			SpotTightness = Light->GetSpotPOVRayTightness();
			AreaCircle = (Light->GetAreaShape() == lcLightAreaShape::Disk || Light->GetAreaShape() == lcLightAreaShape::Ellipse) ? 1 : 0;
			AreaX = lcVector3(LightWorldMatrix[0]) * Light->GetAreaSizeX();
			AreaY = lcVector3(LightWorldMatrix[1]) * Light->GetAreaSizeY();
			AreaGrid = lcVector2i(Light->GetAreaPOVRayGridX(), Light->GetAreaPOVRayGridY());

			snprintf(Line, sizeof(Line),
					"#ifndef (Skip%s)\n  WriteLight(%i, %i, <%g, %g, %g>, <%g, %g, %g>, <%g, %g, %g>, %g, %g, %g, %g, %g, %g, %i, <%g, %g, %g>, <%g, %g, %g>, %i, %i)\n#end\n\n",
					LightName.toLatin1().constData(),
					static_cast<int>(LightType),
					Shadowless,
					LightPosition[1], LightPosition[0], LightPosition[2],
					LightTarget[1], LightTarget[0], LightTarget[2],
					LightColor[0], LightColor[1], LightColor[2],
					Power,
					FadeDistance, FadePower,
					SpotRadius, SpotFalloff, SpotTightness,
					AreaCircle, AreaX[1], AreaX[0], AreaX[2], AreaY[1], AreaY[0], AreaY[2], AreaGrid.x, AreaGrid.y);
			mFile.WriteLine(Line);
		}
	}
}

lcResult<void> lcPOVRayExporter::LoadLgeoTables()
{
	char Line[2048];

	memset(Line, 0, 1024);

	mFile.WriteLine("#ifndef (lg_studs) #declare lg_studs = Studs; #end\n\n");

	mFile.WriteLine("#if (lg_quality = 3) #declare lg_quality = 4; #end\n\n");

	mFile.WriteLine("#include \"lg_defs.inc\"\n\n#include \"lg_color.inc\"\n\n");

	lcDiskFile TableFile(QFileInfo(QDir(mScene.LGEOPath), QLatin1String("lg_elements.lst")).absoluteFilePath());

	if (!TableFile.Open(QIODevice::ReadOnly))
		return lcUnexpected(Project::tr("Could not find LGEO files in folder '%1'.").arg(mScene.LGEOPath));

	while (TableFile.ReadLine(Line, sizeof(Line)))
	{

		char Src[129], Dst[129], Flags[11];

		if (*Line == ';')
			continue;

		if (sscanf(Line,"%128s%128s%10s", Src, Dst, Flags) != 3)
			continue;

		lcstrcat(Src, ".dat");

		lcPieceData* PieceData = lcGetPiecesLibrary()->FindPieceData(Src, nullptr);
		if (!PieceData)
			continue;

		bool LgeoPartFound = false;

		if ((LgeoPartFound = strchr(Flags, 'L')))
		{
			std::pair<char[LC_PIECE_NAME_LEN + 1], int>& Entry = mPieceTable[PieceData];
			Entry.second |= LGEO_PIECE_LGEO;
			snprintf(Entry.first, sizeof(Entry.first), "lg_%s", Dst);
		}

		if (strchr(Flags, 'A') && !LgeoPartFound)
		{
			std::pair<char[LC_PIECE_NAME_LEN + 1], int>& Entry = mPieceTable[PieceData];
			Entry.second |= LGEO_PIECE_AR;
			snprintf(Entry.first, sizeof(Entry.first), "ar_%s", Dst);
		}

		if (strchr(Flags, 'S'))
		{
			auto Entry = mPieceTable.find(PieceData);

			if (Entry != mPieceTable.end() && Entry->second.first[0])
			{
				// The external include declares both the base object and its slope surface.
				Entry->second.second |= LGEO_PIECE_SLOPE;
			}
		}
	}

	lcDiskFile LgeoColorFile(QFileInfo(QDir(mScene.LGEOPath), QLatin1String("lg_colors.lst")).absoluteFilePath());

	if (!LgeoColorFile.Open(QIODevice::ReadOnly))
		return lcUnexpected(Project::tr("Could not find LGEO files in folder '%1'.").arg(mScene.LGEOPath));

	while (LgeoColorFile.ReadLine(Line, sizeof(Line)))
	{
		if (*Line == ';')
			continue;

		char Name[1024], Flags[1024];
		long long ParsedCode;
		int CodeEnd, NameEnd, FlagsEnd;

		// Bound the numeric field so conversion cannot overflow before range checking.
		if (sscanf(Line, "%11lld%n %1023s%n %1023s%n", &ParsedCode, &CodeEnd, Name, &NameEnd, Flags, &FlagsEnd) != 3 ||
			ParsedCode < std::numeric_limits<int>::min() || ParsedCode > std::numeric_limits<int>::max() ||
			!strchr(" \t\r\n\f\v", Line[CodeEnd]) || !strchr(" \t\r\n\f\v", Line[NameEnd]) || !strchr(" \t\r\n\f\v", Line[FlagsEnd]))
			continue;

		const int Code = static_cast<int>(ParsedCode);
		size_t ColorIndex = lcGetColorIndex(Code);

		if (ColorIndex >= mLgeoColorTable.size())
			continue;

		mLgeoColorTable[ColorIndex] = Name;
	}

	return lcResult<void>();
}

void lcPOVRayExporter::WriteColor(int ColorIndex)
{
	char Line[2048];
	lcColor* Color = &gColorList[ColorIndex];

	if (mLgeoColorTable[ColorIndex].empty())
	{
		snprintf(mColorTable[ColorIndex].data(), mColorTable[ColorIndex].size(), "lc_%s", Color->SafeName);

		if (lcIsColorTranslucent(ColorIndex))
		{
			snprintf(Line, sizeof(Line), "#ifndef (lc_%s)\n#declare lc_%s = TranslucentColor(%g, %g, %g, TransFilter)\n#end\n\n",
					Color->SafeName, Color->SafeName, Color->Value[0], Color->Value[1], Color->Value[2]);
		}
		else
		{
			const char* MacroName;

			if (lcIsColorChrome(ColorIndex))
				MacroName = "Chrome";
			else if (lcIsColorRubber(ColorIndex))
				MacroName = "Rubber";
			else
				MacroName = "Opaque";

			snprintf(Line, sizeof(Line), "#ifndef (lc_%s)\n#declare lc_%s = %sColor(%g, %g, %g)\n#end\n\n", Color->SafeName, Color->SafeName, MacroName, Color->Value[0], Color->Value[1], Color->Value[2]);
		}
	}
	else
	{
		snprintf(mColorTable[ColorIndex].data(), mColorTable[ColorIndex].size(), "LDXColor%i", Color->Code);

		snprintf(Line, sizeof(Line), "#ifndef (LDXColor%i) // %s\n#declare LDXColor%i = material { texture { %s } }\n#end\n\n",
				Color->Code, Color->Name, Color->Code, mLgeoColorTable[ColorIndex].c_str());
	}

	mFile.WriteLine(Line);
}

void lcPOVRayExporter::WriteLgeoIncludes()
{
	char Line[2048];

	std::set<std::string> IncludedLgeoNames;

	if (mUseLGEO)
	{
		for (const lcModelPartsEntry& ModelPart : mScene.ModelParts)
		{
			if (ModelPart.Mesh)
				continue;

			auto Search = mPieceTable.find(ModelPart.PieceData);
			if (Search == mPieceTable.end())
				continue;

			lcMesh* Mesh = ModelPart.PieceData->GetMesh();

			if (!Mesh)
				continue;

			const std::pair<char[LC_PIECE_NAME_LEN + 1], int>& Entry = Search->second;
			if (Entry.first[0] && IncludedLgeoNames.insert(Entry.first).second)
			{
				snprintf(Line, sizeof(Line), "#include \"%s.inc\" // %s\n", Entry.first, ModelPart.PieceData->m_strDescription);
				mFile.WriteLine(Line);
			}
		}

		mFile.WriteLine("\n");
	}
}

void lcPOVRayExporter::WriteMeshes()
{
	char Line[2048];

	std::vector<const char*> ColorTablePointer;
	ColorTablePointer.resize(mColorTable.size());
	for (size_t ColorIdx = 0; ColorIdx < mColorTable.size(); ColorIdx++)
		ColorTablePointer[ColorIdx] = mColorTable[ColorIdx].data();
	std::map<const lcTexture*, QByteArray> ImageNames;

	// The names have no folder, so that the files can be moved together.
	for (const lcPOVRayImage& Image : mScene.Images)
		ImageNames.emplace(Image.Texture, QFileInfo(Image.FileName).fileName().toLatin1());

	std::set<QString> UsedPovNames;
	UsedPovNames.insert(mScene.TopModelName);

	for (const lcColor& Color : gColorList)
		UsedPovNames.insert(QLatin1String("lc_") + QString::fromLatin1(Color.SafeName));

	for (const lcModelPartsEntry& ModelPart : mScene.ModelParts)
	{
		lcMesh* Mesh = !ModelPart.Mesh ? ModelPart.PieceData->GetMesh() : ModelPart.Mesh;

		if (!Mesh)
			continue;

		if (!ModelPart.Mesh)
		{
			const std::map<const lcPieceData*, std::pair<char[LC_PIECE_NAME_LEN + 1], int>>::const_iterator ExistingPiece = mPieceTable.find(ModelPart.PieceData);

			if (ExistingPiece != mPieceTable.end() && ExistingPiece->second.first[0] &&
				(ExistingPiece->second.second & (LGEO_PIECE_LGEO | LGEO_PIECE_AR)))
				continue;
		}

		std::map<const lcMesh*, std::string>::iterator MeshNameIt = mMeshNames.find(Mesh);
		const bool Added = MeshNameIt == mMeshNames.end();

		if (Added)
		{
			const QString BaseName = QLatin1String("lc_") + Project::MakeExportNameFragment(QString::fromUtf8(ModelPart.PieceData->mFileName));
			const QString Identifier = Project::MakeUniqueExportIdentifier(BaseName, UsedPovNames, QLatin1String("_clear"));
			MeshNameIt = mMeshNames.emplace(Mesh, Identifier.mid(3).toStdString()).first;
		}

		const std::string& MeshName = MeshNameIt->second;

		if (!ModelPart.Mesh)
		{
			std::pair<char[LC_PIECE_NAME_LEN + 1], int>& Entry = mPieceTable[ModelPart.PieceData];
			snprintf(Entry.first, sizeof(Entry.first), "lc_%s", MeshName.c_str());
		}

		if (!Added)
			continue;

		Mesh->ExportPOVRay(mFile, MeshName.c_str(), ColorTablePointer.data(), ImageNames, mUseLGEO);

		snprintf(Line, sizeof(Line), "#declare lc_%s_clear = lc_%s\n\n", MeshName.c_str(), MeshName.c_str());
		mFile.WriteLine(Line);
	}
}

void lcPOVRayExporter::WriteModel()
{
	char Line[2048];

	if (!mScene.ModelParts.empty())
	{
		snprintf(Line, sizeof(Line), "#declare %s = union {\n", mScene.TopModelName.toLatin1().constData());
		mFile.WriteLine(Line);
	}

	for (const lcModelPartsEntry& ModelPart : mScene.ModelParts)
	{
		int ColorIdx = ModelPart.ColorIndex;
		const char* Suffix = lcIsColorTranslucent(ColorIdx) ? "_clear" : "";
		const float* f = ModelPart.WorldMatrix.GetFloats();
		char Modifier[32];
		if (mUseLGEO || lcIsColorTranslucent(ColorIdx))
			snprintf(Modifier, sizeof(Modifier), "material");
		else
			snprintf(Modifier, sizeof(Modifier), "texture");
		if (!ModelPart.Mesh)
		{
			std::pair<char[LC_PIECE_NAME_LEN + 1], int>& Entry = mPieceTable[ModelPart.PieceData];

			if (!Entry.first[0] && !(Entry.second & LGEO_PIECE_SLOPE))
			{
				const std::map<const lcMesh*, std::string>::const_iterator MeshName = mMeshNames.find(ModelPart.PieceData->GetMesh());

				if (MeshName != mMeshNames.end())
					snprintf(Entry.first, sizeof(Entry.first), "lc_%s", MeshName->second.c_str());
			}

			if (Entry.second & LGEO_PIECE_SLOPE)
			{
				snprintf(Line, sizeof(Line),
						"  merge {\n    object {\n      %s%s\n      %s { %s }\n    }\n"
						"    object {\n      %s_slope\n      %s { %s }\n      normal { bumps 0.3 scale 0.02 }\n    }\n"
						"    matrix <%g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g>\n  }\n",
						Entry.first, Suffix, Modifier, mColorTable[ColorIdx].data(), Entry.first, Modifier, mColorTable[ColorIdx].data(),
						-f[5], -f[4], -f[6], -f[1], -f[0], -f[2], f[9], f[8], f[10], f[13] / 25.0f, f[12] / 25.0f, f[14] / 25.0f);
			}
			else
			{
				if (!ModelPart.PieceData || !ModelPart.PieceData->GetMesh())
					continue;

				snprintf(Line, sizeof(Line), "  object {\n    %s%s\n    %s { %s }\n    matrix <%g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g>\n  }\n",
						Entry.first, Suffix, Modifier, mColorTable[ColorIdx].data(), -f[5], -f[4], -f[6], -f[1], -f[0], -f[2], f[9], f[8], f[10], f[13] / 25.0f, f[12] / 25.0f, f[14] / 25.0f);

			}
		}
		else
		{
			const std::string& Name = mMeshNames.at(ModelPart.Mesh);

			snprintf(Line, sizeof(Line), "  object {\n    lc_%s%s\n    %s { %s }\n    matrix <%g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g>\n  }\n",
					Name.c_str(), Suffix, Modifier, mColorTable[ColorIdx].data(), -f[5], -f[4], -f[6], -f[1], -f[0], -f[2], f[9], f[8], f[10], f[13] / 25.0f, f[12] / 25.0f, f[14] / 25.0f);
		}

		mFile.WriteLine(Line);
	}

	if (!mScene.ModelParts.empty())
	{
		snprintf(Line, sizeof(Line), "\n  #if (ModelReflection = 0)\n    no_reflection\n  #end\n  #if (ModelShadow = 0)\n    no_shadow\n  #end\n}\n\n");
		mFile.WriteLine(Line);

		snprintf(Line, sizeof(Line), "object {\n  %s\n  %s { %s }\n}\n\n",
				mScene.TopModelName.toLatin1().constData(), (mUseLGEO ? "material" : "texture"), mColorTable[lcGetColorIndex(LC_POVRAY_TOP_MODEL_COLOR)].data());
		mFile.WriteLine(Line);
	}
}

void lcPOVRayExporter::WriteFloor()
{
	char Line[2048];

	snprintf(Line, sizeof(Line), "#if (Floor)\n  object {\n    plane { FloorAxis, FloorLocation hollow }\n    texture {\n      pigment { color srgb FloorColor }\n      finish { emission 0 ambient FloorAmbient diffuse FloorDiffuse }\n    }\n  }\n#end\n");
	mFile.WriteLine(Line);
}
