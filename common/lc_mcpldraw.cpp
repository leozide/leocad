#include "lc_global.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_application.h"
#include "lc_library.h"
#include "lc_mainwindow.h"
#include "lc_model.h"
#include "lc_piecedata.h"
#include "lc_previewwidget.h"
#include "lc_thumbnailmanager.h"
#include "project.h"

constexpr int LC_MCP_MAX_LDRAW_LINE = 1000; // The library ignores what is after the first 1023 characters of a line.

static bool lcMcpModelExists(const QString& Name)
{
	const lcPieceData* PieceData = lcGetActiveProject()->FindPieceData(lcPiecesLibrary::NormalizePieceDataName(Name.toLatin1().constData()));

	return PieceData && PieceData->IsModel();
}

// Returns true if a name can't be the path of a file in another folder, on any system.
static bool lcMcpIsPlainName(const QString& Name)
{
	return !Name.contains(QLatin1Char('/')) && !Name.contains(QLatin1Char('\\')) && !Name.contains(QLatin1Char(':')) && !Name.contains(QLatin1String(".."));
}

static QString lcMcpCheckModelName(const QString& Name)
{
	if (Name.trimmed() != Name || Name.length() < 5 || lcMcpHasControlCharacters(Name) || std::any_of(Name.begin(), Name.end(), [](QChar Character) { return Character.unicode() > 255; }))
		return QString::fromLatin1("Invalid model name '%1', it can't be empty, start or end with a space or contain control characters or ones outside of Latin-1.").arg(Name);

	if (!lcMcpGetModelExtensions().contains(QFileInfo(Name).suffix(), Qt::CaseInsensitive))
		return QString::fromLatin1("Invalid model name '%1', it must end in .ldr, .mpd or .dat.").arg(Name);

	if (lcMcpModelExists(Name))
		return QString();

	if (!lcMcpIsPlainName(Name))
		return QString::fromLatin1("Invalid model name '%1', it can't be a path.").arg(Name);

	const lcPieceData* PieceData = lcGetPiecesLibrary()->FindPieceData(Name.toLatin1().constData(), lcGetActiveProject());

	if (PieceData && PieceData->IsProject())
		return QString::fromLatin1("The project already uses an external file named '%1'.").arg(Name);

	if (PieceData && PieceData->IsLibraryPiece())
		return QString::fromLatin1("'%1' is the name of a part in the library.").arg(Name);

	return QString();
}

static bool lcMcpIsPrimitive(const QString& Name)
{
	return lcGetPiecesLibrary()->FindPrimitive(Name.toLatin1().toUpper().replace('\\', '/').constData()) != nullptr;
}

QString lcMcpCheckReference(const QString& Name)
{
	if (Name.length() >= LC_PIECE_NAME_LEN || lcMcpHasControlCharacters(Name) || std::any_of(Name.begin(), Name.end(), [](QChar Character) { return Character.unicode() > 255; }))
		return QLatin1String("the name of the part is too long or has invalid characters.");

	if (lcMcpIsPrimitive(Name))
		return QString();

	const lcPieceData* PieceData = lcGetPiecesLibrary()->FindPieceData(Name.toLatin1().constData(), lcGetActiveProject());

	if (PieceData && (PieceData->IsLibraryPiece() || PieceData->IsModel()))
		return QString();

	if (PieceData && PieceData->IsProject())
		return QString::fromLatin1("'%1' is a file outside of the project, only parts of the library and models of the project can be used.").arg(Name);

	// Anything else becomes a placeholder, for a model that is created later or for a part that is missing in the library.
	if (!lcMcpIsPlainName(Name) || !lcMcpGetModelExtensions().contains(QFileInfo(Name).suffix(), Qt::CaseInsensitive))
		return QString::fromLatin1("'%1' is not the name of a part or model, paths to other files can't be used.").arg(Name);

	return QString();
}

