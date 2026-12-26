#include "lc_global.h"
#include "lc_connectionplacement.h"
#include "lc_library.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_piecedata.h"
#include "project.h"

constexpr size_t LC_MCP_ATTACH_ALTERNATIVES = 5;
constexpr size_t LC_MCP_ATTACH_MAX_SEATS = 1000;
constexpr float LC_MCP_ATTACH_NEAR_DISTANCE = 20.0f;
constexpr float LC_MCP_ATTACH_NEAR_TOLERANCE = 0.1f;

// Names of the types in the order of lcConnectorType.
static const std::array<const char*, static_cast<size_t>(lcConnectorType::Count)> gMcpConnectorTypes =
{
	"stud", "tube", "pin", "pin_hole", "axle", "axle_hole", "bar", "bar_hole", "clip", "fingers", "click_fingers", "ball", "socket", "shaft", "hole", "other"
};

QJsonArray lcMcpGetConnectorTypes()
{
	QJsonArray Types;

	for (const char* Type : gMcpConnectorTypes)
		Types.append(QLatin1String(Type));

	return Types;
}

static QLatin1String lcMcpGetConnectorType(const lcConnection* Connection)
{
	return QLatin1String(gMcpConnectorTypes[static_cast<size_t>(lcConnectionPlacement::GetType(*Connection))]);
}

static std::optional<lcConnectorType> lcMcpFindConnectorType(const QString& Name)
{
	for (size_t Type = 0; Type < gMcpConnectorTypes.size(); Type++)
		if (Name == QLatin1String(gMcpConnectorTypes[Type]))
			return static_cast<lcConnectorType>(Type);

	return std::nullopt;
}

static std::array<float, 3> lcMcpGetVector(const lcVector3& Vector)
{
	return lcMcpTransformFromMatrix(lcMatrix44Translation(Vector)).Position;
}

static double lcMcpGetId(const lcPiece* Piece)
{
	return static_cast<double>(static_cast<uint32_t>(Piece->GetId()));
}

// Returns the reason why a part has no connectors.
static QString lcMcpGetNoConnectorsError(const QString& Name)
{
	if (!lcGetPiecesLibrary()->HasConnectionLibrary())
		return QString::fromLatin1("LeoCAD doesn't know the connectors of %1, because the connection library (shadow.bin) isn't installed next to the parts library. Tell the user that it's needed, it comes with the LeoCAD packages. Place the piece with edit_model instead.").arg(Name);

	return QString::fromLatin1("There is no data for the connectors of %1. Place the piece with edit_model instead.").arg(Name);
}

// Returns the part in the "part" argument with everything that is needed to connect it.
static lcResult<lcPieceDataRef> lcMcpGetConnectionPart(const QJsonObject& Arguments)
{
	const QString Name = Arguments.value(QLatin1String("part")).toString().trimmed();
	const lcPieceDataRef PieceData(lcMcpFindPieceData(Name, lcGetActiveProject()));

	if (!PieceData)
		return lcUnexpected(QString::fromLatin1("Unknown part '%1', use search_parts to find a part.").arg(Name));

	if (!lcGetPiecesLibrary()->EnsurePieceDataAssetsReady(PieceData) && !PieceData->IsModel())
		return lcUnexpected(QString::fromLatin1("Could not load part '%1': %2").arg(Name, lcGetPiecesLibrary()->GetPieceDataLoadError(PieceData.Get())));

	return PieceData;
}

static lcResult<lcPiece*> lcMcpGetConnectionPiece(const lcModel* Model, const QJsonValue& Id)
{
	const lcResult<std::vector<lcPiece*>> Pieces = lcMcpPieceLookup(Model).FindPieces(QJsonArray{ Id });

	if (!Pieces)
		return lcUnexpected(Pieces.error() + QLatin1Char('.'));

	return Pieces.value().front();
}

