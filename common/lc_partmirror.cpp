#include "lc_global.h"
#include "lc_partmirror.h"
#include "lc_application.h"
#include "lc_colors.h"
#include "lc_library.h"
#include "lc_mesh.h"
#include "lc_piecedata.h"

// Share of the vertices that must be at the same place in the mirror image. No part that has a left and a right version has more than 0.972.
static constexpr float lcPartMirrorSymmetricMatch = 0.99f;
static constexpr float lcPartMirrorTwinMatch = 0.95f;
static constexpr float lcPartMirrorNearMatch = 0.90f;

// Symmetric prints match completely, but one with a small letter can have more than 0.98.
static constexpr float lcPartMirrorPrintMatch = 0.999f;

static constexpr float lcPartMirrorCellSize = 0.5f;
static constexpr float lcPartMirrorSizeTolerance = 0.6f;
static constexpr size_t lcPartMirrorMaxPoints = 200000;
static constexpr size_t lcPartMirrorMaxCachedPoints = 1000000;

static constexpr float lcPartMirrorStudRadius = 5.9f;
static constexpr float lcPartMirrorStudHeight = 5.0f;

static quint64 lcPartMirrorGetCell(int x, int y, int z)
{
	constexpr quint64 Mask = (1 << 21) - 1;

	return (static_cast<quint64>(x) & Mask) | ((static_cast<quint64>(y) & Mask) << 21) | ((static_cast<quint64>(z) & Mask) << 42);
}

lcPartMirrorCache::lcPartMirrorCache(const std::vector<std::pair<std::string, std::string>>& Twins)
	: mTwins(Twins)
{
}

const std::vector<lcMatrix33>& lcPartMirrorCache::GetRotations()
{
	static const std::vector<lcMatrix33> Rotations = []()
	{
		constexpr int Permutations[6][3] = { { 0, 1, 2 }, { 1, 0, 2 }, { 0, 2, 1 }, { 2, 1, 0 }, { 1, 2, 0 }, { 2, 0, 1 } };
		std::vector<lcMatrix33> Matrices;

		for (const int (&Permutation)[3] : Permutations)
		{
			for (int Signs : { 1, 2, 4, 7, 0, 3, 5, 6 })
			{
				lcMatrix33 Matrix(lcVector3(0.0f, 0.0f, 0.0f), lcVector3(0.0f, 0.0f, 0.0f), lcVector3(0.0f, 0.0f, 0.0f));

				for (int Row = 0; Row < 3; Row++)
					Matrix[Row][Permutation[Row]] = Signs & (1 << Row) ? -1.0f : 1.0f;

				if (lcDot(Matrix[0], lcCross(Matrix[1], Matrix[2])) < 0.0f)
					Matrices.push_back(Matrix);
			}
		}

		return Matrices;
	}();

	return Rotations;
}

const lcPartMirror& lcPartMirrorCache::GetMirror(lcPieceData* PieceData)
{
	RemoveUnusedShapes();

	return GetCachedMirror(PieceData);
}

// The shapes are only needed again for other parts that are compared with the same one, so don't keep all of them.
void lcPartMirrorCache::RemoveUnusedShapes()
{
	if (mPointCount > lcPartMirrorMaxCachedPoints)
	{
		mShapes.clear();
		mPointCount = 0;
	}

	// Try to load these again.
	for (const lcPieceData* PieceData : mMissingParts)
	{
		mShapes.erase(PieceData);
		mMirrors.erase(PieceData);
	}

	mMissingParts.clear();
}

const lcPartMirror& lcPartMirrorCache::GetCachedMirror(lcPieceData* PieceData)
{
	const auto Existing = mMirrors.find(PieceData);

	if (Existing != mMirrors.end())
		return Existing->second;

	mComparedCount++;

	lcPartMirror Mirror = FindMirror(PieceData);

	return mMirrors.emplace(PieceData, std::move(Mirror)).first->second;
}