// Returns an error if the numbers of a piece are not usable, starting with the position.
static QString lcMcpCheckPlacement(const QStringList& Numbers, bool Primitive)
{
	lcMcpTransform Transform;

	for (int Index = 0; Index < 12; Index++)
	{
		bool Ok = false;
		const float Value = Numbers[Index].toFloat(&Ok);

		if (!Ok || !std::isfinite(Value))
			return QString::fromLatin1("'%1' is not a number.").arg(Numbers[Index]);

		if (fabs(Value) > (Index < 3 ? LC_MCP_MAX_POSITION : LC_MCP_MAX_SCALE))
			return QString::fromLatin1("'%1' is out of range.").arg(Numbers[Index]);

		if (Index < 3)
			Transform.Position[Index] = Value;
		else
			Transform.Rotation[Index - 3] = Value;
	}

	// Files can scale, mirror and skew pieces. Primitives without depth also have a flat matrix.
	if (!Primitive && lcMcpIsSingular(lcMatrix33(lcMcpMatrixFromTransform(Transform))))
		return QLatin1String("the matrix of the piece is singular.");

	return QString();
}

// Returns an error if a line of type 0 could load other files or has numbers that are not usable.
static QString lcMcpCheckMetaCommand(const QString& Line, const QStringList& Tokens)
{
	if (Tokens[1] == QLatin1String("!LEOCAD"))
	{
		const QString Type = Tokens.value(2);

		if (Type != QLatin1String("PIECE") && Type != QLatin1String("SYNTH"))
			return QString();

		for (const QString& Token : Tokens.mid(3))
		{
			bool Ok = false;
			const double Value = Token.toDouble(&Ok);

			if (Ok && !(fabs(Value) <= LC_MCP_MAX_POSITION))
				return QString::fromLatin1("'%1' is out of range.").arg(Token);
		}

		return QString();
	}

	// The part of the library that reads geometry also skips other characters before the command.
	const auto IsPrintable = [](QChar Character) { return Character.unicode() > 32 && Character.unicode() < 127; };
	const QString Text = Line.trimmed().mid(1);
	const QString Command = Text.mid(static_cast<int>(std::find_if(Text.begin(), Text.end(), IsPrintable) - Text.begin()));

	if (Command.startsWith(QLatin1String("!TEXMAP")))
		return QLatin1String("textures are not accepted because they are in other files.");

	// Comments of other programs can have any length.
	if (!Command.startsWith(QLatin1String("!:")))
		return QString();

	if (Line.toUtf8().size() > LC_MCP_MAX_LDRAW_LINE)
		return QLatin1String("the line is too long.");

	if (Tokens[1] != QLatin1String("!:") || Tokens.value(2).length() != 1 || Tokens[2] < QLatin1String("1") || Tokens[2] > QLatin1String("5"))
		return QLatin1String("'!:' must be followed by a line type from 1 to 5.");

	return Tokens[2] == QLatin1String("1") ? lcMcpCheckReference(Tokens.value(16)) : QString();
}