lcMcpToolResult lcMcpCommands::ListConnectors(const QJsonObject& Arguments)
{
	const bool HasPiece = Arguments.contains(QLatin1String("piece"));

	if (HasPiece == Arguments.contains(QLatin1String("part")))
		return lcMcpToolResult::Error(QLatin1String("Either piece or part is required."));

	std::vector<lcPieceConnector> Connectors;
	lcPieceDataRef PieceData;
	QString Name;
	QJsonObject Data;

	if (HasPiece)
	{
		const lcResult<lcModel*> ModelResult = GetModelArgument(Arguments);

		if (!ModelResult)
			return lcMcpToolResult::Error(ModelResult.error());

		const lcModel* Model = ModelResult.value();
		const lcResult<lcPiece*> PieceResult = lcMcpGetConnectionPiece(Model, Arguments.value(QLatin1String("piece")));

		if (!PieceResult)
			return lcMcpToolResult::Error(PieceResult.error());

		const lcPiece* Piece = PieceResult.value();

		Model->WaitForAssets();
		Connectors = lcConnectionPlacement::GetConnectors(*Model, Piece);
		Name = QString::fromLatin1("piece %1 (%2)").arg(QString::number(lcMcpGetId(Piece), 'f', 0), Piece->GetID());
		Data.insert(QLatin1String("piece"), lcMcpGetId(Piece));
		Data.insert(QLatin1String("part"), Piece->GetID());
	}
	else
	{
		if (Arguments.contains(QLatin1String("model")))
			return lcMcpToolResult::Error(QLatin1String("model can only be used with piece."));

		const lcResult<lcPieceDataRef> PartResult = lcMcpGetConnectionPart(Arguments);

		if (!PartResult)
			return lcMcpToolResult::Error(PartResult.error());

		PieceData = PartResult.value();
		Connectors = lcConnectionPlacement::GetConnectors(PieceData.Get());
		Name = QString::fromLatin1(PieceData->mFileName);
		Data.insert(QLatin1String("part"), Name);
	}

	if (Connectors.empty())
		return lcMcpToolResult::Error(lcMcpGetNoConnectorsError(Name));

	const std::optional<lcConnectorType> Type = lcMcpFindConnectorType(Arguments.value(QLatin1String("type")).toString());
	const bool FreeOnly = Arguments.value(QLatin1String("free_only")).toBool();
	const size_t Total = Connectors.size();
	std::array<size_t, static_cast<size_t>(lcConnectorType::Count)> Counts = {};

	for (const lcPieceConnector& Connector : Connectors)
		Counts[static_cast<size_t>(lcConnectionPlacement::GetType(*Connector.Connection))]++;

	Connectors.erase(std::remove_if(Connectors.begin(), Connectors.end(), [&Type, FreeOnly](const lcPieceConnector& Connector)
	{
		return (Type && lcConnectionPlacement::GetType(*Connector.Connection) != *Type) || (FreeOnly && !Connector.IsFree);
	}), Connectors.end());

	const size_t Offset = std::min(static_cast<size_t>(Arguments.value(QLatin1String("offset")).toDouble()), Connectors.size());
	const size_t Limit = static_cast<size_t>(Arguments.value(QLatin1String("limit")).toInt(LC_MCP_CONNECTORS_DEFAULT_LIMIT));
	const size_t End = Offset + std::min(Limit, Connectors.size() - Offset);
	QStringList CountTexts;
	QJsonObject CountsData;
	QJsonArray Array;

	for (size_t TypeIndex = 0; TypeIndex < Counts.size(); TypeIndex++)
	{
		if (!Counts[TypeIndex])
			continue;

		CountTexts.append(QString::fromLatin1("%1 %2").arg(QString::number(Counts[TypeIndex]), QLatin1String(gMcpConnectorTypes[TypeIndex])));
		CountsData.insert(QLatin1String(gMcpConnectorTypes[TypeIndex]), static_cast<double>(Counts[TypeIndex]));
	}

	QString Text = QString::fromLatin1("The %1 connectors of %2: %3\n").arg(QString::number(Total), Name, CountTexts.join(QLatin1String(", ")));

	if (End - Offset < Total)
		Text += QString::fromLatin1("Showing %1 of the %2 that match, starting at %3.\n").arg(QString::number(End - Offset), QString::number(Connectors.size()), QString::number(Offset));

	Text += QLatin1String("index | type | position | axis | connected to\n");

	for (size_t Index = Offset; Index < End; Index++)
	{
		const lcPieceConnector& Connector = Connectors[Index];
		const std::array<float, 3> Position = lcMcpGetVector(Connector.Position);
		const std::array<float, 3> Axis = lcMcpGetVector(Connector.Axis);
		const QLatin1String TypeName = lcMcpGetConnectorType(Connector.Connection);
		QJsonArray Mates;
		QStringList MateTexts;

		for (const auto& [Piece, MateIndex] : Connector.Mates)
		{
			Mates.append(QJsonObject{ { "piece", lcMcpGetId(Piece) }, { "connector", static_cast<double>(MateIndex) } });
			MateTexts.append(QString::fromLatin1("piece %1 (its connector %2)").arg(QString::number(lcMcpGetId(Piece), 'f', 0), QString::number(MateIndex)));
		}

		Text += QString::number(Connector.Index) + QLatin1String(" | ") + TypeName + QLatin1String(" | ") + lcMcpFloatsToText(Position, 3) + QLatin1String(" | ") + lcMcpFloatsToText(Axis, 4) + QLatin1String(" | ");

		if (HasPiece)
			Text += (MateTexts.isEmpty() ? QString::fromLatin1(Connector.IsFree ? "free" : "used inside of the submodel") : MateTexts.join(QLatin1String(", ")) + (Connector.IsFree ? QLatin1String(", has room for more") : QLatin1String("")));
		else
			Text += QLatin1Char('-');

		Text += QLatin1Char('\n');

		QJsonObject Object{ { "index", static_cast<double>(Connector.Index) }, { "type", TypeName }, { "position", lcMcpFloatsToJson(Position, 3) }, { "axis", lcMcpFloatsToJson(Axis, 4) } };

		if (HasPiece)
		{
			Object.insert(QLatin1String("free"), Connector.IsFree);
			Object.insert(QLatin1String("connected_to"), Mates);
		}

		Array.append(Object);
	}

	Data.insert(QLatin1String("total"), static_cast<double>(Total));
	Data.insert(QLatin1String("types"), CountsData);
	Data.insert(QLatin1String("matching"), static_cast<double>(Connectors.size()));
	Data.insert(QLatin1String("offset"), static_cast<double>(Offset));
	Data.insert(QLatin1String("connectors"), Array);

	if (End < Connectors.size())
		Text += QString::fromLatin1("There are more, continue with offset %1.\n").arg(End);

	return lcMcpToolResult::Success(Text, Data);
}

