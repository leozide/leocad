#include "lc_global.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_colors.h"
#include "lc_model.h"
#include "lc_piecedata.h"
#include "piece.h"
#include "project.h"

// Converts the ops of edit_model to edits, without changing the model. Each function returns an error, or an empty string.
class lcMcpEditParser
{
public:
	explicit lcMcpEditParser(const lcModel* Model)
		: mModel(Model), mLookup(Model)
	{
		const quint64 LastStep = lcMax(mModel->GetLastStep(), mModel->GetCurrentStep());

		mMaxStep = static_cast<lcStep>(std::min<quint64>(LastStep + LC_MCP_MAX_NEW_STEPS, LC_STEP_MAX - 1));
	}

	QString AddOp(const QJsonObject& Op)
	{
		const QString Name = Op.value(QLatin1String("op")).toString();
		const QString ArgumentError = CheckArguments(Name, Op);

		if (!ArgumentError.isEmpty())
			return ArgumentError;

		if (Name == QLatin1String("add"))
			return AddPiece(Op);

		const lcResult<std::vector<lcPiece*>> Pieces = mLookup.FindPieces(Op.value(QLatin1String("pieces")).toArray());

		if (!Pieces)
			return Pieces.error();

		if (Pieces.value().empty())
			return QLatin1String("pieces must have at least one id");

		lcPieceEdit Edit;
		Edit.Pieces = Pieces.value();

		if (Name == QLatin1String("move"))
			return MovePieces(Op, Edit);

		if (Name == QLatin1String("rotate"))
			return RotatePieces(Op, Edit);

		if (Name == QLatin1String("mirror"))
			return MirrorPieces(Op, Edit);

		if (Name == QLatin1String("set"))
			return SetPieces(Op, Edit);

		if (Name == QLatin1String("remove"))
		{
			mLookup.SetRemoved(Edit.Pieces);
			Edit.Type = lcPieceEditType::Remove;
		}
		else if (Name == QLatin1String("group"))
		{
			const QString Error = ParseGroupName(Op, "name", Edit);

			if (!Error.isEmpty())
				return Error;

			Edit.Type = lcPieceEditType::Group;
		}
		else
			Edit.Type = lcPieceEditType::Ungroup;

		mEdits.push_back(Edit);

		return QString();
	}

	const std::vector<lcPieceEdit>& GetEdits() const
	{
		return mEdits;
	}

	QStringList GetWarnings() const
	{
		return mUnknownModels.isEmpty() ? mWarnings : mWarnings + QStringList(lcMcpMakeUnknownModelsWarning(mUnknownModels));
	}

protected:
	static QString CheckArguments(const QString& Name, const QJsonObject& Op)
	{
		static const std::map<QString, std::pair<QStringList, QStringList>> Arguments = // Required and optional arguments.
		{
			{ "add", { { "part", "color", "position" }, { "rotation", "step", "group" } } },
			{ "move", { { "pieces" }, { "by", "position" } } },
			{ "rotate", { { "pieces" }, { "rotation", "axis", "angle", "center" } } },
			{ "mirror", { { "pieces", "axis" }, { "center", "copy" } } },
			{ "set", { { "pieces" }, { "color", "step", "part" } } },
			{ "remove", { { "pieces" }, {} } },
			{ "group", { { "pieces" }, { "name" } } },
			{ "ungroup", { { "pieces" }, {} } }
		};

		const auto& [Required, Optional] = Arguments.at(Name);

		for (const QString& Argument : Required)
			if (!Op.contains(Argument))
				return QString::fromLatin1("%1 is required").arg(Argument);

		for (const QString& Argument : Op.keys())
			if (Argument != QLatin1String("op") && !Required.contains(Argument) && !Optional.contains(Argument))
				return QString::fromLatin1("%1 can't be used here, expected: %2").arg(Argument, (Required + Optional).join(QLatin1String(", ")));

		return QString();
	}