lcPartMirror lcPartMirrorCache::FindMirror(lcPieceData* PieceData)
{
	const Shape& PartShape = GetShape(PieceData);
	lcPartMirror Mirror;
	float Match;

	Mirror.Symmetries = FindSymmetries(PartShape, PartShape, false, Match);

	if (PartShape.Points.empty())
		return Mirror;

	// The picture is never the same in a mirror, and the project has no part with the one for the other side.
	if (lcPieceData* const BasePart = const_cast<lcPieceData*>(PieceData->GetBasePart()))
	{
		if (Match >= lcPartMirrorSymmetricMatch || (Match >= lcPartMirrorNearMatch && !GetCachedMirror(BasePart).Twin))
		{
			Mirror.Type = lcPartMirrorType::PrintDiffers;
			KeepPrintPlaces(PartShape, PartShape, Mirror.Symmetries);
		}
		else
			Mirror.Symmetries = FindSymmetries(PartShape, PartShape, true, Match);

		return Mirror;
	}

	if (Match >= lcPartMirrorSymmetricMatch)
	{
		Mirror.Type = KeepPrintSymmetries(PartShape, PartShape, Mirror.Symmetries) ? lcPartMirrorType::Symmetric : lcPartMirrorType::PrintDiffers;

		if (Mirror.Type == lcPartMirrorType::Symmetric)
			return Mirror;

		// There can be another part with the print for the other side.
		lcPartMirror PrintedTwin = FindTwin(FollowRedirect(PieceData), PartShape, false);

		return PrintedTwin.Twin ? PrintedTwin : Mirror;
	}

	lcPartMirror TwinMirror = FindTwin(FollowRedirect(PieceData), PartShape, !PieceData->IsDecorated());

	if (TwinMirror.Twin)
		return TwinMirror;

	if (PieceData->IsDecorated() && !PieceData->GetPatternParentId().empty())
	{
		lcPieceData* const Parent = lcGetPiecesLibrary()->FindPieceData(PieceData->GetPatternParentId().c_str(), nullptr);

		if (Parent && Parent != PieceData)
		{
			lcPartMirror ParentMirror = GetCachedMirror(Parent);

			if (ParentMirror.Type == lcPartMirrorType::Symmetric || ParentMirror.Type == lcPartMirrorType::Twin)
			{
				lcPieceData* const MirroredParent = ParentMirror.Twin ? ParentMirror.Twin : Parent;

				ParentMirror.Type = lcPartMirrorType::PrintDiffers;

				// Letters have so many vertices that the shapes don't match, but the same part with the print for the other side is still better than one without a print.
				for (lcPieceData* PossibleTwin : GetPossibleTwins(FollowRedirect(PieceData)))
				{
					if (PossibleTwin == PieceData || PossibleTwin->GetPatternParentId().empty() || lcGetPiecesLibrary()->FindPieceData(PossibleTwin->GetPatternParentId().c_str(), nullptr) != MirroredParent)
						continue;

					ParentMirror.Twin = PossibleTwin;
					KeepPrintPlaces(GetShape(PossibleTwin), PartShape, ParentMirror.Symmetries);
					break;
				}

				return ParentMirror;
			}
		}
	}

	if (Match >= lcPartMirrorNearMatch)
		Mirror.Type = lcPartMirrorType::Nearly;
	else // Something that is upside down is not useful, even if more of its vertices match.
		Mirror.Symmetries = FindSymmetries(PartShape, PartShape, true, Match);

	return Mirror;
}

// The shape is the one of the original part, because the part that it was moved to can have another origin.
lcPartMirror lcPartMirrorCache::FindTwin(lcPieceData* PieceData, const Shape& PartShape, bool UseTable)
{
	std::vector<lcPieceData*> PossibleTwins = GetPossibleTwins(PieceData);
	lcPartMirror Mirror;
	float TwinMatch = lcPartMirrorTwinMatch;

	if (UseTable)
	{
		const std::string PartId = lcGetPiecesLibrary()->GetPartId(PieceData);

		for (const std::pair<std::string, std::string>& Twins : mTwins)
		{
			if (Twins.first != PartId && Twins.second != PartId)
				continue;

			if (lcPieceData* const Twin = lcGetPiecesLibrary()->FindPieceData((Twins.first == PartId ? Twins.second : Twins.first).c_str(), nullptr))
				PossibleTwins.push_back(Twin);
		}
	}

	for (lcPieceData* PossibleTwin : PossibleTwins)
	{
		if (PossibleTwin == PieceData)
			continue;

		float Match;
		std::vector<lcMatrix44> Symmetries = FindSymmetries(GetShape(PossibleTwin), PartShape, false, Match);

		if (Match < lcPartMirrorTwinMatch)
			continue;

		const lcPartMirrorType Type = KeepPrintSymmetries(GetShape(PossibleTwin), PartShape, Symmetries) ? lcPartMirrorType::Twin : lcPartMirrorType::PrintDiffers;

		if (Mirror.Twin && std::make_pair(Type == lcPartMirrorType::Twin, Match) <= std::make_pair(Mirror.Type == lcPartMirrorType::Twin, TwinMatch))
			continue;

		if (Type == lcPartMirrorType::PrintDiffers)
			KeepPrintPlaces(GetShape(PossibleTwin), PartShape, Symmetries);

		TwinMatch = Match;
		Mirror.Type = Type;
		Mirror.Twin = PossibleTwin;
		Mirror.Symmetries = std::move(Symmetries);
	}

	return Mirror;
}

