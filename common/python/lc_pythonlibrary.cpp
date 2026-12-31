#include "lc_global.h"
#include "lc_pythontransform.h"
#include "camera.h"
#include "lc_application.h"
#include "lc_background.h"
#include "lc_library.h"
#include "lc_piecedata.h"
#include "piece.h"

struct lcPythonPartSummary
{
	std::string PartId;
	std::string Description;

	explicit lcPythonPartSummary(const lcPieceData& Part)
		: PartId(QString::fromLatin1(Part.mFileName).toStdString()), Description(QString::fromLatin1(Part.m_strDescription).toStdString())
	{
	}
};

struct lcPythonPartInfo
{
	lcPythonPartSummary Summary;
	lcBoundingBox Bounds;
	lcConnections Connections;
};

template<typename T>
static pybind11::typing::Tuple<T, pybind11::ellipsis> lcPythonSnapshotTuple(const std::vector<T>& Values)
{
	pybind11::typing::Tuple<T, pybind11::ellipsis> Result(Values.size());

	for (size_t Index = 0; Index < Values.size(); Index++)
		Result[Index] = pybind11::cast(Values[Index], pybind11::return_value_policy::copy);

	return Result;
}

static lcPiecesLibrary& lcPythonPartsLibrary()
{
	lcPythonRuntime::CheckApi();
	lcPiecesLibrary* Library = lcGetPiecesLibrary();

	if (!Library)
		throw lcPythonDocumentError("The parts library is unavailable.");

	return *Library;
}

static size_t lcPythonPageArgument(pybind11::handle Value)
{
	if (!PyLong_Check(Value.ptr()) || PyBool_Check(Value.ptr()))
		throw pybind11::type_error("limit and offset must be integers.");

	try
	{
		return Value.cast<size_t>();
	}
	catch (const pybind11::cast_error&)
	{
		throw pybind11::value_error("limit and offset must be nonnegative and fit in a platform index.");
	}
}