	static QString ParseVector(const QJsonObject& Op, const char* Argument, lcVector3& Vector)
	{
		const QJsonArray Array = Op.value(QLatin1String(Argument)).toArray();
		lcMcpTransform Transform{ {}, { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f } };

		if (Array.size() != 3)
			return QString::fromLatin1("%1 must have 3 numbers").arg(QLatin1String(Argument));

		for (int Index = 0; Index < 3; Index++)
		{
			const double Value = Array.at(Index).toDouble();

			if (!(fabs(Value) <= LC_MCP_MAX_POSITION))
				return QString::fromLatin1("%1 is out of range, the limit is %2").arg(QLatin1String(Argument), QString::number(LC_MCP_MAX_POSITION, 'f', 0));

			Transform.Position[Index] = static_cast<float>(Value);
		}

		Vector = lcMcpMatrixFromTransform(Transform).GetTranslation();

		return QString();
	}

	static lcMatrix33 MakeRotation(const std::array<float, 9>& Values)
	{
		lcMatrix33 Rotation(lcMcpMatrixFromTransform(lcMcpTransform{ { 0.0f, 0.0f, 0.0f }, Values }));

		Rotation.SnapToAxisAligned();

		return Rotation;
	}

	static QString ParseAxis(const QJsonObject& Op, std::array<double, 3>& Axis)
	{
		const QJsonArray Array = Op.value(QLatin1String("axis")).toArray();

		if (Array.size() != 3)
			return QLatin1String("axis must have 3 numbers");

		for (int Index = 0; Index < 3; Index++)
			Axis[Index] = Array.at(Index).toDouble();

		const double Length = std::sqrt(Axis[0] * Axis[0] + Axis[1] * Axis[1] + Axis[2] * Axis[2]);

		if (!(Length > 0.000001) || !std::isfinite(Length))
			return QLatin1String("axis must not be zero");

		for (double& Value : Axis)
			Value /= Length;

		return QString();
	}

	QString ParseRotation(const QJsonObject& Op, lcMatrix33& Rotation)
	{
		const QJsonArray Array = Op.value(QLatin1String("rotation")).toArray();
		std::array<float, 9> Values;

		if (Array.size() != 9)
			return QLatin1String("rotation must have 9 numbers");

		for (int Index = 0; Index < 9; Index++)
		{
			const double Value = Array.at(Index).toDouble();

			if (!(fabs(Value) <= LC_MCP_MAX_SCALE))
				return QLatin1String("rotation is out of range");

			Values[Index] = static_cast<float>(Value);
		}

		Rotation = MakeRotation(Values);

		if (lcMcpIsSingular(Rotation))
			return QLatin1String("rotation is not a valid orientation, the matrix is singular");

		bool Scaled = lcDot(lcCross(Rotation[0], Rotation[1]), Rotation[2]) < 0.0f;

		for (int Row = 0; Row < 3; Row++)
			for (int Column = 0; Column < 3; Column++)
				Scaled |= fabsf(lcDot(Rotation[Row], Rotation[Column]) - (Row == Column ? 1.0f : 0.0f)) > 0.01f;

		if (Scaled)
			AddWarning(QLatin1String("a rotation is not a pure rotation, it scales, skews or mirrors the piece"));

		return QString();
	}

	QString ParsePart(const QJsonObject& Op, lcPieceEdit& Edit)
	{
		const QString Name = Op.value(QLatin1String("part")).toString().trimmed();

		Edit.PieceData = lcPieceDataRef(lcMcpFindPieceData(Name, mModel->GetProject()));

		// The models of a design can be created in any order. A wrong name of a part is a mistake instead.
		if (!Edit.PieceData && (Name.endsWith(QLatin1String(".ldr"), Qt::CaseInsensitive) || Name.endsWith(QLatin1String(".mpd"), Qt::CaseInsensitive)))
		{
			const QString Error = lcMcpCheckReference(Name);

			if (!Error.isEmpty())
				return Error;

			Edit.PieceData = mModel->GetProject()->CreateModelPlaceholder(Name);

			if (Edit.PieceData && !mUnknownModels.contains(Name, Qt::CaseInsensitive))
				mUnknownModels.append(Name);
		}

		if (!Edit.PieceData)
			return QString::fromLatin1("unknown part '%1', use search_parts to find a part").arg(Name);

		if (Edit.PieceData->IncludesModel(mModel))
			return QString::fromLatin1("'%1' can't be placed in this model because it contains it").arg(Name);

		if (!Edit.PieceData->IsLibraryPiece())
		{
			// None of the ops changes this.
			if (!mMaxSubmodelLevels)
				mMaxSubmodelLevels = mModel->GetProject()->GetMaxSubmodelLevels(mModel);

			const lcResult<void> LevelsResult = Project::CheckSubmodelLevels(Edit.PieceData.Get(), mMaxSubmodelLevels.value());

			if (!LevelsResult)
				return LevelsResult.error();
		}

		Edit.PieceId = QString::fromLatin1(Edit.PieceData->mFileName);

		return QString();
	}

