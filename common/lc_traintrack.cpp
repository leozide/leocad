#include "lc_global.h"
#include "lc_traintrack.h"
#include "lc_library.h"
#include "lc_piecedata.h"
#include "piece.h"
#include "lc_model.h"
#include "lc_application.h"

// todo:
// review UpdateTrainTrackConnections call frequency and cache invalidation
// hide some of the 12v tracks to avoid bloat
// auto replace cross when going over a straight section
// set focus connection after adding

std::map<size_t, lcPieceData*> lcTrainTrackInfo::mSleepers;

void lcTrainTrackInfo::Initialize(lcPiecesLibrary* Library)
{
	QFile ConfigFile(QLatin1String(":/resources/traintrack.json"));

	if (!ConfigFile.open(QIODevice::ReadOnly))
		return;

	QJsonParseError Error;
	QJsonDocument Document = QJsonDocument::fromJson(ConfigFile.readAll(), &Error);

	if (Error.error != QJsonParseError::NoError)
	{
		qDebug() << Error.errorString();
	}

	QJsonObject Root = Document.object();

	if (Root["Version"].toInt() != 1)
		return;

	QJsonArray JsonPieces = Root["Pieces"].toArray();

	for (QJsonArray::const_iterator PiecesIt = JsonPieces.constBegin(); PiecesIt != JsonPieces.constEnd(); ++PiecesIt)
	{
		QJsonObject JsonPiece = PiecesIt->toObject();

		QJsonArray JsonConnections = JsonPiece["Connections"].toArray();
		std::vector<lcTrainTrackConnection> Connections;

		for (QJsonArray::const_iterator ConnectionIt = JsonConnections.constBegin(); ConnectionIt != JsonConnections.constEnd(); ++ConnectionIt)
		{
			QJsonObject JsonConnection = ConnectionIt->toObject();

			QJsonArray JsonPosition = JsonConnection["Position"].toArray();
			lcVector3 Position(JsonPosition[0].toDouble(), JsonPosition[1].toDouble(), JsonPosition[2].toDouble());

			float Rotation = JsonConnection["Rotation"].toDouble() * LC_DTOR;
			QString ConnectionGroup = JsonConnection["Type"].toString();
			lcTrainTrackConnectionSleeper ConnectionSleeper = lcTrainTrackConnectionSleeper::None;

			if (ConnectionGroup.startsWith('+'))
			{
				ConnectionSleeper = lcTrainTrackConnectionSleeper::NeedsSleeper;
				ConnectionGroup = ConnectionGroup.mid(1);
			}
			else if (ConnectionGroup.startsWith('-'))
			{
				ConnectionSleeper = lcTrainTrackConnectionSleeper::HasSleeper;
				ConnectionGroup = ConnectionGroup.mid(1);
			}

			Connections.emplace_back(lcTrainTrackConnection{ lcMatrix44(lcMatrix33RotationZ(Rotation), Position), { qHash(ConnectionGroup), ConnectionSleeper } });
		}

		int Color = JsonPiece["Color"].toInt(16);
		QJsonArray JsonIDs = JsonPiece["IDs"].toArray();

		for (QJsonArray::const_iterator IDIt = JsonIDs.constBegin(); IDIt != JsonIDs.constEnd(); ++IDIt)
		{
			lcPieceData* PieceData = Library->FindPieceData(IDIt->toString().toLatin1(), nullptr);

			if (PieceData)
				PieceData->SetTrainTrackInfo(new lcTrainTrackInfo(Connections, Color, true));
		}

		JsonIDs = JsonPiece["HiddenIDs"].toArray();

		for (QJsonArray::const_iterator IDIt = JsonIDs.constBegin(); IDIt != JsonIDs.constEnd(); ++IDIt)
		{
			lcPieceData* PieceData = Library->FindPieceData(IDIt->toString().toLatin1(), nullptr);

			if (PieceData)
				PieceData->SetTrainTrackInfo(new lcTrainTrackInfo(Connections, Color, false));
		}
	}

	QJsonObject JsonSleepers = Root["Sleepers"].toObject();

	mSleepers.clear();

	for (QJsonObject::const_iterator SleepersIt = JsonSleepers.constBegin(); SleepersIt != JsonSleepers.constEnd(); ++SleepersIt)
	{
		size_t Group = qHash(SleepersIt.key());
		QString PartId = SleepersIt->toString();

		lcPieceData* SleeperPieceData = Library->FindPieceData(PartId.toLatin1(), nullptr);

		if (SleeperPieceData)
			mSleepers[Group] = SleeperPieceData;
	}
}