// Checks the text of a single model and converts it to the format that lcModel::LoadLDraw() expects.
// Lines that could use other files are only accepted if they are already in the model that is replaced.
static lcResult<QByteArray> lcMcpPrepareLDraw(const QString& Text, const lcModel* Existing)
{
	QByteArray LDraw;
	std::unordered_set<std::string> ExistingLines;
	int LineNumber = 0;

	LDraw.reserve(Text.size() + Text.size() / 16);

	if (Existing)
		for (const QString& Line : Existing->GetFileLines())
			ExistingLines.insert(Line.trimmed().toStdString());

	for (QString Line : Text.split(QLatin1Char('\n')))
	{
		LineNumber++;

		if (Line.endsWith(QLatin1Char('\r')))
			Line.chop(1);

		const QStringList Tokens = Line.simplified().split(QLatin1Char(' '));
		const auto MakeError = [LineNumber](const QString& Error)
		{
			return lcUnexpected(QString::fromLatin1("Line %1 of the LDraw text: %2").arg(QString::number(LineNumber), Error));
		};

		if (lcMcpHasControlCharacters(QString(Line).remove(QLatin1Char('\t'))))
			return MakeError(QLatin1String("control characters are not accepted."));

		if (Tokens.front().isEmpty())
			continue;

		if (Tokens.front().length() != 1 || Tokens.front() < QLatin1String("0") || Tokens.front() > QLatin1String("5"))
			return MakeError(QLatin1String("the line must start with a line type from 0 to 5."));

		if (Tokens.front() == QLatin1String("0") && Tokens.size() > 1)
		{
			if (Tokens[1] == QLatin1String("FILE"))
			{
				if (LDraw.isEmpty())
					continue;

				return MakeError(QLatin1String("only the lines of a single model are accepted, use one call for each submodel."));
			}

			if (Tokens[1] == QLatin1String("!DATA"))
				return MakeError(QLatin1String("embedded data is not supported."));

			if (Tokens[1] == QLatin1String("NOFILE"))
				continue;

			const QString MetaError = lcMcpCheckMetaCommand(Line, Tokens);

			if (!MetaError.isEmpty() && ExistingLines.find(Line.trimmed().toStdString()) == ExistingLines.end())
				return MakeError(MetaError);
		}
		else if (Line.toUtf8().size() > LC_MCP_MAX_LDRAW_LINE)
			return MakeError(QLatin1String("the line is too long."));

		if (Tokens.front() == QLatin1String("1"))
		{
			if (Tokens.size() < 15)
				return MakeError(QLatin1String("a piece must be written as '1 color x y z a b c d e f g h i part'."));

			bool Ok = false;
			const bool Hexadecimal = Tokens[1].startsWith(QLatin1String("0x"), Qt::CaseInsensitive);

			(void)Tokens[1].toUInt(&Ok, Hexadecimal ? 16 : 10);

			if (!Ok)
				return MakeError(QString::fromLatin1("'%1' is not a color code, write a direct color as 0x2RRGGBB.").arg(Tokens[1]));

			// The loader uses the rest of the line as it is.
			const QString Name = Line.trimmed().section(QRegularExpression(QLatin1String("\\s+")), 14).trimmed();
			QString Error = lcMcpCheckReference(Name);

			if (Error.isEmpty())
				Error = lcMcpCheckPlacement(Tokens.mid(2, 12), lcMcpIsPrimitive(Name));

			if (!Error.isEmpty())
				return MakeError(Error);
		}

		LDraw += Line.toUtf8();
		LDraw += "\r\n";
	}

	return LDraw;
}

lcMcpToolResult lcMcpCommands::SetActiveModel(const QJsonObject& Arguments)
{
	const lcResult<lcModel*> Model = GetModelArgument(Arguments);

	if (!Model)
		return lcMcpToolResult::Error(Model.error());

	lcGetActiveProject()->SetActiveModel(Model.value(), true);

	const QString ModelName = Model.value()->GetFileName();

	return lcMcpToolResult::Success(QString::fromLatin1("The active model is %1\n").arg(ModelName), QJsonObject{ { "active_model", ModelName } });
}

lcMcpToolResult lcMcpCommands::AddModel(const QJsonObject& Arguments)
{
	const QString Name = Arguments.value(QLatin1String("name")).toString();
	const QString NameError = lcMcpCheckModelName(Name);

	if (!NameError.isEmpty())
		return lcMcpToolResult::Error(NameError);

	if (lcMcpModelExists(Name))
		return lcMcpToolResult::Error(QString::fromLatin1("A model named '%1' already exists.").arg(Name));

	lcGetActiveProject()->AddModel(Name, true);
	gMainWindow->ScheduleAssetUpdate();

	return lcMcpToolResult::Success(QString::fromLatin1("Added the model %1, it is now the active model.\n").arg(Name), QJsonObject{ { "active_model", Name } });
}