	static QString ParseColor(const QJsonObject& Op, lcPieceEdit& Edit)
	{
		const lcResult<int> ColorIndex = lcMcpParseColor(Op.value(QLatin1String("color")));

		if (!ColorIndex)
			return ColorIndex.error();

		Edit.ColorCode = lcGetColorCode(ColorIndex.value());

		// Save direct colors in the form that other LDraw programs understand.
		if (lcIsDirectColor(Edit.ColorCode))
			Edit.ColorCode = LC_COLOR_LDRAW_DIRECT | (Edit.ColorCode & 0x00ffffff);

		return QString();
	}

	static QString ParseGroupName(const QJsonObject& Op, const char* Argument, lcPieceEdit& Edit)
	{
		const QJsonValue Name = Op.value(QLatin1String(Argument));

		if (Name.isUndefined())
			return QString();

		Edit.GroupName = Name.toString().trimmed();

		if (Edit.GroupName.isEmpty() || lcMcpHasControlCharacters(Edit.GroupName))
			return QString::fromLatin1("%1 is not a valid group name").arg(QLatin1String(Argument));

		return QString();
	}

	// Follows the position of the pieces through all ops, because each one starts where the previous ones left the piece.
	QString TrackPositions(const lcPieceEdit& Edit)
	{
		for (const lcPiece* Piece : Edit.Pieces)
		{
			const auto Existing = mPositions.find(Piece);
			lcVector3 Position = Existing != mPositions.end() ? Existing->second : Piece->mModelWorld.GetTranslation();

			if (Edit.Type == lcPieceEditType::SetPosition)
				Position = Edit.Position;
			else if (Edit.Type == lcPieceEditType::Move)
				Position = Position + Edit.Position;
			else if (Edit.Type == lcPieceEditType::Mirror)
				Position = lcMul31(Position, lcPartMirrorCache::GetPlaneMatrix(Edit.Normal, Edit.Position));
			else
				Position = lcMul(Position - Edit.Position, Edit.Rotation) + Edit.Position;

			if (!(fabsf(Position.x) <= LC_MCP_MAX_POSITION && fabsf(Position.y) <= LC_MCP_MAX_POSITION && fabsf(Position.z) <= LC_MCP_MAX_POSITION))
				return QString::fromLatin1("piece %1 would be out of range, the limit of a position is %2").arg(QString::number(static_cast<uint32_t>(Piece->GetId())), QString::number(LC_MCP_MAX_POSITION, 'f', 0));

			// The ids of copies are not known yet, so no later op can move them.
			if (!Edit.Copy)
				mPositions[Piece] = Position;
		}

		return QString();
	}

	QString ParseStep(const QJsonObject& Op, lcPieceEdit& Edit)
	{
		Edit.Step = static_cast<lcStep>(Op.value(QLatin1String("step")).toDouble(mModel->GetCurrentStep()));

		if (Edit.Step > mMaxStep)
			return QString::fromLatin1("step %1 is too far after the last step of the model, use at most %2").arg(QString::number(Edit.Step), QString::number(mMaxStep));

		if (Edit.Step > mModel->GetCurrentStep())
			AddWarning(QString::fromLatin1("pieces in a step after the current one (%1) are not visible until set_step shows it").arg(mModel->GetCurrentStep()));

		return QString();
	}