// Reads a connector that is given by its index or by a point next to it, which is a place in the space of the transform. Returns an error, or an empty string.
static QString lcMcpParseConnector(const QJsonObject& Arguments, const char* Name, size_t Count, const lcMatrix44& Transform, std::optional<uint32_t>& Index, std::optional<lcVector3>& Near)
{
	const QJsonValue Value = Arguments.value(QLatin1String(Name));

	if (Value.isUndefined())
		return QString();

	if (Value.isDouble())
	{
		if (Value.toDouble() >= static_cast<double>(Count))
			return QString::fromLatin1("%1 must be less than %2, see list_connectors.").arg(QLatin1String(Name), QString::number(Count));

		Index = static_cast<uint32_t>(Value.toDouble());

		return QString();
	}

	const QJsonArray Array = Value.toArray();
	lcMcpTransform Point{ {}, { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f } };

	if (Array.size() != 3)
		return QString::fromLatin1("%1 must be an index or a point [x, y, z].").arg(QLatin1String(Name));

	for (int Axis = 0; Axis < 3; Axis++)
	{
		const double Number = Array.at(Axis).toDouble();

		if (!(fabs(Number) <= LC_MCP_MAX_POSITION))
			return QString::fromLatin1("%1 is out of range, the limit is %2.").arg(QLatin1String(Name), QString::number(LC_MCP_MAX_POSITION, 'f', 0));

		Point.Position[Axis] = static_cast<float>(Number);
	}

	Near = lcMul31(lcMcpMatrixFromTransform(Point).GetTranslation(), Transform);

	return QString();
}

static QString lcMcpDescribeConnectors(const std::vector<lcPieceConnector>& Connectors, const std::optional<uint32_t>& Index)
{
	std::array<size_t, static_cast<size_t>(lcConnectorType::Count)> Counts = {};
	QStringList Texts;

	for (const lcPieceConnector& Connector : Connectors)
		if (!Index || Connector.Index == *Index)
			Counts[static_cast<size_t>(lcConnectionPlacement::GetType(*Connector.Connection))]++;

	for (size_t Type = 0; Type < Counts.size(); Type++)
		if (Counts[Type])
			Texts.append(QString::fromLatin1("%1 %2").arg(QString::number(Counts[Type]), QLatin1String(gMcpConnectorTypes[Type])));

	return Texts.join(QLatin1String(", "));
}