// Parts that got another number only have the name of the new one.
lcPieceData* lcPartMirrorCache::FollowRedirect(lcPieceData* PieceData) const
{
	const QLatin1String Prefix("~Moved to ");

	for (int Redirects = 0; Redirects < 10; Redirects++)
	{
		const QString Description = QString::fromLatin1(PieceData->m_strDescription);

		if (!Description.startsWith(Prefix, Qt::CaseInsensitive))
			break;

		lcPieceData* const Target = lcGetPiecesLibrary()->FindPieceData((Description.mid(Prefix.size()).trimmed() + QLatin1String(".dat")).toLatin1().constData(), nullptr);

		if (!Target)
			break;

		PieceData = Target;
	}

	return PieceData;
}

lcPieceData* lcPartMirrorCache::GetCurrentPart(lcPieceData* PieceData)
{
	RemoveUnusedShapes();

	lcPieceData* const Target = FollowRedirect(PieceData);

	if (Target == PieceData)
		return PieceData;

	const Shape& PartShape = GetShape(PieceData);
	const Shape& TargetShape = GetShape(Target);

	if (PartShape.Points.empty() || TargetShape.Points.empty() || lcLength(PartShape.Center - TargetShape.Center) > lcPartMirrorSizeTolerance)
		return PieceData;

	const bool SameShape = GetMatch(PartShape, TargetShape, lcMatrix33Identity(), lcPartMirrorSymmetricMatch) >= lcPartMirrorSymmetricMatch &&
		GetMatch(TargetShape, PartShape, lcMatrix33Identity(), lcPartMirrorSymmetricMatch) >= lcPartMirrorSymmetricMatch;

	return SameShape ? Target : PieceData;
}

QString lcPartMirrorCache::GetTwinDescription(const QString& Description)
{
	static const QRegularExpression Side(QLatin1String("\\b(left|right)\\b"));
	const QString Source = Description.simplified().toLower();
	QRegularExpressionMatchIterator Matches = Side.globalMatch(Source);
	QString Result;
	int End = 0;

	if (!Matches.hasNext())
		return QString();

	while (Matches.hasNext())
	{
		const QRegularExpressionMatch Match = Matches.next();

		Result += Source.mid(End, Match.capturedStart() - End);
		Result += Match.captured() == QLatin1String("left") ? QLatin1String("right") : QLatin1String("left");
		End = Match.capturedEnd();
	}

	return Result + Source.mid(End);
}

const std::map<QString, std::vector<lcPieceData*>>& lcPartMirrorCache::GetSideParts()
{
	if (mSidePartsValid)
		return mSideParts;

	mSidePartsValid = true;

	for (lcPieceData* PieceData : lcGetPiecesLibrary()->GetParts())
	{
		const QString Description = QString::fromLatin1(PieceData->m_strDescription);

		if (Description.contains(QLatin1String("left"), Qt::CaseInsensitive) || Description.contains(QLatin1String("right"), Qt::CaseInsensitive))
			mSideParts[Description.simplified().toLower()].push_back(PieceData);
	}

	return mSideParts;
}