	QString AddPiece(const QJsonObject& Op)
	{
		lcPieceEdit Edit;
		QString Error = ParsePart(Op, Edit);

		if (Error.isEmpty())
			Error = ParseColor(Op, Edit);

		if (Error.isEmpty())
			Error = ParseVector(Op, "position", Edit.Position);

		if (Error.isEmpty() && Op.contains(QLatin1String("rotation")))
			Error = ParseRotation(Op, Edit.Rotation);

		if (Error.isEmpty())
			Error = ParseGroupName(Op, "group", Edit);

		if (Error.isEmpty())
			Error = ParseStep(Op, Edit);

		if (!Error.isEmpty())
			return Error;

		Edit.Type = lcPieceEditType::Add;
		mEdits.push_back(Edit);

		return QString();
	}

	QString MovePieces(const QJsonObject& Op, lcPieceEdit& Edit)
	{
		const bool Absolute = Op.contains(QLatin1String("position"));

		if (Absolute == Op.contains(QLatin1String("by")))
			return QLatin1String("either by or position is required");

		if (Absolute && Edit.Pieces.size() != 1)
			return QLatin1String("position only works with a single piece, use by to move several pieces");

		QString Error = ParseVector(Op, Absolute ? "position" : "by", Edit.Position);

		if (!Error.isEmpty())
			return Error;

		Edit.Type = Absolute ? lcPieceEditType::SetPosition : lcPieceEditType::Move;
		Error = TrackPositions(Edit);

		if (!Error.isEmpty())
			return Error;

		mEdits.push_back(Edit);

		return QString();
	}

	QString RotatePieces(const QJsonObject& Op, lcPieceEdit& Edit)
	{
		const bool Absolute = Op.contains(QLatin1String("rotation"));

		if (Absolute == Op.contains(QLatin1String("axis")))
			return QLatin1String("either rotation, or axis and angle, is required");

		if (Absolute)
		{
			if (Op.contains(QLatin1String("angle")) || Op.contains(QLatin1String("center")))
				return QLatin1String("angle and center can only be used with axis");

			const QString Error = ParseRotation(Op, Edit.Rotation);

			if (!Error.isEmpty())
				return Error;

			Edit.Type = lcPieceEditType::SetRotation;
			mEdits.push_back(Edit);

			return QString();
		}

		if (!Op.contains(QLatin1String("angle")))
			return QLatin1String("angle is required with axis");

		std::array<double, 3> Axis;
		const QString AxisError = ParseAxis(Op, Axis);

		if (!AxisError.isEmpty())
			return AxisError;

		const double Angle = Op.value(QLatin1String("angle")).toDouble();

		if (!(fabs(Angle) <= 360000.0))
			return QLatin1String("angle is out of range");

		const double x = Axis[0];
		const double y = Axis[1];
		const double z = Axis[2];
		const double Radians = std::fmod(Angle, 360.0) * 3.14159265358979323846 / 180.0;
		const double c = std::cos(Radians);
		const double s = std::sin(Radians);
		const double t = 1.0 - c;

		const double Matrix[9] =
		{
			t * x * x + c, t * x * y - s * z, t * x * z + s * y,
			t * x * y + s * z, t * y * y + c, t * y * z - s * x,
			t * x * z - s * y, t * y * z + s * x, t * z * z + c
		};

		std::array<float, 9> Values;

		for (int Index = 0; Index < 9; Index++)
			Values[Index] = static_cast<float>(Matrix[Index]);

		Edit.Type = lcPieceEditType::Rotate;
		Edit.Rotation = MakeRotation(Values);
		Edit.RotateInPlace = !Op.contains(QLatin1String("center"));

		if (!Edit.RotateInPlace)
		{
			QString Error = ParseVector(Op, "center", Edit.Position);

			if (Error.isEmpty())
				Error = TrackPositions(Edit);

			if (!Error.isEmpty())
				return Error;
		}

		mEdits.push_back(Edit);

		return QString();
	}