static QString lcMcpAddSeat(const lcConnectionSeat& Seat, const std::vector<lcPieceConnector>& Moving, const std::vector<lcPieceConnector>& Target, QJsonObject& Data)
{
	const lcMcpTransform Transform = lcMcpTransformFromMatrix(Seat.Transform);
	const QLatin1String MovingType = lcMcpGetConnectorType(Moving[Seat.MovingConnector].Connection);
	const QLatin1String TargetType = lcMcpGetConnectorType(Target[Seat.TargetConnector].Connection);
	QJsonArray Overlaps;
	QStringList OverlapTexts;

	for (const lcPiece* Piece : Seat.Overlaps)
	{
		Overlaps.append(lcMcpGetId(Piece));
		OverlapTexts.append(QString::number(lcMcpGetId(Piece), 'f', 0));
	}

	Data.insert(QLatin1String("position"), lcMcpFloatsToJson(Transform.Position, 4));
	Data.insert(QLatin1String("rotation"), lcMcpFloatsToJson(Transform.Rotation, 6));
	Data.insert(QLatin1String("connector"), QJsonObject{ { "index", static_cast<double>(Seat.MovingConnector) }, { "type", MovingType } });
	Data.insert(QLatin1String("to_connector"), QJsonObject{ { "index", static_cast<double>(Seat.TargetConnector) }, { "type", TargetType } });
	Data.insert(QLatin1String("contacts"), static_cast<double>(Seat.ContactCount));
	Data.insert(QLatin1String("overlaps"), Overlaps);

	QString Text = QString::fromLatin1("%1 %2 on %3 %4 of the target, at %5 with rotation %6, %7 connected").arg(MovingType, QString::number(Seat.MovingConnector), TargetType, QString::number(Seat.TargetConnector),
		lcMcpFloatsToText(Transform.Position, 4), lcMcpFloatsToText(Transform.Rotation, 6), Seat.ContactCount == 1 ? QLatin1String("1 connector") : QString::number(Seat.ContactCount) + QLatin1String(" connectors"));

	if (!OverlapTexts.isEmpty())
		Text += QLatin1String(", overlaps piece ") + OverlapTexts.join(QLatin1String(", "));

	return Text;
}

// Returns the reason why there is no place for the piece.
static QString lcMcpGetNoSeatError(const lcSeatResult& Result, const lcSeatRequest& Request, const std::vector<lcPieceConnector>& Moving, const std::vector<lcPieceConnector>& Target)
{
	if (!Result.Compatible)
	{
		if (Request.Type)
			return QString::fromLatin1("No connectors fit to each other where one of them is of the type %1. The piece has: %2. The target has: %3.").arg(QLatin1String(gMcpConnectorTypes[static_cast<size_t>(*Request.Type)]),
				lcMcpDescribeConnectors(Moving, Request.MovingConnector), lcMcpDescribeConnectors(Target, Request.TargetConnector));

		return QString::fromLatin1("The connectors don't fit to each other. The piece has: %1. The target has: %2.").arg(lcMcpDescribeConnectors(Moving, Request.MovingConnector), lcMcpDescribeConnectors(Target, Request.TargetConnector));
	}

	if (Result.Taken && Result.Complete)
	{
		QStringList Pieces;

		if (Request.TargetConnector)
			for (const auto& Mate : Target[*Request.TargetConnector].Mates)
				Pieces.append(QString::number(lcMcpGetId(Mate.first), 'f', 0));

		if (!Pieces.isEmpty())
			return QString::fromLatin1("to_connector is already connected to piece %1.").arg(Pieces.join(QLatin1String(", ")));

		return QLatin1String("The connectors are already used by other pieces or inside of the submodel, or the piece would need others that are. See connected_to in list_connectors.");
	}

	if (Result.FixedAngle)
		return QLatin1String("This connection can't be turned like that. Axles in axle holes only fit every 90 degrees, and some connections don't turn at all.");

	if (!Result.Complete)
		return QLatin1String("There are too many ways to connect these pieces, and there was no place among the ones that were tried. Use connector and to_connector to choose the place.");

	return QLatin1String("There is no place where the connectors are connected.");
}

// Adds the ops that move the pieces that hang on another one.
static void lcMcpAddGroupOps(const lcSeatRequest& Request, const lcMatrix44& Transform, QJsonArray& Ops)
{
	const lcMatrix44 Change = lcMul(lcMatrix44AffineInverse(Request.StartTransform), Transform);

	for (const lcPiece* Piece : Request.MovingGroup)
	{
		const lcMcpTransform PieceTransform = lcMcpTransformFromMatrix(lcConnectionPlacement::CleanTransform(lcMul(Piece->mModelWorld, Change)));
		const QJsonArray Pieces{ lcMcpGetId(Piece) };

		Ops.append(QJsonObject{ { "op", "rotate" }, { "pieces", Pieces }, { "rotation", lcMcpFloatsToJson(PieceTransform.Rotation, 6) } });
		Ops.append(QJsonObject{ { "op", "move" }, { "pieces", Pieces }, { "position", lcMcpFloatsToJson(PieceTransform.Position, 4) } });
	}
}