lcMcpToolResult lcMcpCommands::PutModel(const QJsonObject& Arguments)
{
	const QString Name = Arguments.value(QLatin1String("name")).toString();
	const QString NameError = lcMcpCheckModelName(Name);

	if (!NameError.isEmpty())
		return lcMcpToolResult::Error(NameError);

	const bool Exists = lcMcpModelExists(Name);

	if (Exists && !Arguments.value(QLatin1String("replace")).toBool())
		return lcMcpToolResult::Error(QString::fromLatin1("A model named '%1' already exists. Set replace to true to replace its contents.").arg(Name));

	const lcModel* ExistingModel = Exists ? lcGetActiveProject()->FindPieceData(lcPiecesLibrary::NormalizePieceDataName(Name.toLatin1().constData()))->GetModel() : nullptr;
	const lcResult<QByteArray> LDraw = lcMcpPrepareLDraw(Arguments.value(QLatin1String("ldraw")).toString(), ExistingModel);

	if (!LDraw)
		return lcMcpToolResult::Error(LDraw.error());

	const lcModel* PreviousActiveModel = gMainWindow->GetActiveModel();
	const lcResult<lcModel*> ModelResult = lcGetActiveProject()->SetModelLDraw(Name, LDraw.value());

	if (!ModelResult)
		return lcMcpToolResult::Error(ModelResult.error());

	lcModel* Model = ModelResult.value();
	lcModel* ActiveModel = gMainWindow->GetActiveModel();

	// The interface keeps references to the pieces of the active model. Replacing a piece can also end the editing of a submodel in place.
	if (Exists && ActiveModel && (ActiveModel == Model || ActiveModel != PreviousActiveModel))
		ActiveModel->UpdateInterface();

	lcGetPiecesLibrary()->GetThumbnailManager()->RefreshPieces({ Model->GetPieceData() });

	if (gMainWindow->GetPreviewWidget())
		gMainWindow->GetPreviewWidget()->RefreshModel(Model);

	// Everything else depends on the size of the project, so wait until there are no more changes.
	gMainWindow->DeferAssetUpdate();

	QStringList MissingParts;
	QStringList UnknownModels;

	for (const QString& Missing : lcMcpGetMissingPieces(Model))
	{
		if (Missing.endsWith(QLatin1String(".ldr"), Qt::CaseInsensitive) || Missing.endsWith(QLatin1String(".mpd"), Qt::CaseInsensitive))
			UnknownModels.append(Missing);
		else
			MissingParts.append(Missing);
	}

	QStringList Warnings;

	if (!MissingParts.isEmpty())
		Warnings.append(QLatin1String("these parts are not in the library, they are shown as a placeholder: ") + MissingParts.join(QLatin1String(", ")));

	if (!UnknownModels.isEmpty())
		Warnings.append(lcMcpMakeUnknownModelsWarning(UnknownModels));

	QString Text = QString::fromLatin1("%1 %2: %3 pieces, %4 steps\n").arg(Exists ? QLatin1String("Replaced") : QLatin1String("Created"), Model->GetFileName(), QString::number(Model->GetPieces().size()), QString::number(Model->GetLastStep()));
	QJsonObject Data{
		{ "model", Model->GetFileName() },
		{ "created", !Exists },
		{ "pieces", static_cast<double>(Model->GetPieces().size()) },
		{ "missing_parts", QJsonArray::fromStringList(MissingParts) },
		{ "unknown_models", QJsonArray::fromStringList(UnknownModels) }
	};

	if (Model->IsInlinePart())
	{
		Text += QLatin1String("It has drawn geometry, so it counts as a single part.\n");
		Data.insert(QLatin1String("inline_part"), true);
	}

	lcMcpAddWarnings(Warnings, Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}