static pybind11::typing::Tuple<lcPythonPartSummary, pybind11::ellipsis> lcPythonSearchParts(
	const pybind11::str& Query, pybind11::handle Limit, pybind11::handle Offset, bool DescriptionOnly,
	bool ExcludePatterned, bool ExcludeStickers, bool ExcludeAliases)
{
	lcPiecesLibrary& Library = lcPythonPartsLibrary();
	const size_t Count = lcPythonPageArgument(Limit);
	size_t Skip = lcPythonPageArgument(Offset);
	QString Text = QString::fromStdString(Query.cast<std::string>()).simplified();

	if (Text.contains(QChar::Null))
		throw pybind11::value_error("A query cannot contain NUL.");

	Text.replace(QLatin1Char('\\'), QLatin1Char('/'));
	// Normalize dimensions such as 2x4 after retaining the original ID for exact matching.
	static const QRegularExpression Dimension(QStringLiteral(R"((?<=\d)\s*[xX]\s*(?=\d))"));
	const QString QueryText = QString(Text).replace(Dimension, QStringLiteral(" x ")).toLower();
	QStringList Tokens = QueryText.split(QLatin1Char(' '));
	Tokens.sort();

	const QByteArray Name = Text.toLatin1();
	const lcPieceData* Exact = !DescriptionOnly && Name.size() < LC_PIECE_NAME_LEN ? Library.FindPieceData(Name.constData(), nullptr) : nullptr;
	std::vector<lcPythonPartSummary> Matches;
	std::array<std::vector<const lcPieceData*>, 6> Ranked;

	if (!Count)
		return lcPythonSnapshotTuple(Matches);

	const auto Match = [&](const lcPieceData* Part)
	{
		if (!Part->IsLibraryPiece() || (ExcludeAliases && Part->IsAlias()))
			return;

		const QString Description = QString::fromLatin1(Part->m_strDescription);
		const QString Id = DescriptionOnly ? QString() : QString::fromLatin1(Part->mFileName);

		if (Part != Exact && !std::all_of(Tokens.begin(), Tokens.end(), [&](const QString& Token)
		{
			return Description.contains(Token, Qt::CaseInsensitive) || (!DescriptionOnly && Id.contains(Token, Qt::CaseInsensitive));
		}))
			return;

		// LeoCAD's decorated flag covers both printed patterns and applied stickers.
		if (ExcludePatterned || ExcludeStickers)
		{
			static const QRegularExpression Sticker(QStringLiteral(R"(\bstickers?\b)"), QRegularExpression::CaseInsensitiveOption);
			const bool IsSticker = Sticker.match(Description).hasMatch();

			if ((ExcludeStickers && IsSticker) || (ExcludePatterned && Part->IsDecorated() && !IsSticker))
				return;
		}

		if (Part == Exact || Text.isEmpty())
		{
			Ranked[0].push_back(Part);
			return;
		}

		const QString Normalized = Description.simplified().toLower();

		if (Normalized == QueryText)
			Ranked[1].push_back(Part);
		else if (Normalized.startsWith(QueryText + QLatin1Char(' ')))
			Ranked[2].push_back(Part);
		else
		{
			// "Round brick 2 x 2" should also find "Brick 2 x 2 Round".
			QStringList Words = Normalized.split(QLatin1Char(' '));
			QStringList Prefix = Words.mid(0, Tokens.size());
			Prefix.sort();

			if (Prefix == Tokens)
				Ranked[3].push_back(Part);
			else
			{
				Words.sort();
				const bool WholeWords = std::includes(Words.begin(), Words.end(), Tokens.begin(), Tokens.end());
				Ranked[WholeWords ? 4 : 5].push_back(Part);
			}
		}
	};

	for (const lcPieceData* Part : Library.GetParts())
		Match(Part);

	// Prefer shorter descriptions for reordered prefixes, leaving ties in library order.
	std::stable_sort(Ranked[3].begin(), Ranked[3].end(), [](const lcPieceData* Left, const lcPieceData* Right)
	{
		return strlen(Left->m_strDescription) < strlen(Right->m_strDescription);
	});

	for (const std::vector<const lcPieceData*>& Group : Ranked)
	{
		for (const lcPieceData* Part : Group)
		{
			if (Skip)
				Skip--;
			else
				Matches.emplace_back(*Part);

			if (Matches.size() == Count)
				return lcPythonSnapshotTuple(Matches);
		}
	}

	return lcPythonSnapshotTuple(Matches);
}

static lcPieceDataRef lcPythonLoadPart(const QString& Id)
{
	lcPiecesLibrary& Library = lcPythonPartsLibrary();
	const QByteArray Name = Id.toLatin1();

	if (Name.size() >= LC_PIECE_NAME_LEN || QString::fromLatin1(Name) != Id)
		throw pybind11::key_error(Id.toStdString());

	const lcPieceDataRef Part = Library.AcquirePieceData(Name.constData(), nullptr, lcAcquirePieceDataFlags());

	if (!Part || !Part->IsLibraryPiece())
		throw pybind11::key_error(Id.toStdString());

	if (!Library.WaitForPieceData(Part) || !Part->GetMesh())
		throw lcPythonDocumentError("Cannot load geometry for " + Id.toStdString());

	const lcBoundingBox& Bounds = Part->GetBoundingBox();

	if (!lcBoundingBoxIsValid(Bounds.Min, Bounds.Max))
		throw lcPythonDocumentError("Invalid geometry bounds for " + Id.toStdString());

	return Part;
}

static lcPythonPartInfo lcPythonGetPart(pybind11::handle PartId)
{
	const lcPieceDataRef Part = lcPythonLoadPart(lcPythonEditText(PartId));
	return lcPythonPartInfo{ lcPythonPartSummary(*Part.Get()), Part->GetBoundingBox(), Part->GetConnections() };
}