// Adds the pieces that lose their connection to a piece that is moved. Returns a warning, or an empty string.
static QString lcMcpAddDisconnected(const lcModel& Model, const lcSeatRequest& Request, const lcMatrix44& Transform, bool WithConnected, QJsonObject& Data)
{
	constexpr int MaxIds = 20;
	const std::vector<std::pair<const lcPiece*, uint32_t>> Before = lcConnectionPlacement::GetConnectedPieces(Model, Request.MovingPiece, Request.StartTransform, Request.MovingGroup);
	const std::vector<std::pair<const lcPiece*, uint32_t>> After = lcConnectionPlacement::GetConnectedPieces(Model, Request.MovingPiece, Transform, Request.MovingGroup);
	QJsonArray Disconnected;
	QStringList Ids;

	for (const auto& [Piece, Connector] : Before)
	{
		const lcPiece* const BeforePiece = Piece;

		if (std::any_of(After.begin(), After.end(), [BeforePiece](const std::pair<const lcPiece*, uint32_t>& Mate) { return Mate.first == BeforePiece; }))
			continue;

		Disconnected.append(QJsonObject{ { "piece", lcMcpGetId(Piece) }, { "connector", static_cast<double>(Connector) } });

		if (Ids.size() < MaxIds)
			Ids.append(QString::number(lcMcpGetId(Piece), 'f', 0));
	}

	Data.insert(QLatin1String("disconnected"), Disconnected);

	if (Disconnected.isEmpty())
		return QString();

	const QString Pieces = Ids.join(QLatin1String(", ")) + (Disconnected.size() > Ids.size() ? QString::fromLatin1(" and %1 others").arg(Disconnected.size() - Ids.size()) : QString());

	if (WithConnected)
		return QString::fromLatin1("the piece is not connected to %1 anymore, which stays because it's connected to the target in another way").arg(Pieces);

	return QString::fromLatin1("the piece is not connected to %1 anymore. To move everything that hangs on it too, undo and repeat the call with with_connected").arg(Pieces);
}

static QString lcMcpParseSeatRotation(const QJsonArray& Array, std::optional<lcMatrix33>& Rotation)
{
	lcMcpTransform Transform{ {}, {} };

	if (Array.size() != 9)
		return QLatin1String("rotation must have 9 numbers.");

	for (int Index = 0; Index < 9; Index++)
		Transform.Rotation[Index] = static_cast<float>(Array.at(Index).toDouble());

	const lcMatrix33 Matrix(lcMcpMatrixFromTransform(Transform));
	bool Valid = lcDot(lcCross(Matrix[0], Matrix[1]), Matrix[2]) > 0.0f;

	for (int Row = 0; Row < 3; Row++)
		for (int Column = 0; Column < 3; Column++)
			Valid &= fabsf(lcDot(Matrix[Row], Matrix[Column]) - (Row == Column ? 1.0f : 0.0f)) < 0.001f;

	if (!Valid)
		return QLatin1String("rotation must be a rotation matrix that doesn't scale, skew or mirror the piece.");

	Rotation = Matrix;

	return QString();
}

// Returns how far a point is from a connector, which can be a long bar.
static float lcMcpGetConnectorDistance(const lcPieceConnector& Connector, const lcVector3& Point)
{
	const float Reach = Connector.Connection->GetStudType() == lcStudType::None ? Connector.Connection->GetAxialReach() : 0.0f;
	const lcVector3 Offset = Point - Connector.Position;

	return lcLength(Offset - lcClamp(lcDot(Offset, Connector.Axis), -Reach, Reach) * Connector.Axis);
}

// Returns a warning if a piece isn't connected to the connector next to the point in the arguments, or an empty string.
static QString lcMcpGetNearWarning(const lcSeatRequest& Request, const lcConnectionSeat& Seat, const std::vector<lcPieceConnector>& Moving, const std::vector<lcPieceConnector>& Target)
{
	if (!Request.TargetNear)
		return QString();

	const float SeatDistance = lcMcpGetConnectorDistance(Target[Seat.TargetConnector], *Request.TargetNear);
	const lcPieceConnector* Nearest = nullptr;
	float NearestDistance = FLT_MAX;

	for (const lcPieceConnector& Connector : Target)
	{
		const float Distance = lcMcpGetConnectorDistance(Connector, *Request.TargetNear);

		if (Distance >= NearestDistance)
			continue;

		const bool Fits = std::any_of(Moving.begin(), Moving.end(), [&Request, &Connector](const lcPieceConnector& Other)
		{
			const bool HasType = !Request.Type || lcConnectionPlacement::GetType(*Connector.Connection) == *Request.Type || lcConnectionPlacement::GetType(*Other.Connection) == *Request.Type;

			return HasType && (!Request.MovingConnector || Other.Index == *Request.MovingConnector) && Other.Connection->IsCompatibleWith(*Connector.Connection);
		});

		if (Fits)
		{
			Nearest = &Connector;
			NearestDistance = Distance;
		}
	}

	if (Nearest && NearestDistance < SeatDistance - LC_MCP_ATTACH_NEAR_TOLERANCE)
		return QString::fromLatin1("the piece couldn't be connected to connector %1, which is next to the point in to_connector. It's connected to connector %2, which is %3 units away from the point")
			.arg(QString::number(Nearest->Index), QString::number(Seat.TargetConnector), QString::number(SeatDistance, 'f', 1));

	if (SeatDistance > LC_MCP_ATTACH_NEAR_DISTANCE)
		return QString::fromLatin1("the nearest connector that fits is %1 units away from the point in to_connector").arg(QString::number(SeatDistance, 'f', 1));

	return QString();
}