int lcTrainTrackInfo::GetPieceConnectionIndex(const lcPiece* Piece1, int ConnectionIndex1, const lcPiece* Piece2)
{
	const lcTrainTrackInfo* TrainTrackInfo1 = Piece1->mPieceData->GetTrainTrackInfo();
	const lcTrainTrackInfo* TrainTrackInfo2 = Piece2->mPieceData->GetTrainTrackInfo();

	const std::vector<lcTrainTrackConnection>& Connections2 = TrainTrackInfo2->GetConnections();
	lcMatrix44 Transform1 = lcMul(TrainTrackInfo1->GetConnections()[ConnectionIndex1].Transform, Piece1->mModelWorld);

	for (int ConnectionIndex2 = 0; ConnectionIndex2 < static_cast<int>(Connections2.size()); ConnectionIndex2++)
	{
		const lcTrainTrackConnection& Connection2 = Connections2[ConnectionIndex2];

		if (!AreConnectionsCompatible(TrainTrackInfo1->GetConnections()[ConnectionIndex1].Type, Connection2.Type, false))
			continue;

		const lcMatrix44 Transform2 = lcMul(Connection2.Transform, Piece2->mModelWorld);

		if (lcLengthSquared(Transform1.GetTranslation() - Transform2.GetTranslation()) > 0.1f)
			continue;

		float Dot = lcDot3(Transform1[0], Transform2[0]);
		float UpDot = lcDot3(Transform1[2], Transform2[2]);

		if (Dot < -0.99f && Dot > -1.01f && UpDot > 0.99f && UpDot < 1.01f)
			return ConnectionIndex2;
	}

	return -1;
}

std::optional<float> lcTrainTrackInfo::GetSnapDistanceSquared(const lcTrainTrackConnection& Connection, const lcMatrix44& Transform, const lcTrainTrackConnection& MovingConnection, const lcMatrix44& MovingTransform, const lcTrainTrackSnapContext& Context)
{
	constexpr float MinimumUpAlignment = 0.99f;
	constexpr float MaximumPlaneDistance = 0.1f;
	constexpr float EdgeOnThreshold = 0.05f;
	constexpr float MaximumEdgeOnDepthDistance = 20.0f;

	if (Context.LogicalViewportSize.x <= 0.0f || Context.LogicalViewportSize.y <= 0.0f || !AreConnectionsCompatible(Connection.Type, MovingConnection.Type, true))
		return std::nullopt;

	const lcMatrix44 ConnectionWorld = lcMul(Connection.Transform, Transform);
	const lcVector3 Position = ConnectionWorld.GetTranslation();
	const lcVector3 Up = lcNormalize(lcVector3(ConnectionWorld[2]));
	const lcVector4 Clip = lcMul4(lcVector4(Position, 1.0f), Context.ModelToClip);

	if (Clip.w <= LC_EPSILON || fabsf(Clip.z) > Clip.w)
		return std::nullopt;

	const lcMatrix44 MovingConnectionWorld = lcMul(MovingConnection.Transform, MovingTransform);
	const lcVector3 MovingPosition = MovingConnectionWorld.GetTranslation();
	const lcVector3 MovingUp = lcNormalize(lcVector3(MovingConnectionWorld[2]));
	const lcVector3 Difference = Position - MovingPosition;

	// Screen overlap must not join different track planes or heights.
	if (lcDot(Up, MovingUp) < MinimumUpAlignment || fabsf(lcDot(Difference, Up)) > MaximumPlaneDistance || fabsf(lcDot(Difference, MovingUp)) > MaximumPlaneDistance)
		return std::nullopt;

	// Edge-on views cannot resolve depth along the track plane.
	const lcVector3 ViewDirection = lcNormalize(Context.Direction);

	if (fabsf(lcDot(Up, ViewDirection)) < EdgeOnThreshold && fabsf(lcDot(Difference, ViewDirection)) > MaximumEdgeOnDepthDistance)
		return std::nullopt;

	const lcVector4 MovingClip = lcMul4(lcVector4(MovingPosition, 1.0f), Context.ModelToClip);

	if (MovingClip.w <= LC_EPSILON || fabsf(MovingClip.z) > MovingClip.w)
		return std::nullopt;

	const float DistanceX = (Clip.x / Clip.w - MovingClip.x / MovingClip.w) * Context.LogicalViewportSize.x * 0.5f;
	const float DistanceY = (Clip.y / Clip.w - MovingClip.y / MovingClip.w) * Context.LogicalViewportSize.y * 0.5f;
	const float DistanceSquared = DistanceX * DistanceX + DistanceY * DistanceY;

	if (!std::isfinite(DistanceSquared))
		return std::nullopt;

	return DistanceSquared;
}