	QString MirrorPieces(const QJsonObject& Op, lcPieceEdit& Edit)
	{
		std::array<double, 3> Axis;
		QString Error = ParseAxis(Op, Axis);

		if (!Error.isEmpty())
			return Error;

		const lcMcpTransform Direction{ { static_cast<float>(Axis[0]), static_cast<float>(Axis[1]), static_cast<float>(Axis[2]) }, { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f } };

		Edit.Type = lcPieceEditType::Mirror;
		Edit.Normal = lcMcpMatrixFromTransform(Direction).GetTranslation();
		Edit.Copy = Op.value(QLatin1String("copy")).toBool();
		Edit.MirrorAtCenter = !Op.contains(QLatin1String("center"));

		if (Edit.MirrorAtCenter)
		{
			// The copies would be inside of the originals.
			if (Edit.Copy)
				return QLatin1String("center is required with copy");
		}
		else
		{
			Error = ParseVector(Op, "center", Edit.Position);

			if (Error.isEmpty())
				Error = TrackPositions(Edit);

			if (!Error.isEmpty())
				return Error;
		}

		mEdits.push_back(Edit);

		return QString();
	}

	QString SetPieces(const QJsonObject& Op, lcPieceEdit& Edit)
	{
		if (!Op.contains(QLatin1String("part")) && !Op.contains(QLatin1String("color")) && !Op.contains(QLatin1String("step")))
			return QLatin1String("at least one of color, step or part is required");

		if (Op.contains(QLatin1String("part")))
		{
			const QString Error = ParsePart(Op, Edit);

			if (!Error.isEmpty())
				return Error;

			Edit.Type = lcPieceEditType::SetPieceData;
			mEdits.push_back(Edit);
		}

		if (Op.contains(QLatin1String("color")))
		{
			const QString Error = ParseColor(Op, Edit);

			if (!Error.isEmpty())
				return Error;

			Edit.Type = lcPieceEditType::SetColor;
			mEdits.push_back(Edit);
		}

		if (Op.contains(QLatin1String("step")))
		{
			const QString Error = ParseStep(Op, Edit);

			if (!Error.isEmpty())
				return Error;

			Edit.Type = lcPieceEditType::SetStep;
			mEdits.push_back(Edit);
		}

		return QString();
	}

	void AddWarning(const QString& Warning)
	{
		if (!mWarnings.contains(Warning))
			mWarnings.append(Warning);
	}

	const lcModel* mModel;
	lcMcpPieceLookup mLookup;
	std::vector<lcPieceEdit> mEdits;
	std::unordered_map<const lcPiece*, lcVector3> mPositions;
	QStringList mWarnings;
	QStringList mUnknownModels;
	lcStep mMaxStep;
	std::optional<int> mMaxSubmodelLevels;
};

static QString lcMcpGetEditDescription(const QJsonArray& Ops)
{
	const QString Name = Ops.at(0).toObject().value(QLatin1String("op")).toString();

	for (const QJsonValue Op : Ops)
		if (Op.toObject().value(QLatin1String("op")).toString() != Name)
			return QCoreApplication::translate("lcMcpCommands", "Edit Model");

	if (Name == QLatin1String("add"))
		return QCoreApplication::translate("lcMcpCommands", "Add Pieces");

	if (Name == QLatin1String("move"))
		return QCoreApplication::translate("lcMcpCommands", "Move");

	if (Name == QLatin1String("rotate"))
		return QCoreApplication::translate("lcMcpCommands", "Rotate");

	if (Name == QLatin1String("mirror"))
		return QCoreApplication::translate("lcMcpCommands", "Mirror");

	if (Name == QLatin1String("set"))
		return QCoreApplication::translate("lcMcpCommands", "Change Pieces");

	if (Name == QLatin1String("remove"))
		return QCoreApplication::translate("lcMcpCommands", "Delete");

	if (Name == QLatin1String("group"))
		return QCoreApplication::translate("lcMcpCommands", "Group");

	return QCoreApplication::translate("lcMcpCommands", "Ungroup");
}