static bool lcPythonPartSaveImage(const lcPythonPartInfo& Self, pybind11::handle Path, pybind11::handle Orientation,
                                  pybind11::handle Color, pybind11::handle Width, pybind11::handle Height, bool Transparent)
{
	const QString FileName = lcPythonFilePath(Path);
	const QSize Size = lcPythonImageSize(Width, Height);
	const lcMatrix33 Rotation = lcPythonRotation(lcPythonReadVector<lcVector3>(Orientation, 3), lcMatrix44Identity());
	const int ColorIndex = lcPythonReadColorIndex(Color);
	const lcPieceDataRef Data = lcPythonLoadPart(QString::fromStdString(Self.Summary.PartId));

	lcModel Preview(QString(), nullptr, true);
	Preview.SetPreviewPieceData(Data.Get(), ColorIndex);
	Preview.GetPieces().front()->Initialize(lcMatrix44(Rotation, lcVector3(0, 0, 0)), 1);
	lcPythonDocumentResult(Preview.EnsureAssetsReady());

	lcCamera Camera(true);
	Camera.SetViewpoint(lcViewpoint::Home);
	Camera.ZoomExtents(static_cast<float>(Size.width()) / Size.height(),
		Preview.GetPiecesBoundingBoxPointsAtStep(1, lcGeometryBoundsMode::AvailableOnly), 1, false, true);

	const lcBackgroundOptions Background{ Transparent ? lcBackgroundMode::Transparent : lcBackgroundMode::Opaque };
	lcPythonDocumentResult(Preview.SaveStepImages(FileName, false, Size.width(), Size.height(), 1, 1, Background, &Camera));
	return true;
}

static const char* lcPythonGender(lcConnectionGender Gender)
{
	return Gender == lcConnectionGender::Male ? "male" : "female";
}