std::vector<lcPlacementPieceInfo> lcTrainTrackInfo::GetInsertPieceInfo(lcPiece* CurrentPiece, lcPieceData* PieceData, int ColorIndex, quint32 PreferredSection, bool AllowNewPieces, std::optional<lcVector3> ClosestPoint)
{
	std::vector<lcPlacementPieceInfo> Pieces;
	const lcTrainTrackInfo* CurrentTrackInfo = CurrentPiece->mPieceData->GetTrainTrackInfo();

	if (!CurrentTrackInfo || CurrentTrackInfo->GetConnections().empty())
		return Pieces;

	quint32 ConnectionIndex = 0;

	if (ClosestPoint)
	{
		lcMatrix44 InverseMatrix = lcMatrix44AffineInverse(CurrentPiece->mModelWorld);
		lcVector3 LocalClosestPoint = lcMul31(ClosestPoint.value(), InverseMatrix);
		float BestDistance = FLT_MAX;

		for (quint32 CheckIndex = 0; CheckIndex < CurrentTrackInfo->GetConnections().size(); CheckIndex++)
		{
			if (CurrentPiece->IsTrainTrackConnected(CheckIndex))
				continue;

			if (!PieceData->GetTrainTrackInfo()->CanConnectTo(CurrentTrackInfo->GetConnections()[CheckIndex].Type, AllowNewPieces))
				continue;

			float Distance = (CurrentTrackInfo->GetConnections()[CheckIndex].Transform.GetTranslation() - LocalClosestPoint).LengthSquared();

			if (Distance < BestDistance)
			{
				ConnectionIndex = CheckIndex;
				BestDistance = Distance;
			}
		}

		if (BestDistance == FLT_MAX)
			return Pieces;
	}
	else
	{
		if (PreferredSection != LC_PIECE_SECTION_INVALID && PreferredSection >= LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST)
			ConnectionIndex = PreferredSection - LC_PIECE_SECTION_TRAIN_TRACK_CONNECTION_FIRST;

		quint32 CheckIndex;

		for (CheckIndex = 0; CheckIndex < CurrentTrackInfo->GetConnections().size(); CheckIndex++)
			if (!CurrentPiece->IsTrainTrackConnected((ConnectionIndex + CheckIndex) % CurrentTrackInfo->GetConnections().size()))
				break;

		if (CheckIndex == CurrentTrackInfo->GetConnections().size())
			return Pieces;

		ConnectionIndex = (ConnectionIndex + CheckIndex) % CurrentTrackInfo->GetConnections().size();
	}

	const lcTrainTrackConnectionType& CurrentConnectionType = CurrentTrackInfo->GetConnections()[ConnectionIndex].Type;
	const std::vector<lcTrainTrackConnection>& NewConnections = PieceData->GetTrainTrackInfo()->GetConnections();
	quint32 NewConnectionIndex;

	for (NewConnectionIndex = 0; NewConnectionIndex < NewConnections.size(); NewConnectionIndex++)
		if (AreConnectionsCompatible(CurrentConnectionType, NewConnections[NewConnectionIndex].Type, AllowNewPieces))
			break;

	if (NewConnectionIndex == NewConnections.size())
		return Pieces;

	return GetConnectionPieceInfo(CurrentPiece, ConnectionIndex, PieceData, NewConnectionIndex, ColorIndex);
}