std::vector<lcPieceData*> lcPartMirrorCache::GetPossibleTwins(const lcPieceData* PieceData)
{
	const QString TwinDescription = GetTwinDescription(QString::fromLatin1(PieceData->m_strDescription));

	if (TwinDescription.isEmpty())
		return std::vector<lcPieceData*>();

	const std::map<QString, std::vector<lcPieceData*>>& SideParts = GetSideParts();
	const auto Twins = SideParts.find(TwinDescription);

	return Twins != SideParts.end() ? Twins->second : std::vector<lcPieceData*>();
}

const lcPartMirrorCache::Shape& lcPartMirrorCache::GetShape(lcPieceData* PieceData)
{
	const auto [Entry, Inserted] = mShapes.emplace(PieceData, Shape());
	Shape& PartShape = Entry->second;

	if (!Inserted)
		return PartShape;

	// Parts that no model uses can be unloaded at any time.
	const lcPieceDataRef PieceDataRef(PieceData);

	if (!lcGetPiecesLibrary()->WaitForPieceData(PieceDataRef) || PieceData->GetAssetState() != lcAssetState::Loaded || !PieceData->GetMesh())
	{
		mMissingParts.push_back(PieceData);

		return PartShape;
	}

	const lcMesh* const Mesh = PieceData->GetMesh();
	const lcMeshLod& Lod = Mesh->mLods[LC_MESH_LOD_HIGH];
	std::vector<bool> UsedVertices(Mesh->mNumVertices, false), UsedTexturedVertices(Mesh->mNumTexturedVertices, false);
	std::map<int, std::vector<lcVector3>> PrintPoints;

	for (int SectionIndex = 0; SectionIndex < Lod.NumSections; SectionIndex++)
	{
		const lcMeshSection& Section = Lod.Sections[SectionIndex];

		if (!(Section.PrimitiveType & (LC_MESH_TRIANGLES | LC_MESH_TEXTURED_TRIANGLES)))
			continue;

		const bool Textured = Section.PrimitiveType != LC_MESH_TRIANGLES;
		std::vector<bool>& Used = Textured ? UsedTexturedVertices : UsedVertices;
		const char* const Indices = static_cast<const char*>(Mesh->mIndexData) + Section.DrawOffset;
		const bool IsPrint = (PieceData->IsDecorated() && Section.ColorIndex != gDefaultColor) || (Textured && PieceData->GetBasePart());

		PartShape.HasTextures |= IsPrint && Textured;

		for (int Index = 0; Index < Section.DrawCount; Index++)
		{
			const GLuint Vertex = Mesh->mIndexType == GL_UNSIGNED_SHORT ? reinterpret_cast<const GLushort*>(Indices)[Index] : reinterpret_cast<const GLuint*>(Indices)[Index];

			Used[Vertex] = true;

			if (IsPrint)
				PrintPoints[Section.ColorIndex].push_back(Textured ? Mesh->GetTexturedVertexData()[Vertex].Position : Mesh->GetVertexData()[Vertex].Position);
		}
	}

	std::vector<std::pair<lcVector3, lcVector3>> Studs;

	for (const lcConnection& Connection : PieceData->GetConnections())
	{
		const lcCylinderConnection* const Cylinder = std::get_if<lcCylinderConnection>(&Connection.Shape);

		if (Cylinder && Cylinder->StudType == lcStudType::Male)
			Studs.emplace_back(Connection.Frame.GetTranslation(), lcNormalize(lcVector3(Connection.Frame[2])));
	}

	const auto IsInsideStud = [&Studs](const lcVector3& Position)
	{
		return std::any_of(Studs.begin(), Studs.end(), [&Position](const std::pair<lcVector3, lcVector3>& Stud)
		{
			const lcVector3 Offset = Position - Stud.first;
			const float Height = lcDot(Offset, Stud.second);

			return Height > 0.05f && Height < lcPartMirrorStudHeight && lcLengthSquared(Offset) - Height * Height < lcPartMirrorStudRadius * lcPartMirrorStudRadius;
		});
	};

	std::vector<lcVector3> Points;

	for (int Vertex = 0; Vertex < Mesh->mNumVertices; Vertex++)
		if (UsedVertices[Vertex] && !IsInsideStud(Mesh->GetVertexData()[Vertex].Position))
			Points.push_back(Mesh->GetVertexData()[Vertex].Position);

	for (int Vertex = 0; Vertex < Mesh->mNumTexturedVertices; Vertex++)
		if (UsedTexturedVertices[Vertex] && !IsInsideStud(Mesh->GetTexturedVertexData()[Vertex].Position))
			Points.push_back(Mesh->GetTexturedVertexData()[Vertex].Position);

	if (Points.empty())
		return PartShape;

	lcVector3 Min(FLT_MAX, FLT_MAX, FLT_MAX), Max(-FLT_MAX, -FLT_MAX, -FLT_MAX);

	for (const lcVector3& Point : Points)
	{
		Min = lcMin(Min, Point);
		Max = lcMax(Max, Point);
	}

	PartShape.Center = (Min + Max) * 0.5f;
	PartShape.HalfSize = (Max - Min) * 0.5f;

	SetPoints(PartShape, std::move(Points), PartShape.Center);
	mPointCount += PartShape.Points.size();

	for (auto& [ColorIndex, ColorPoints] : PrintPoints)
	{
		ColorPoints.erase(std::remove_if(ColorPoints.begin(), ColorPoints.end(), IsInsideStud), ColorPoints.end());

		if (!ColorPoints.empty())
			SetPoints(PartShape.Prints[ColorIndex], std::move(ColorPoints), PartShape.Center);
	}

	return PartShape;
}