// Adds what the mirror ops couldn't do as expected, and returns a warning for the pieces that have to be checked.
static QStringList lcMcpAddMirrorResult(const lcMirrorResult& Result, QString& Text, QJsonObject& Data)
{
	constexpr int MaxNotes = 100;

	static const std::vector<std::tuple<lcMirrorNoteType, const char*, const char*>> Types =
	{
		{ lcMirrorNoteType::Swapped, "swapped", "Replaced with the part or model that is the mirror image" },
		{ lcMirrorNoteType::Nearly, "nearly", "Not exactly symmetric, small details are not mirrored" },
		{ lcMirrorNoteType::PrintDiffers, "print_not_mirrored", "The print is not mirrored" },
		{ lcMirrorNoteType::NotMirrored, "not_mirrored", "There is no part that is the mirror image, placed as well as possible" },
		{ lcMirrorNoteType::SkippedFlexible, "skipped_flexible", "Skipped flexible parts" },
		{ lcMirrorNoteType::SkippedAnimated, "skipped_animated", "Skipped pieces with key frames" }
	};

	QJsonObject Mirrored;
	int UnexpectedCount = 0;

	for (const auto& [Type, Name, Description] : Types)
	{
		QJsonArray Notes;
		QStringList Texts;
		int Count = 0;

		for (const lcMirrorNote& Note : Result.Notes)
		{
			if (Note.Type != Type || ++Count > MaxNotes)
				continue;

			const uint32_t Id = static_cast<uint32_t>(Note.Piece);
			QJsonObject Object{ { "id", static_cast<double>(Id) }, { "part", Note.Part } };
			QString NoteText = QString::number(Id) + QLatin1Char(' ') + Note.Part;

			if (!Note.Twin.isEmpty())
			{
				Object.insert(QLatin1String("new_part"), Note.Twin);
				NoteText += QLatin1String(" -> ") + Note.Twin;
			}

			if (!Note.Model.isEmpty())
			{
				Object.insert(QLatin1String("model"), Note.Model);
				NoteText += QLatin1String(" in ") + Note.Model;
			}

			Notes.append(Object);
			Texts.append(NoteText);
		}

		Mirrored.insert(QLatin1String(Name), Notes);

		if (!Count)
			continue;

		if (Type != lcMirrorNoteType::Swapped)
			UnexpectedCount += Count;

		if (Count > MaxNotes)
		{
			Mirrored.insert(QLatin1String(Name) + QLatin1String("_count"), Count);
			Texts.append(QString::fromLatin1("and %1 more").arg(Count - MaxNotes));
		}

		Text += QLatin1String(Description) + QLatin1String(": ") + Texts.join(QLatin1String(", ")) + QLatin1Char('\n');
	}

	Mirrored.insert(QLatin1String("new_models"), QJsonArray::fromStringList(Result.NewModels));
	Data.insert(QLatin1String("mirrored"), Mirrored);

	if (!Result.NewModels.isEmpty())
		Text += QLatin1String("New models, which stay in the project after undo: ") + Result.NewModels.join(QLatin1String(", ")) + QLatin1Char('\n');

	if (!UnexpectedCount)
		return QStringList();

	return QStringList(QString::fromLatin1("%1 not mirrored completely, see the lists in mirrored and look at a snapshot").arg(UnexpectedCount == 1 ? QLatin1String("1 piece was") : QString::number(UnexpectedCount) + QLatin1String(" pieces were")));
}