std::vector<lcPlacementPieceInfo> lcTrainTrackInfo::GetConnectionPieceInfo(lcPiece* CurrentPiece, quint32 ConnectionIndex, lcPieceData* PieceData, quint32 NewConnectionIndex, int ColorIndex)
{
	std::vector<lcPlacementPieceInfo> Pieces;
	const lcTrainTrackInfo* CurrentTrackInfo = CurrentPiece->mPieceData->GetTrainTrackInfo();
	const lcTrainTrackInfo* TrackInfo = PieceData->GetTrainTrackInfo();

	if (!CurrentTrackInfo || !TrackInfo || ConnectionIndex >= CurrentTrackInfo->GetConnections().size() || NewConnectionIndex >= TrackInfo->GetConnections().size())
		return Pieces;

	const lcTrainTrackConnectionType& CurrentConnectionType = CurrentTrackInfo->GetConnections()[ConnectionIndex].Type;
	const std::vector<lcTrainTrackConnection>& NewConnections = TrackInfo->GetConnections();

	if (!AreConnectionsCompatible(CurrentConnectionType, NewConnections[NewConnectionIndex].Type, true))
		return Pieces;

	if (CurrentConnectionType.Sleeper == lcTrainTrackConnectionSleeper::NeedsSleeper && NewConnections[NewConnectionIndex].Type.Sleeper == lcTrainTrackConnectionSleeper::NeedsSleeper)
	{
		std::map<size_t, lcPieceData*>::const_iterator SleeperIt = mSleepers.find(CurrentConnectionType.Group);

		if (SleeperIt == mSleepers.end())
			return Pieces;

		lcPieceData* SleeperPieceData = SleeperIt->second;

		if (!SleeperPieceData)
			return Pieces;

		std::optional<lcMatrix44> SleeperTransform = GetConnectionTransform(CurrentPiece->mPieceData.Get(), CurrentPiece->mModelWorld, ConnectionIndex, SleeperPieceData, 0);

		if (!SleeperTransform)
			return Pieces;

		std::optional<lcMatrix44> Transform = GetConnectionTransform(SleeperPieceData, SleeperTransform.value(), 1, PieceData, NewConnectionIndex);

		if (Transform)
		{
			Pieces.emplace_back(lcPlacementPieceInfo{ SleeperPieceData, SleeperTransform.value(), lcGetColorIndex(SleeperPieceData->GetTrainTrackInfo()->GetColorCode()) });
			Pieces.emplace_back(lcPlacementPieceInfo{ PieceData, Transform.value(), ColorIndex });
		}
	}
	else
	{
		std::optional<lcMatrix44> Transform = GetConnectionTransform(CurrentPiece->mPieceData.Get(), CurrentPiece->mModelWorld, ConnectionIndex, PieceData, NewConnectionIndex);

		if (Transform)
			Pieces.emplace_back(lcPlacementPieceInfo{ PieceData, Transform.value(), ColorIndex });
	}

	return Pieces;
}

std::optional<lcMatrix44> lcTrainTrackInfo::GetConnectionTransform(lcPieceData* CurrentPieceData, const lcMatrix44& CurrentTransform, quint32 CurrentConnectionIndex, lcPieceData* PieceData, quint32 NewConnectionIndex)
{
	if (!CurrentPieceData || !PieceData)
		return std::nullopt;

	const lcTrainTrackInfo* CurrentTrackInfo = CurrentPieceData->GetTrainTrackInfo();

	if (!CurrentTrackInfo || CurrentTrackInfo->GetConnections().empty())
		return std::nullopt;

	if (CurrentConnectionIndex >= CurrentTrackInfo->GetConnections().size())
		return std::nullopt;

	lcTrainTrackInfo* NewTrackInfo = PieceData->GetTrainTrackInfo();

	if (!NewTrackInfo || NewConnectionIndex >= NewTrackInfo->mConnections.size())
		return std::nullopt;

	lcMatrix44 Transform;

//	if (TrainTrackType != lcTrainTrackType::Left)
//		Transform = NewTrackInfo->mConnections[NewConnectionIndex].Transform;
//	else
//	{
		Transform = lcMatrix44AffineInverse(NewTrackInfo->mConnections[NewConnectionIndex].Transform);
		Transform = lcMul(Transform, lcMatrix44RotationZ(LC_PI));
//	}

	Transform = lcMul(Transform, CurrentTrackInfo->GetConnections()[CurrentConnectionIndex].Transform);
	Transform = lcMul(Transform, CurrentTransform);

	return Transform;
}

std::optional<lcMatrix44> lcTrainTrackInfo::CalculateTransformToConnection(const lcMatrix44& ConnectionTransform, lcPieceData* PieceData, quint32 ConnectionIndex)
{
	lcTrainTrackInfo* TrackInfo = PieceData->GetTrainTrackInfo();

	if (!TrackInfo || ConnectionIndex >= TrackInfo->mConnections.size())
		return std::nullopt;

	lcMatrix44 Transform;

//	if (TrainTrackType != lcTrainTrackType::Left)
//		Transform = NewTrackInfo->mConnections[NewConnectionIndex].Transform;
//	else
//	{
		Transform = lcMatrix44AffineInverse(TrackInfo->mConnections[ConnectionIndex].Transform);
//		Transform = lcMul(Transform, lcMatrix44RotationZ(LC_PI));
//	}

	Transform = lcMul(Transform, ConnectionTransform);

//	Transform = lcMul(Transform, CurrentTrackInfo->GetConnections()[CurrentConnectionIndex].Transform);
//	Transform = lcMul(Transform, CurrentPiece->mModelWorld);

	return Transform;
}