void lcPartMirrorCache::SetPoints(PointSet& Set, std::vector<lcVector3>&& Points, const lcVector3& Center)
{
	const auto IsLess = [](const lcVector3& First, const lcVector3& Second)
	{
		return std::tie(First.x, First.y, First.z) < std::tie(Second.x, Second.y, Second.z);
	};

	for (lcVector3& Point : Points)
		for (int Axis = 0; Axis < 3; Axis++)
			Point[Axis] = roundf(Point[Axis] * 1000.0f) / 1000.0f;

	// Vertices at the same place have one entry for each normal, which would count as many.
	std::sort(Points.begin(), Points.end(), IsLess);
	Points.erase(std::unique(Points.begin(), Points.end(), [&IsLess](const lcVector3& First, const lcVector3& Second) { return !IsLess(First, Second) && !IsLess(Second, First); }), Points.end());

	for (lcVector3& Point : Points)
	{
		Point -= Center;
		Set.Cells.insert(lcPartMirrorGetCell(static_cast<int>(floorf(Point.x / lcPartMirrorCellSize)), static_cast<int>(floorf(Point.y / lcPartMirrorCellSize)), static_cast<int>(floorf(Point.z / lcPartMirrorCellSize))));
	}

	Set.Points = std::move(Points);
}

// Returns the share of points with a point of the other shape next to them. The result can be too large if it's less than MinMatch.
float lcPartMirrorCache::GetMatch(const PointSet& From, const PointSet& To, const lcMatrix33& Rotation, float MinMatch)
{
	const size_t Step = (From.Points.size() + lcPartMirrorMaxPoints - 1) / lcPartMirrorMaxPoints;
	const size_t Count = (From.Points.size() + Step - 1) / Step;
	const size_t MaxMissing = static_cast<size_t>((1.0f - MinMatch) * Count) + 1;
	size_t Missing = 0;

	const auto HasPoint = [&To](const lcVector3& Point)
	{
		const int x = static_cast<int>(floorf(Point.x / lcPartMirrorCellSize));
		const int y = static_cast<int>(floorf(Point.y / lcPartMirrorCellSize));
		const int z = static_cast<int>(floorf(Point.z / lcPartMirrorCellSize));

		if (To.Cells.find(lcPartMirrorGetCell(x, y, z)) != To.Cells.end())
			return true;

		for (int OffsetX = -1; OffsetX <= 1; OffsetX++)
			for (int OffsetY = -1; OffsetY <= 1; OffsetY++)
				for (int OffsetZ = -1; OffsetZ <= 1; OffsetZ++)
					if (To.Cells.find(lcPartMirrorGetCell(x + OffsetX, y + OffsetY, z + OffsetZ)) != To.Cells.end())
						return true;

		return false;
	};

	for (size_t Index = 0; Index < From.Points.size() && Missing <= MaxMissing; Index += Step)
		if (!HasPoint(lcMul(From.Points[Index], Rotation)))
			Missing++;

	return 1.0f - static_cast<float>(Missing) / static_cast<float>(Count);
}