void lcPythonRegisterLibrary(pybind11::module_& Module)
{
	pybind11::class_<lcPythonPartSummary>(Module, "PartSummary", pybind11::is_final(), "Library metadata without geometry.")
		.def_readonly("part_id", &lcPythonPartSummary::PartId, "Library filename including its extension.")
		.def_readonly("description", &lcPythonPartSummary::Description, "Part description from the library index.");

	pybind11::class_<lcBoundingBox>(Module, "Bounds", pybind11::is_final(), "Axis-aligned geometry bounds in LeoCAD coordinates and LDraw units.")
		.def_property_readonly("min", [](const lcBoundingBox& Box) { return lcPythonVector(Box.Min); }, "Minimum x, y and z.")
		.def_property_readonly("max", [](const lcBoundingBox& Box) { return lcPythonVector(Box.Max); }, "Maximum x, y and z.");

	using Cylinder = lcCylinderConnection;
	pybind11::class_<Cylinder::Section>(Module, "CylinderSection", pybind11::is_final(), "One section along a cylinder's axis.")
		.def_property_readonly("profile", [](const Cylinder::Section& Section)
		{
			static constexpr const char* Profiles[] = { "round", "axle", "square", "flex_previous", "flex_next" };
			return Profiles[static_cast<size_t>(Section.Profile)];
		}, "Cross section profile or reference to an adjacent section.")
		.def_readonly("radius", &Cylinder::Section::Radius, "Section radius.")
		.def_readonly("length", &Cylinder::Section::Length, "Section length.");

	pybind11::class_<Cylinder>(Module, "CylinderConnection", pybind11::is_final(), "A cylindrical connector with ordered sections.")
		.def_property_readonly("sections", [](const Cylinder& Shape) { return lcPythonSnapshotTuple(Shape.Sections); }, "Sections in declaration order.")
		.def_property_readonly("gender", [](const Cylinder& Shape) { return lcPythonGender(Shape.Gender); }, "Male or female.")
		.def_property_readonly("caps", [](const Cylinder& Shape)
		{
			static constexpr const char* Caps[] = { "none", "a", "b", "both" };
			return Caps[static_cast<size_t>(Shape.Caps)];
		}, "Capped ends, one of none, a, b or both.")
		.def_readonly("centered", &Cylinder::Centered, "Whether the frame is centered along the axis.")
		.def_readonly("sliding", &Cylinder::Sliding, "Whether axial sliding is allowed.");

	pybind11::class_<lcClipConnection>(Module, "ClipConnection", pybind11::is_final(), "A clip connector.")
		.def_readonly("radius", &lcClipConnection::Radius, "Clip radius.")
		.def_readonly("length", &lcClipConnection::Length, "Clip length.")
		.def_readonly("centered", &lcClipConnection::Centered, "Whether the frame is centered along the axis.")
		.def_readonly("sliding", &lcClipConnection::Sliding, "Whether axial sliding is allowed.");

	pybind11::class_<lcFingersConnection>(Module, "FingersConnection", pybind11::is_final(), "An alternating sequence of hinge fingers.")
		.def_property_readonly("widths", [](const lcFingersConnection& Shape) { return lcPythonSnapshotTuple(Shape.Widths); }, "Finger widths in declaration order.")
		.def_readonly("radius", &lcFingersConnection::Radius, "Finger radius.")
		.def_property_readonly("first_gender", [](const lcFingersConnection& Shape) { return lcPythonGender(Shape.FirstGender); }, "Gender of the first finger.")
		.def_readonly("centered", &lcFingersConnection::Centered, "Whether the frame is centered along the axis.");

	pybind11::class_<lcGenericConnection>(Module, "GenericConnection", pybind11::is_final(), "A connector defined by a bounding shape and matching rule.")
		.def_property_readonly("bounds_shape", [](const lcGenericConnection& Shape)
		{
			static constexpr const char* Shapes[] = { "point", "box", "cube", "cylinder", "sphere" };
			return Shapes[static_cast<size_t>(Shape.BoundsShape)];
		}, "Shape of the connector bounds.")
		.def_property_readonly("dimensions", [](const lcGenericConnection& Shape) { return lcPythonVector(Shape.Dimensions); }, "Local box half-extents or shape parameters in declaration order.")
		.def_property_readonly("gender", [](const lcGenericConnection& Shape) { return lcPythonGender(Shape.Gender); }, "Male or female.")
		.def_readonly("match_rule", &lcGenericConnection::MatchRule, "Matching rule from the connection declaration.")
		.def_readonly("placement_mode", &lcGenericConnection::PlacementMode, "Placement mode from the connection declaration.");

	pybind11::class_<lcConnectionMating>(Module, "ConnectionMating", pybind11::is_final(),
		"One way two connectors can mate. The first connector is self and the second is other. Distances use LDraw units.")
		.def_readonly("first_offset", &lcConnectionMating::FirstOffset, "Offset along the first connector's local +Z axis.")
		.def_readonly("second_offset", &lcConnectionMating::SecondOffset, "Offset along the second connector's local +Z axis.")
		.def_readonly("direction", &lcConnectionMating::Direction, "Axis direction after mating, +1 for aligned or -1 for opposed.")
		.def_readonly("travel", &lcConnectionMating::Travel, "Maximum axial displacement in either direction from the mating position.")
		.def_readonly("travel_on_first", &lcConnectionMating::TravelOnFirst, "When travel is nonzero, True if it applies to the first connector and False for the second.")
		.def_readonly("axle_in_round_hole", &lcConnectionMating::AxleInRoundHole,
			"True when this mating pairs an axle with a round hole. Snapping favors an equally close pin fit.")
		.def_readonly("clip_bar_half_span", &lcConnectionMating::ClipBarHalfSpan,
			"Half the length of the bar segment that accepts the clip. Snapping uses this to check the picked position. Zero for other matings.");

	pybind11::class_<lcConnection>(Module, "Connection", pybind11::is_final(), "A connector in part-local coordinates. Its axis is local +Z.")
		.def_property_readonly("frame", [](const lcConnection& Connection) { return lcPythonMatrix(Connection.Frame); }, "Connector-to-part transform using row vectors. The last row contains the origin.")
		.def_property_readonly("scale", [](const lcConnection& Connection) { return lcPythonVector(Connection.Scale); }, "Apply these local axis scales before the frame transform.")
		.def_readonly("group", &lcConnection::Group, "Connection group, or an empty string.")
		.def_readonly("shape", &lcConnection::Shape, "Shape-specific connector parameters.")
		.def("is_compatible_with", [](const lcConnection& Self, const lcConnection& Other)
		{
			lcPythonRuntime::CheckApi();
			return Self.IsCompatibleWith(Other);
		}, pybind11::arg("other"), "Return True if these connectors have at least one possible mating.")
		.def("get_matings", [](const lcConnection& Self, const lcConnection& Other)
		{
			lcPythonRuntime::CheckApi();
			return lcPythonSnapshotTuple(Self.GetMatings(Other));
		}, pybind11::arg("other"), "Return all possible matings in native order, or an empty tuple for incompatible connectors.");

	pybind11::class_<lcPythonPartInfo>(Module, "PartInfo", pybind11::is_final(), "A snapshot of one library part in its local coordinate system.")
		.def_property_readonly("part_id", [](const lcPythonPartInfo& Part) { return Part.Summary.PartId; }, "Library filename including its extension.")
		.def_property_readonly("description", [](const lcPythonPartInfo& Part) { return Part.Summary.Description; }, "Part description from the library index.")
		.def_readonly("bounds", &lcPythonPartInfo::Bounds, "Local geometry bounds in LDraw units, including studs and protrusions. "
			"Do not use the full bounding box height for stacking. A standard brick spans Z=[-24, 4] but stacks every 24 units because its studs interlock.")
		.def_property_readonly("connections", [](const lcPythonPartInfo& Part) { return lcPythonSnapshotTuple(Part.Connections); }, "Declared connectors in library order, or an empty tuple.")
		.def("save_image", lcPythonPartSaveImage, pybind11::arg("path"), pybind11::kw_only(),
			pybind11::arg("orientation") = pybind11::make_tuple(0, 0, 0), pybind11::arg("color") = 16,
			pybind11::arg("width") = pybind11::none(), pybind11::arg("height") = pybind11::none(), pybind11::arg("transparent").noconvert() = true,
			"Render this library ID in a private home view fitted to the part. Orientation uses XYZ degrees like Piece.rotation. "
			"Color is an LDraw code. Dimensions default to the image preferences and must be 1 to 32768 pixels. "
			"Set transparent=False for the configured background. The extension selects the format, with PNG for no extension. "
			"Return True or raise DocumentError on render or write failure. An ID missing from the current library raises KeyError.");

	Module.def("search_parts", lcPythonSearchParts, pybind11::arg("query"), pybind11::kw_only(), pybind11::arg("limit") = 50, pybind11::arg("offset") = 0,
		pybind11::arg("description_only").noconvert() = false, pybind11::arg("exclude_patterned").noconvert() = false,
		pybind11::arg("exclude_stickers").noconvert() = false, pybind11::arg("exclude_aliases").noconvert() = false,
		"Search without loading geometry. All whitespace-separated terms must match the ID or description, ignoring case. "
		"Set description_only=True to ignore IDs. An empty query browses all parts. "
		"Use exclude_patterned for printed parts, exclude_stickers for descriptions containing the word sticker or stickers, and exclude_aliases for aliases. "
		"Rank exact IDs, exact descriptions, description prefixes, whole words and substring matches in that order. Accept compact dimensions like 2x4. Filter and rank before pagination. Skip offset matches and return up to limit results. Both must be nonnegative.");
	Module.def("get_part", lcPythonGetPart, pybind11::arg("part_id"),
		"Load one library part by filename, ignoring case and slash direction. Project-local models are excluded. "
		"Raise KeyError for an unknown ID or DocumentError if geometry cannot be loaded.");
}