// Applies the ops of edit_model to a model, or none of them if one is wrong. Returns the new pieces.
lcResult<std::vector<lcPiece*>> lcMcpCommands::ApplyOps(lcModel* Model, const QJsonArray& Ops, const QString& Description, lcMirrorResult* MirrorResult, QStringList& Warnings)
{
	// Everything that can fail is checked before the first change, so that there is nothing to revert.
	lcMcpEditParser Parser(Model);

	for (int OpIndex = 0; OpIndex < Ops.size(); OpIndex++)
	{
		const QJsonObject Op = Ops.at(OpIndex).toObject();
		const QString Error = Parser.AddOp(Op);

		if (!Error.isEmpty())
			return lcUnexpected(QString::fromLatin1("ops[%1] (%2): %3. Nothing was changed.").arg(QString::number(OpIndex), Op.value(QLatin1String("op")).toString(), Error.endsWith(QLatin1Char('.')) ? Error.left(Error.length() - 1) : Error));
	}

	std::vector<const lcPieceData*> Submodels;

	for (const lcPieceEdit& Edit : Parser.GetEdits())
	{
		const size_t Count = Edit.Type == lcPieceEditType::Add ? 1 : Edit.Pieces.size();

		if (Edit.PieceData && !Edit.PieceData->IsLibraryPiece())
			Submodels.insert(Submodels.end(), Count, Edit.PieceData.Get());

		if (!Edit.Copy)
			continue;

		for (const lcPiece* Piece : Edit.Pieces)
			if (!Piece->mPieceData->IsLibraryPiece())
				Submodels.push_back(Piece->mPieceData.Get());
	}

	const lcResult<void> SubmodelCount = Submodels.empty() ? lcResult<void>() : Model->GetProject()->CheckSubmodelCount(Model, Submodels, {});

	if (!SubmodelCount)
		return lcUnexpected(SubmodelCount.error() + QLatin1String(" Nothing was changed."));

	const std::vector<lcPiece*> NewPieces = Model->EditPieces(Parser.GetEdits(), Description, MirrorResult);

	lcMcpModelChanged(Model);
	Warnings = Parser.GetWarnings();

	return NewPieces;
}

lcMcpToolResult lcMcpCommands::EditModel(const QJsonObject& Arguments)
{
	const lcResult<lcModel*> ModelResult = GetModelArgument(Arguments);

	if (!ModelResult)
		return lcMcpToolResult::Error(ModelResult.error());

	lcModel* Model = ModelResult.value();
	const QJsonArray Ops = Arguments.value(QLatin1String("ops")).toArray();

	if (Ops.isEmpty())
		return lcMcpToolResult::Error(QLatin1String("ops must have at least one op."));

	const quint64 PreviousRevision = Model->GetCurrentHistoryHeadRevision();
	const size_t PreviousRotationCount = Model->GetStepRotationCount();
	lcMirrorResult MirrorResult;
	QStringList Warnings;
	const lcResult<std::vector<lcPiece*>> NewPieces = ApplyOps(Model, Ops, lcMcpGetEditDescription(Ops), &MirrorResult, Warnings);

	if (!NewPieces)
		return lcMcpToolResult::Error(NewPieces.error());

	const bool Changed = Model->GetCurrentHistoryHeadRevision() != PreviousRevision;
	QJsonArray Ids;
	QStringList IdTexts;

	for (const lcPiece* Piece : NewPieces.value())
	{
		const uint32_t Id = static_cast<uint32_t>(Piece->GetId());

		Ids.append(static_cast<double>(Id));
		IdTexts.append(QString::number(Id));
	}

	QString Text = QString::fromLatin1("%1 %2, it has %3 pieces now.\n").arg(Changed ? QLatin1String("Changed") : QLatin1String("The ops made no difference to"), Model->GetFileName(), QString::number(Model->GetPieces().size()));

	if (!IdTexts.isEmpty())
		Text += QLatin1String("Ids of the added pieces: ") + IdTexts.join(QLatin1String(", ")) + QLatin1Char('\n');

	QJsonObject Data{
		{ "model", Model->GetFileName() },
		{ "changed", Changed },
		{ "ids", Ids },
		{ "pieces", static_cast<double>(Model->GetPieces().size()) }
	};

	if (std::any_of(Ops.begin(), Ops.end(), [](const QJsonValue& Op) { return Op.toObject().value(QLatin1String("op")).toString() == QLatin1String("mirror"); }))
		Warnings += lcMcpAddMirrorResult(MirrorResult, Text, Data);

	lcMcpAddRemovedRotations(Model, PreviousRotationCount, Warnings, Data);
	lcMcpAddWarnings(Warnings, Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}