// Returns the ways to mirror one shape into the other one that match best. The studs keep their direction if the shape has to stay upright.
std::vector<lcMatrix44> lcPartMirrorCache::FindSymmetries(const Shape& From, const Shape& To, bool KeepUpright, float& BestMatch)
{
	constexpr float MatchTolerance = 0.005f;
	const std::vector<lcMatrix33>& Rotations = GetRotations();
	std::vector<std::pair<float, lcMatrix33>> Matches;

	BestMatch = 0.0f;

	if (From.Points.empty() || To.Points.empty())
	{
		for (int Axis = 0; Axis < 3; Axis++)
			Matches.emplace_back(0.0f, Rotations[Axis]);
	}
	else
	{
		for (const lcMatrix33& Rotation : Rotations)
		{
			if (KeepUpright && Rotation[2][2] < 1.0f)
				continue;

			bool SameSize = true;

			for (int Axis = 0; Axis < 3; Axis++)
			{
				const float HalfSize = fabsf(Rotation[0][Axis]) * From.HalfSize.x + fabsf(Rotation[1][Axis]) * From.HalfSize.y + fabsf(Rotation[2][Axis]) * From.HalfSize.z;

				SameSize &= fabsf(HalfSize - To.HalfSize[Axis]) <= lcPartMirrorSizeTolerance;
			}

			if (!SameSize)
				continue;

			// Both directions, so that all points of both shapes count.
			const float MinMatch = qMin(qMax(BestMatch - MatchTolerance, 0.0f), lcPartMirrorSymmetricMatch);
			float Match = GetMatch(From, To, Rotation, MinMatch);

			if (Match >= MinMatch)
				Match = qMin(Match, GetMatch(To, From, lcMatrix33Transpose(Rotation), MinMatch));

			BestMatch = qMax(BestMatch, Match);
			Matches.emplace_back(Match, Rotation);
		}
	}

	std::vector<lcMatrix44> Symmetries;
	const float MinMatch = qMin(BestMatch - MatchTolerance, lcPartMirrorSymmetricMatch);

	for (const auto& [Match, Rotation] : Matches)
	{
		if (Match < MinMatch)
			continue;

		lcVector3 Offset = To.Center - lcMul(From.Center, Rotation);

		// Keep the pieces on the grid if the vertices are not exact.
		for (int Axis = 0; Axis < 3; Axis++)
		{
			const float Rounded = roundf(Offset[Axis] * 2.0f) / 2.0f;

			if (fabsf(Offset[Axis] - Rounded) < 0.05f)
				Offset[Axis] = Rounded;
		}

		Symmetries.emplace_back(lcMatrix44(Rotation, Offset));
	}

	return Symmetries;
}

// Checks each color on its own, because a print can have much fewer vertices than the rest of the part.
bool lcPartMirrorCache::IsSamePrint(const Shape& From, const Shape& To, const lcMatrix33& Rotation)
{
	// The images aren't compared.
	if (From.HasTextures || To.HasTextures || From.Prints.size() != To.Prints.size())
		return false;

	const lcMatrix33 Inverse = lcMatrix33Transpose(Rotation);

	return std::all_of(From.Prints.begin(), From.Prints.end(), [&](const std::pair<const int, PointSet>& Print)
	{
		const auto Other = To.Prints.find(Print.first);

		return Other != To.Prints.end() && GetMatch(Print.second, Other->second, Rotation, lcPartMirrorPrintMatch) >= lcPartMirrorPrintMatch &&
			GetMatch(Other->second, Print.second, Inverse, lcPartMirrorPrintMatch) >= lcPartMirrorPrintMatch;
	});
}

// Removes the symmetries that only fit the shape. Keeps all of them and returns false if the print doesn't fit with any.
bool lcPartMirrorCache::KeepPrintSymmetries(const Shape& From, const Shape& To, std::vector<lcMatrix44>& Symmetries)
{
	std::vector<lcMatrix44> PrintSymmetries;

	for (const lcMatrix44& Symmetry : Symmetries)
		if (IsSamePrint(From, To, lcMatrix33(Symmetry)))
			PrintSymmetries.push_back(Symmetry);

	if (PrintSymmetries.empty())
		return false;

	Symmetries = std::move(PrintSymmetries);

	return true;
}