// Returns the angle in degrees next to the one in the request where the same connectors can be used without an overlap.
static std::optional<int> lcMcpFindFreeAngle(const lcModel& Model, lcSeatRequest Request, const lcConnectionSeat& Seat)
{
	constexpr int Step = 5;
	constexpr qint64 MaxTime = 1000;
	const float Angle = *Request.Angle * LC_RTOD;
	QElapsedTimer Timer;

	Timer.start();
	Request.MovingConnector = Seat.MovingConnector;
	Request.TargetConnector = Seat.TargetConnector;
	Request.MaxSeats = 1;

	for (int Offset = 1; Offset <= 180 / Step; Offset++)
	{
		for (const int Side : { -1, 1 })
		{
			const int FreeAngle = static_cast<int>(remainderf((roundf(Angle / Step) + Side * Offset) * Step, 360.0f));

			if (Timer.elapsed() > MaxTime)
				return std::nullopt;

			Request.Angle = FreeAngle * LC_DTOR;

			const lcSeatResult Result = lcConnectionPlacement::FindSeats(Model, Request);

			if (!Result.Seats.empty() && Result.Seats.front().Overlaps.empty())
				return FreeAngle;
		}
	}

	return std::nullopt;
}

lcMcpToolResult lcMcpCommands::Attach(const QJsonObject& Arguments)
{
	const lcResult<lcModel*> ModelResult = GetModelArgument(Arguments);

	if (!ModelResult)
		return lcMcpToolResult::Error(ModelResult.error());

	const bool MovesPiece = Arguments.contains(QLatin1String("piece"));

	if (MovesPiece == Arguments.contains(QLatin1String("part")))
		return lcMcpToolResult::Error(QLatin1String("Either piece or part is required."));

	if (!MovesPiece && !Arguments.contains(QLatin1String("color")))
		return lcMcpToolResult::Error(QLatin1String("color is required with part."));

	const bool WithConnected = Arguments.value(QLatin1String("with_connected")).toBool();

	if (!MovesPiece && WithConnected)
		return lcMcpToolResult::Error(QLatin1String("with_connected can only be used with piece."));

	if (MovesPiece && (Arguments.contains(QLatin1String("color")) || Arguments.contains(QLatin1String("step"))))
		return lcMcpToolResult::Error(QLatin1String("color and step can only be used with part."));

	lcModel* Model = ModelResult.value();
	const lcResult<lcPiece*> TargetResult = lcMcpGetConnectionPiece(Model, Arguments.value(QLatin1String("to")));

	if (!TargetResult)
		return lcMcpToolResult::Error(QLatin1String("to: ") + TargetResult.error());

	lcSeatRequest Request;
	lcPieceDataRef PieceData;
	QString Name;

	Request.TargetPiece = TargetResult.value();

	if (MovesPiece)
	{
		const lcResult<lcPiece*> PieceResult = lcMcpGetConnectionPiece(Model, Arguments.value(QLatin1String("piece")));

		if (!PieceResult)
			return lcMcpToolResult::Error(QLatin1String("piece: ") + PieceResult.error());

		if (PieceResult.value() == Request.TargetPiece)
			return lcMcpToolResult::Error(QLatin1String("A piece can't be attached to itself."));

		Request.MovingPiece = PieceResult.value();
		Request.PieceData = Request.MovingPiece->mPieceData.Get();
		Request.StartTransform = Request.MovingPiece->mModelWorld;
		Name = Request.MovingPiece->GetID();
	}
	else
	{
		const lcResult<lcPieceDataRef> PartResult = lcMcpGetConnectionPart(Arguments);

		if (!PartResult)
			return lcMcpToolResult::Error(PartResult.error());

		PieceData = PartResult.value();
		Request.PieceData = PieceData.Get();
		Request.StartTransform = lcConnectionPlacement::GetStartTransform(Request.TargetPiece);
		Name = QString::fromLatin1(PieceData->mFileName);

		if (PieceData->IncludesModel(Model))
			return lcMcpToolResult::Error(QString::fromLatin1("'%1' can't be placed in this model because it contains it.").arg(Name));

		// The connectors of a submodel with this number of levels take long.
		const lcResult<void> Levels = lcGetActiveProject()->CheckSubmodelLevels(Model, { PieceData.Get() });

		if (!Levels)
			return lcMcpToolResult::Error(Levels.error() + QLatin1String(" Nothing was changed."));
	}

	Model->WaitForAssets();

	if (WithConnected)
		Request.MovingGroup = lcConnectionPlacement::GetHangingPieces(*Model, Request.MovingPiece, Request.TargetPiece);

	const std::vector<lcPieceConnector> Moving = lcConnectionPlacement::GetConnectors(Request.PieceData);
	const std::vector<lcPieceConnector> Target = lcConnectionPlacement::GetConnectors(*Model, Request.TargetPiece);

	if (Moving.empty() || Target.empty())
		return lcMcpToolResult::Error(lcMcpGetNoConnectorsError(Moving.empty() ? Name : Request.TargetPiece->GetID()));

	// The points are where list_connectors shows the connectors.
	QString Error = lcMcpParseConnector(Arguments, "connector", Moving.size(), MovesPiece ? lcMatrix44Identity() : Request.StartTransform, Request.MovingConnector, Request.MovingNear);

	if (Error.isEmpty())
		Error = lcMcpParseConnector(Arguments, "to_connector", Target.size(), lcMatrix44Identity(), Request.TargetConnector, Request.TargetNear);

	if (!Error.isEmpty())
		return lcMcpToolResult::Error(Error);

	const size_t SeatIndex = static_cast<size_t>(Arguments.value(QLatin1String("seat")).toInt());
	const QJsonValue Angle = Arguments.value(QLatin1String("angle"));

	Request.Type = lcMcpFindConnectorType(Arguments.value(QLatin1String("type")).toString());
	Request.MaxSeats = LC_MCP_ATTACH_MAX_SEATS;

	if (Arguments.contains(QLatin1String("rotation")))
	{
		if (Angle.isDouble())
			return lcMcpToolResult::Error(QLatin1String("angle and rotation can't be used together."));

		Error = lcMcpParseSeatRotation(Arguments.value(QLatin1String("rotation")).toArray(), Request.Rotation);

		if (!Error.isEmpty())
			return lcMcpToolResult::Error(Error);
	}

	if (Angle.isDouble())
		Request.Angle = static_cast<float>(std::fmod(Angle.toDouble(), 360.0) * 3.14159265358979323846 / 180.0);

	const lcSeatResult Result = lcConnectionPlacement::FindSeats(*Model, Request);

	if (Result.Seats.empty())
		return lcMcpToolResult::Error(lcMcpGetNoSeatError(Result, Request, Moving, Target) + QLatin1String(" Nothing was changed."));

	QJsonArray Alternatives;
	QString AlternativesText;

	for (size_t Index = 0; Index < Result.Seats.size(); Index++)
	{
		if (Index == SeatIndex || static_cast<size_t>(Alternatives.size()) >= LC_MCP_ATTACH_ALTERNATIVES)
			continue;

		QJsonObject Object{ { "seat", static_cast<double>(Index) } };

		AlternativesText += QString::fromLatin1("- seat %1: %2\n").arg(QString::number(Index), lcMcpAddSeat(Result.Seats[Index], Moving, Target, Object));
		Alternatives.append(Object);
	}

	if (SeatIndex >= Result.Seats.size())
		return lcMcpToolResult::Error(QString::fromLatin1("There are only %1 seats, the first one has the number 0. Nothing was changed. The first ones:\n%2").arg(QString::number(Result.Seats.size()), AlternativesText));

	const lcConnectionSeat& Seat = Result.Seats[SeatIndex];
	QJsonObject Data;
	const QString SeatText = lcMcpAddSeat(Seat, Moving, Target, Data);

	const bool AllowOverlap = Arguments.value(QLatin1String("allow_overlap")).toBool();

	if (!Seat.Overlaps.empty() && !AllowOverlap)
	{
		if (Request.Angle)
		{
			const std::optional<int> FreeAngle = lcMcpFindFreeAngle(*Model, Request, Seat);

			AlternativesText += FreeAngle ? QString::fromLatin1("The nearest angle without an overlap is %1 degrees.").arg(*FreeAngle) : QLatin1String("There is no angle without an overlap, or it takes too long to find it.");
			AlternativesText += QLatin1Char('\n');
		}

		AlternativesText += QLatin1String("Use allow_overlap to place it anyway.\n");

		return lcMcpToolResult::Error(QString::fromLatin1("The piece would overlap others in all of the %1 places where it fits%2. Nothing was changed. The first ones:\n- seat %3: %4\n%5").arg(QString::number(Result.PlaceCount),
			Result.Complete ? QLatin1String("") : QLatin1String(" that were tried, there are more. Use connector and to_connector to choose the place"), QString::number(SeatIndex), SeatText, AlternativesText));
	}

	const bool DryRun = Arguments.value(QLatin1String("dry_run")).toBool();
	double Id = MovesPiece ? lcMcpGetId(Request.MovingPiece) : 0.0;
	QStringList Warnings;
	QString DisconnectedWarning;

	if (MovesPiece)
	{
		QJsonArray MovedPieces{ Id };

		for (const lcPiece* Piece : Request.MovingGroup)
			MovedPieces.append(lcMcpGetId(Piece));

		DisconnectedWarning = lcMcpAddDisconnected(*Model, Request, Seat.Transform, WithConnected, Data);
		Data.insert(QLatin1String("moved"), MovedPieces);
	}

	if (!DryRun)
	{
		QJsonArray Ops;

		if (MovesPiece)
		{
			const QJsonArray Pieces{ Id };

			Ops.append(QJsonObject{ { "op", "rotate" }, { "pieces", Pieces }, { "rotation", Data.value(QLatin1String("rotation")) } });
			Ops.append(QJsonObject{ { "op", "move" }, { "pieces", Pieces }, { "position", Data.value(QLatin1String("position")) } });
			lcMcpAddGroupOps(Request, Seat.Transform, Ops);
		}
		else
		{
			QJsonObject Op{ { "op", "add" }, { "part", Name }, { "color", Arguments.value(QLatin1String("color")) }, { "rotation", Data.value(QLatin1String("rotation")) }, { "position", Data.value(QLatin1String("position")) } };

			if (Arguments.contains(QLatin1String("step")))
				Op.insert(QLatin1String("step"), Arguments.value(QLatin1String("step")));

			Ops.append(Op);
		}

		const lcResult<std::vector<lcPiece*>> Pieces = ApplyOps(Model, Ops, QCoreApplication::translate("lcMcpCommands", "Attach"), nullptr, Warnings);

		if (!Pieces)
			return lcMcpToolResult::Error(Pieces.error());

		if (!MovesPiece)
			Id = lcMcpGetId(Pieces.value().front());
	}

	if (!DisconnectedWarning.isEmpty())
		Warnings.append(DisconnectedWarning);

	const lcConnectorType MovingType = lcConnectionPlacement::GetType(*Moving[Seat.MovingConnector].Connection);
	const lcConnectorType TargetType = lcConnectionPlacement::GetType(*Target[Seat.TargetConnector].Connection);

	if (MovingType == lcConnectorType::ClickFingers || TargetType == lcConnectorType::ClickFingers)
		Warnings.append(QLatin1String("this is a click hinge. The angles where it clicks are not in the data, most of them are 22.5 degrees apart. Use the angle argument, or turn it with edit_model, to choose one of them"));

	if (!Seat.Overlaps.empty())
		Warnings.append(QLatin1String("the piece overlaps other ones, see overlaps"));

	const QString NearWarning = lcMcpGetNearWarning(Request, Seat, Moving, Target);

	if (!NearWarning.isEmpty())
		Warnings.append(NearWarning);

	if (!Result.Complete)
		Warnings.append(QLatin1String("there are too many ways to connect these pieces, not all of them were tried. Use connector and to_connector to choose one"));

	Data.insert(QLatin1String("model"), Model->GetFileName());
	Data.insert(QLatin1String("changed"), !DryRun);
	Data.insert(QLatin1String("seat"), static_cast<double>(SeatIndex));
	Data.insert(QLatin1String("seat_count"), static_cast<double>(Result.Seats.size()));
	Data.insert(QLatin1String("alternatives"), Alternatives);

	if (MovesPiece || !DryRun)
		Data.insert(QLatin1String("id"), Id);

	QString Text;

	if (DryRun)
		Text = QString::fromLatin1("%1 can be attached, nothing was changed: %2.\n").arg(Name, SeatText);
	else
		Text = QString::fromLatin1("%1 piece %2 (%3): %4.\n").arg(MovesPiece ? QLatin1String("Moved") : QLatin1String("Added"), QString::number(Id, 'f', 0), Name, SeatText);

	if (!Request.MovingGroup.empty())
		Text += QString::fromLatin1("%1 other pieces that hang on it %2 with it.\n").arg(QString::number(Request.MovingGroup.size()), DryRun ? QLatin1String("would move") : QLatin1String("moved"));

	if (!AlternativesText.isEmpty())
		Text += QString::fromLatin1("Other seats, %1 of %2. To use one of them instead, undo and repeat the call with its number as seat:\n%3").arg(QString::number(Alternatives.size()), QString::number(Result.Seats.size() - 1), AlternativesText);

	lcMcpAddWarnings(Warnings, Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}