// Only keeps the symmetries that put the print at the right place, if there are any. Used if it doesn't look the same.
void lcPartMirrorCache::KeepPrintPlaces(const Shape& From, const Shape& To, std::vector<lcMatrix44>& Symmetries)
{
	constexpr float Tolerance = 2.0f;

	const auto GetPrintBox = [](const Shape& PartShape, const lcMatrix33& Rotation, lcVector3& Min, lcVector3& Max)
	{
		Min = lcVector3(FLT_MAX, FLT_MAX, FLT_MAX);
		Max = lcVector3(-FLT_MAX, -FLT_MAX, -FLT_MAX);

		for (const auto& [ColorIndex, Print] : PartShape.Prints)
		{
			for (const lcVector3& Point : Print.Points)
			{
				const lcVector3 Rotated = lcMul(Point, Rotation);

				Min = lcMin(Min, Rotated);
				Max = lcMax(Max, Rotated);
			}
		}
	};

	if (From.Prints.empty() || To.Prints.empty())
		return;

	std::vector<lcMatrix44> PlaceSymmetries;
	lcVector3 ToMin, ToMax;

	GetPrintBox(To, lcMatrix33Identity(), ToMin, ToMax);

	for (const lcMatrix44& Symmetry : Symmetries)
	{
		lcVector3 FromMin, FromMax;

		GetPrintBox(From, lcMatrix33(Symmetry), FromMin, FromMax);

		if (lcLength(FromMin - ToMin) < Tolerance && lcLength(FromMax - ToMax) < Tolerance)
			PlaceSymmetries.push_back(Symmetry);
	}

	if (!PlaceSymmetries.empty())
		Symmetries = std::move(PlaceSymmetries);
}

const lcMatrix44& lcPartMirrorCache::GetBestSymmetry(const std::vector<lcMatrix44>& Symmetries, const lcMatrix44& World, const lcMatrix44& Plane)
{
	size_t Best = 0;
	float BestSimilarity = -FLT_MAX;

	for (size_t Index = 0; Index < Symmetries.size(); Index++)
	{
		const lcMatrix44 Mirrored = lcMul(lcMul(Symmetries[Index], World), Plane);
		float Similarity = 0.0f;

		for (int Row = 0; Row < 3; Row++)
			Similarity += lcDot3(Mirrored[Row], World[Row]);

		if (Similarity > BestSimilarity + 0.001f)
		{
			BestSimilarity = Similarity;
			Best = Index;
		}
	}

	return Symmetries[Best];
}

lcMatrix44 lcPartMirrorCache::GetMirroredTransform(const lcPartMirror& Mirror, const lcMatrix44& World, const lcMatrix44& Plane)
{
	// Files can have pieces with a mirrored matrix, which is right for the same part again.
	if (World.Determinant() < 0.0f)
		return lcMul(World, Plane);

	return lcMul(lcMul(GetBestSymmetry(Mirror.Symmetries, World, Plane), World), Plane);
}

lcMatrix44 lcPartMirrorCache::GetPlaneMatrix(const lcVector3& Normal, const lcVector3& Point)
{
	const lcVector3 Direction = lcNormalize(Normal);
	lcMatrix33 Rotation = lcMatrix33Identity();

	for (int Row = 0; Row < 3; Row++)
		for (int Column = 0; Column < 3; Column++)
			Rotation[Row][Column] -= 2.0f * Direction[Row] * Direction[Column];

	return lcMatrix44(Rotation, Direction * (2.0f * lcDot(Point, Direction)));
}

std::vector<std::pair<std::string, std::string>> lcPartMirrorCache::LoadTwins(const QString& FileName)
{
	std::vector<std::pair<std::string, std::string>> Twins;
	QFile File(FileName);

	if (!File.open(QIODevice::ReadOnly))
		return Twins;

	while (!File.atEnd())
	{
		const QList<QByteArray> Names = File.readLine().simplified().toUpper().split(' ');

		if (Names.size() == 2 && !Names[0].startsWith('#'))
			Twins.emplace_back(Names[0].toStdString(), Names[1].toStdString());
	}

	return Twins;
}
