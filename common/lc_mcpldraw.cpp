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
constexpr int LC_MCP_MAX_LISTED_MODELS = 100;

static bool lcMcpModelExists(const QString& Name)
{
	const lcPieceData* PieceData = lcGetActiveProject()->FindPieceData(lcPiecesLibrary::NormalizePieceDataName(Name.toLatin1().constData()));

	return PieceData && PieceData->IsModel();
}

QString lcMcpCheckModelName(const QString& Name)
{
	if (Name.trimmed() != Name || Name.length() < 5 || lcMcpHasControlCharacters(Name) || std::any_of(Name.begin(), Name.end(), [](QChar Character) { return Character.unicode() > 255; }))
		return QString::fromLatin1("Invalid model name '%1', it can't be empty, start or end with a space or contain control characters or ones outside of Latin-1.").arg(Name);

	if (!lcMcpGetModelExtensions().contains(QFileInfo(Name).suffix(), Qt::CaseInsensitive))
		return QString::fromLatin1("Invalid model name '%1', it must end in .ldr, .mpd or .dat.").arg(Name);

	if (lcMcpModelExists(Name))
		return QString();

	if (!lcPiecesLibrary::IsPlainFileName(Name))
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
	if (!lcPiecesLibrary::IsPlainFileName(Name) || !lcMcpGetModelExtensions().contains(QFileInfo(Name).suffix(), Qt::CaseInsensitive))
		return QString::fromLatin1("'%1' is not the name of a part or model, paths to other files can't be used.").arg(Name);

	return QString();
}

// Returns an error if the numbers of a piece are not usable, starting with the position.
static QString lcMcpCheckPlacement(const std::array<float, 12>& Numbers, const QStringList& Words, bool Primitive)
{
	lcMcpTransform Transform;

	for (int Index = 0; Index < 12; Index++)
	{
		const float Value = Numbers[Index];

		if (fabs(Value) > (Index < 3 ? LC_MCP_MAX_POSITION : LC_MCP_MAX_SCALE))
			return QString::fromLatin1("'%1' is out of range.").arg(Words[Index]);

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

// Textures can only be pictures that are already in the project, so that a client can send back the text of a decorated part but can't make LeoCAD open a file.
static QString lcMcpCheckTextureCommand(const QString& Line, const QStringList& Tokens)
{
	// The library only knows the spaces and tabs of ASCII between the words.
	if (std::any_of(Line.begin(), Line.end(), [](QChar Character) { return Character.unicode() > 126; }))
		return QLatin1String("the texture command has invalid characters.");

	const QString Action = Tokens.value(2);

	if (Tokens[1] == QLatin1String("!TEXMAP") && Tokens.size() == 3 && (Action == QLatin1String("FALLBACK") || Action == QLatin1String("END")))
		return QString();

	const QString Projection = Tokens.value(3);
	const int NumberCount = Projection == QLatin1String("PLANAR") ? 9 : (Projection == QLatin1String("CYLINDRICAL") ? 10 : (Projection == QLatin1String("SPHERICAL") ? 11 : 0));

	if (Tokens[1] != QLatin1String("!TEXMAP") || (Action != QLatin1String("START") && Action != QLatin1String("NEXT")) || !NumberCount || Tokens.size() != 5 + NumberCount)
		return QLatin1String("the texture command isn't valid.");

	for (const QString& Token : Tokens.mid(4, NumberCount))
	{
		bool Ok = false;
		const double Value = Token.toDouble(&Ok);

		if (!Ok || !(fabs(Value) <= LC_MCP_MAX_POSITION))
			return QString::fromLatin1("'%1' is not a number, or out of range.").arg(Token);
	}

	if (!Tokens.last().endsWith(QLatin1String(".png"), Qt::CaseInsensitive) || !lcGetActiveProject()->FindEmbeddedData(Tokens.last()))
		return QString::fromLatin1("textures are not accepted if their picture isn't in the project already, and '%1' isn't. Use decorate_part to put a picture on a part.").arg(Tokens.last());

	return QString();
}

// The part of the library that reads geometry also skips other characters before the command.
static QString lcMcpGetCommand(const QString& Line)
{
	const auto IsPrintable = [](QChar Character) { return Character.unicode() > 32 && Character.unicode() < 127; };
	const QString Text = Line.trimmed().mid(1);

	return Text.mid(static_cast<int>(std::find_if(Text.begin(), Text.end(), IsPrintable) - Text.begin()));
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

	const QString Command = lcMcpGetCommand(Line);

	if (Command.startsWith(QLatin1String("!TEXMAP")))
		return lcMcpCheckTextureCommand(Line, Tokens);

	// Comments of other programs can have any length.
	if (!Command.startsWith(QLatin1String("!:")))
		return QString();

	if (Line.toUtf8().size() > LC_MCP_MAX_LDRAW_LINE)
		return QLatin1String("the line is too long.");

	if (Tokens[1] != QLatin1String("!:") || Tokens.value(2).length() != 1 || Tokens[2] < QLatin1String("1") || Tokens[2] > QLatin1String("5"))
		return QLatin1String("'!:' must be followed by a line type from 1 to 5.");

	return Tokens[2] == QLatin1String("1") ? lcMcpCheckReference(Tokens.value(16)) : QString();
}

// Leaves out the textures with pictures that aren't in the project. What is left is what programs without textures draw.
class lcMcpTextureFilter
{
public:
	explicit lcMcpTextureFilter(QStringList& Pictures)
		: mPictures(Pictures)
	{
	}

	// Returns true for lines that have to be left out.
	bool SkipLine(const QString& Line, const QStringList& Tokens)
	{
		const QString Command = lcMcpGetCommand(Line);

		if (!Command.startsWith(QLatin1String("!TEXMAP")))
			return mInTexture && Command.startsWith(QLatin1String("!:"));

		const QString Action = Tokens.value(2);

		if (mInTexture)
		{
			mInTexture = Action != QLatin1String("END");
			return true;
		}

		if (lcMcpCheckTextureCommand(Line, Tokens).isEmpty())
			return false;

		// The next line is drawn without the texture then.
		mInTexture = Action == QLatin1String("START");

		if ((mInTexture || Action == QLatin1String("NEXT")) && !mPictures.contains(Tokens.last()))
			mPictures.append(Tokens.last());

		return true;
	}

protected:
	QStringList& mPictures;
	bool mInTexture = false;
};

// Says what is wrong with a line of type 1 that can't be read.
static QString lcMcpExplainPieceLine(const QStringList& Tokens, const QString& Error)
{
	if (Tokens.size() < 15)
		return QLatin1String("a piece must be written as '1 color x y z a b c d e f g h i part'.");

	bool Ok = false;
	const bool Hexadecimal = Tokens[1].startsWith(QLatin1String("0x"), Qt::CaseInsensitive);

	(void)Tokens[1].toUInt(&Ok, Hexadecimal ? 16 : 10);

	if (!Ok)
		return QString::fromLatin1("'%1' is not a color code, write a direct color as 0x2RRGGBB.").arg(Tokens[1]);

	for (const QString& Token : Tokens.mid(2, 12))
		if (!std::isfinite(Token.toFloat(&Ok)) || !Ok)
			return QString::fromLatin1("'%1' is not a number.").arg(Token);

	return QString::fromLatin1("invalid piece reference, %1.").arg(Error);
}

// Checks the text of a single model and converts it to the format that lcModel::LoadLDraw() expects.
// Lines that could use other files are only accepted if they are already in the model that is replaced.
// FirstLine is the number of the first line in the file, or 0 for text that isn't from a file.
static lcResult<QByteArray> lcMcpPrepareLDraw(const QString& Text, const QString& Name, int FirstLine, const lcModel* Existing, lcMcpTextureFilter* TextureFilter, QStringList& Warnings)
{
	QByteArray LDraw;
	std::unordered_set<std::string> ExistingLines;
	int LineNumber = 0;
	bool HasName = false;
	bool Finished = false;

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
		const auto MakeError = [LineNumber, FirstLine, &Name](const QString& Error)
		{
			// The same place as in the messages for a file that is opened.
			if (FirstLine)
				return lcUnexpected(QString::fromLatin1("Model '%1', line %2: %3").arg(Name, QString::number(FirstLine + LineNumber - 1), Error));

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
				if (HasName || !LDraw.isEmpty())
					return MakeError(QLatin1String("only the lines of a single model are accepted, use one call for each submodel."));

				const QString FileName = Line.trimmed().section(QRegularExpression(QLatin1String("\\s+")), 2).trimmed();

				if (FileName.isEmpty())
					return MakeError(QLatin1String("the name of the model is missing after FILE. Write '0 // FILE' for a description with this word."));

				// The text can also be a copy of another model.
				if (FileName.compare(Name, Qt::CaseInsensitive))
					Warnings.append(QString::fromLatin1("line %1 has the name '%2', but the model is called '%3'. Write '0 // FILE' for a description with this word.").arg(QString::number(LineNumber), FileName, Name));

				HasName = true;
				continue;
			}

			if (Tokens[1] == QLatin1String("!DATA"))
				return MakeError(QLatin1String("embedded data is not supported."));

			if (Tokens[1] == QLatin1String("NOFILE"))
			{
				Finished = true;
				continue;
			}

			// The other ones are from old versions and have no use anymore.
			if (Tokens[1] == QLatin1String("!LEOCAD") && Tokens.value(2) == QLatin1String("MODEL") && !QStringList{ QStringLiteral("AUTHOR"), QStringLiteral("DESCRIPTION"), QStringLiteral("COMMENT") }.contains(Tokens.value(3)))
				Warnings.append(QString::fromLatin1("line %1 was ignored, '%2' isn't a command that this version has.").arg(QString::number(LineNumber), QStringList(Tokens.mid(1, 3)).join(QLatin1Char(' '))));

			if (TextureFilter && TextureFilter->SkipLine(Line, Tokens))
				continue;

			const QString MetaError = lcMcpCheckMetaCommand(Line, Tokens);

			if (!MetaError.isEmpty() && ExistingLines.find(Line.trimmed().toStdString()) == ExistingLines.end())
				return MakeError(MetaError);
		}
		else if (Line.toUtf8().size() > LC_MCP_MAX_LDRAW_LINE)
			return MakeError(QLatin1String("the line is too long."));

		if (Tokens.front() == QLatin1String("1"))
		{
			// Files with this can't be loaded.
			if (Finished)
				return MakeError(QLatin1String("piece reference outside a model."));

			QTextStream LineStream(&Line, QIODevice::ReadOnly);
			QString Type;
			LineStream >> Type;

			const lcResult<lcModelPieceLine> PieceLine = lcModel::ParsePieceLine(Line, LineStream);

			if (!PieceLine)
				return MakeError(lcMcpExplainPieceLine(Tokens, PieceLine.error()));

			const QString& PartName = PieceLine.value().PartName;
			QString Error = lcMcpCheckReference(PartName);

			if (Error.isEmpty())
				Error = lcMcpCheckPlacement(PieceLine.value().Numbers, Tokens.mid(2, 12), lcMcpIsPrimitive(PartName));

			if (!Error.isEmpty())
				return MakeError(Error);
		}

		LDraw += Line.toUtf8();
		LDraw += "\r\n";
	}

	return LDraw;
}

static lcModel* lcMcpFindExistingModel(const QString& Name)
{
	return lcMcpModelExists(Name) ? lcGetActiveProject()->FindPieceData(lcPiecesLibrary::NormalizePieceDataName(Name.toLatin1().constData()))->GetModel() : nullptr;
}

lcResult<std::vector<lcModel*>> lcMcpApplyModelChange(const std::function<lcResult<std::vector<lcModel*>>()>& Change)
{
	const lcModel* PreviousActiveModel = gMainWindow->GetActiveModel();
	lcResult<std::vector<lcModel*>> Result = Change();

	if (!Result)
		return Result;

	lcModel* ActiveModel = gMainWindow->GetActiveModel();
	std::vector<lcPieceData*> PieceData;

	for (const lcModel* Model : Result.value())
		PieceData.push_back(Model->GetPieceData());

	// The interface keeps references to the pieces of the active model. Replacing a piece can also end the editing of a submodel in place.
	if (ActiveModel && (ActiveModel != PreviousActiveModel || std::find(Result.value().begin(), Result.value().end(), ActiveModel) != Result.value().end()))
		ActiveModel->UpdateInterface();

	lcGetPiecesLibrary()->GetThumbnailManager()->RefreshPieces(PieceData);

	if (gMainWindow->GetPreviewWidget())
		for (const lcModel* Model : Result.value())
			gMainWindow->GetPreviewWidget()->RefreshModel(Model);

	// Everything else depends on the size of the project, so wait until there are no more changes.
	gMainWindow->DeferAssetUpdate();

	return Result;
}

// Creates models or replaces their contents, and adds a warning for lines that were ignored. Nothing changes if there is an error.
static lcResult<std::vector<lcModel*>> lcMcpApplyModels(std::vector<std::pair<QString, QByteArray>> Models, QStringList& Warnings, const std::function<bool()>& Progress)
{
	return lcMcpApplyModelChange([&Models, &Warnings, &Progress]() { return lcGetActiveProject()->SetModelsLDraw(std::move(Models), Warnings, Progress); });
}

// Adds the names that are not known to a result, and returns a warning for each type.
static QStringList lcMcpAddMissingPieces(const std::set<QString>& Missing, QJsonObject& Data)
{
	QStringList MissingParts;
	QStringList UnknownModels;

	for (const QString& Name : Missing)
	{
		if (Name.endsWith(QLatin1String(".ldr"), Qt::CaseInsensitive) || Name.endsWith(QLatin1String(".mpd"), Qt::CaseInsensitive))
			UnknownModels.append(Name);
		else
			MissingParts.append(Name);
	}

	Data.insert(QLatin1String("missing_parts"), QJsonArray::fromStringList(MissingParts));
	Data.insert(QLatin1String("unknown_models"), QJsonArray::fromStringList(UnknownModels));

	QStringList Warnings;

	if (!MissingParts.isEmpty())
		Warnings.append(QLatin1String("these parts are not in the library, they are shown as a placeholder: ") + MissingParts.join(QLatin1String(", ")));

	if (!UnknownModels.isEmpty())
		Warnings.append(lcMcpMakeUnknownModelsWarning(UnknownModels));

	return Warnings;
}

lcMcpToolResult lcMcpCommands::SetActiveModel(const QJsonObject& Arguments)
{
	const lcResult<lcModel*> Model = GetModelArgument(Arguments);

	if (!Model)
		return lcMcpToolResult::Error(Model.error());

	const auto ShowModel = [&Model]() { lcGetActiveProject()->SetActiveModel(Model.value(), true); };

	if (gMainWindow)
		gMainWindow->ShowToolModel(ShowModel);
	else
		ShowModel();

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

	gMainWindow->ShowToolModel([&Name]() { lcGetActiveProject()->AddEmptyModel(Name, true); });
	gMainWindow->ScheduleAssetUpdate();

	return lcMcpToolResult::Success(QString::fromLatin1("Added the model %1, it is now the active model.\n").arg(Name), QJsonObject{ { "active_model", Name } });
}

lcMcpToolResult lcMcpCommands::PutModel(const QJsonObject& Arguments)
{
	const QString Name = Arguments.value(QLatin1String("name")).toString();
	const QString NameError = lcMcpCheckModelName(Name);

	if (!NameError.isEmpty())
		return lcMcpToolResult::Error(NameError);

	const lcModel* ExistingModel = lcMcpFindExistingModel(Name);

	if (ExistingModel && !Arguments.value(QLatin1String("replace")).toBool())
		return lcMcpToolResult::Error(QString::fromLatin1("A model named '%1' already exists. Set replace to true to replace its contents.").arg(Name));

	QStringList Warnings;
	const lcResult<QByteArray> Prepared = lcMcpPrepareLDraw(Arguments.value(QLatin1String("ldraw")).toString(), Name, 0, ExistingModel, nullptr, Warnings);

	if (!Prepared)
		return lcMcpToolResult::Error(Prepared.error());

	const lcResult<std::vector<lcModel*>> ModelResult = lcMcpApplyModels({ { Name, Prepared.value() } }, Warnings, GetPollFunction());

	if (!ModelResult)
		return lcMcpToolResult::Error(ModelResult.error());

	const lcModel* Model = ModelResult.value().front();
	const QString PieceCount = QString::number(Model->GetPieces().size());
	QString Text = QString::fromLatin1("%1 %2: %3 pieces, %4 steps\n").arg(ExistingModel ? QLatin1String("Replaced") : QLatin1String("Created"), Model->GetFileName(), PieceCount, QString::number(Model->GetStepCount()));
	QJsonObject Data{
		{ "model", Model->GetFileName() },
		{ "created", !ExistingModel },
		{ "pieces", static_cast<double>(Model->GetPieces().size()) }
	};

	if (Model->IsInlinePart())
	{
		Text += QLatin1String("It has drawn geometry, so it counts as a single part.\n");
		Data.insert(QLatin1String("inline_part"), true);
	}

	Warnings += lcMcpAddMissingPieces(lcMcpGetMissingPieces(Model), Data);
	lcMcpAddWarnings(Warnings, Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}

struct lcMcpDocumentModel
{
	QString Name;
	int Begin;
	int End;
	int FirstLine; // The number of the line at Begin.
};

// Returns the number of lines that are not empty.
static int lcMcpCountLines(const char* Text, int Size)
{
	int Count = 0;
	bool Empty = true;

	for (int Index = 0; Index < Size; Index++)
	{
		if (Text[Index] == '\n')
			Empty = true;
		else if (Empty && !isspace(static_cast<unsigned char>(Text[Index])))
		{
			Empty = false;
			Count++;
		}
	}

	return Count;
}

// Finds the models in a file, and returns an error for the same files as Project::LoadLDrawDocument().
static lcResult<std::vector<lcMcpDocumentModel>> lcMcpSplitDocument(const QByteArray& Document, const QString& FileName, QStringList& Warnings)
{
	std::vector<lcMcpDocumentModel> Models;
	QStringList EmbeddedData;
	std::set<std::string> Names;
	bool InModel = false;
	bool HasGeometry = false;
	int FirstBlockEnd = -1;
	int LineNumber = 0;

	for (int Begin = 0; Begin < Document.size();)
	{
		int End = Document.indexOf('\n', Begin);
		End = End == -1 ? Document.size() : End + 1;

		int First = Begin;

		LineNumber++;

		while (First < End && isspace(static_cast<unsigned char>(Document[First])))
			First++;

		if (First < End && Document[First] >= '1' && Document[First] <= '5' && (First + 1 == End || isspace(static_cast<unsigned char>(Document[First + 1]))))
		{
			if (Document[First] == '1' && !InModel && FirstBlockEnd != -1)
				return lcUnexpected(Project::tr("Line %1: piece reference outside a model.").arg(LineNumber));

			HasGeometry = true;
		}

		if (First < End && Document[First] == '0')
		{
			const QString Line = QString::fromUtf8(Document.constData() + First, std::min(End - First, LC_MCP_MAX_LDRAW_LINE)).trimmed();
			const QString Command = Line.section(QRegularExpression(QLatin1String("\\s+")), 1, 1);
			const bool IsFile = Command == QLatin1String("FILE");
			const bool IsData = Command == QLatin1String("!DATA");

			if (IsFile || IsData || Command == QLatin1String("NOFILE"))
			{
				if (InModel)
					Models.back().End = Begin;

				if (IsFile && HasGeometry && FirstBlockEnd == -1)
					return lcUnexpected(Project::tr("Line %1: geometry before the first FILE statement.").arg(LineNumber));

				if (FirstBlockEnd == -1)
				{
					FirstBlockEnd = Begin;

					// A model without a name can also end before the first one with a name.
					if (HasGeometry)
					{
						Models.push_back({ FileName, 0, FirstBlockEnd, 1 });
						Names.insert(lcPiecesLibrary::NormalizePieceDataName(FileName.toLatin1().constData()));
					}
				}

				const QString Name = Line.section(QRegularExpression(QLatin1String("\\s+")), 2).trimmed();

				if (IsFile && !Names.insert(lcPiecesLibrary::NormalizePieceDataName(Name.toLatin1().constData())).second)
					return lcUnexpected(Project::tr("Line %1: Duplicate model '%2'. Model names are case-insensitive.").arg(QString::number(LineNumber), Name));

				if (IsFile)
					Models.push_back({ Name, End, static_cast<int>(Document.size()), LineNumber + 1 });

				if (IsData)
					EmbeddedData.append(Name);

				InModel = IsFile;
			}
		}

		Begin = End;
	}

	// A file with a single model doesn't need a name for it, but otherwise nothing says which model these lines are in.
	if (!Models.empty() && Models.front().Begin)
	{
		const int LineCount = lcMcpCountLines(Document.constData(), FirstBlockEnd);

		if (LineCount)
			Warnings.append(QString::fromLatin1("%1 lines before the first model were not imported.").arg(LineCount));
	}
	else if (Models.empty())
		Models.push_back({ FileName, 0, FirstBlockEnd == -1 ? static_cast<int>(Document.size()) : FirstBlockEnd, 1 });

	if (!EmbeddedData.isEmpty())
		Warnings.append(QLatin1String("embedded data was not imported: ") + EmbeddedData.join(QLatin1String(", ")));

	return Models;
}

static QString lcMcpJoinModels(const QStringList& Names)
{
	if (Names.size() <= LC_MCP_MAX_LISTED_MODELS)
		return Names.join(QLatin1String(", "));

	return QStringList(Names.mid(0, LC_MCP_MAX_LISTED_MODELS)).join(QLatin1String(", ")) + QString::fromLatin1(" and %1 more").arg(Names.size() - LC_MCP_MAX_LISTED_MODELS);
}

lcMcpToolResult lcMcpCommands::ImportModels(const QJsonObject& Arguments)
{
	const lcResult<QString> Path = GetInputPath(Arguments);

	if (!Path)
		return lcMcpToolResult::Error(Path.error());

	QStringList Warnings;
	QStringList Conflicts;
	QStringList SkippedPictures;
	std::vector<std::pair<QString, QByteArray>> Models;

	std::optional<lcStudioImportReport> StudioReport;
	const std::function<bool()> Progress = GetPollFunction();

	// Checks a model before the first change, and returns an error if it can't be used.
	const auto AddModel = [&](const QString& ModelName, const QString& LDraw, int FirstLine)
	{
		if (!Progress())
			return QString::fromLatin1("The import was canceled. Nothing was imported.");

		const QString NameError = lcMcpCheckModelName(ModelName);

		if (!NameError.isEmpty())
			return NameError;

		const lcModel* ExistingModel = lcMcpFindExistingModel(ModelName);

		if (ExistingModel)
			Conflicts.append(ExistingModel->GetFileName());

		QStringList ModelWarnings; // Files of old versions can have thousands of models with the same ones.
		lcMcpTextureFilter TextureFilter(SkippedPictures);
		lcResult<QByteArray> Prepared = lcMcpPrepareLDraw(LDraw, ModelName, FirstLine, ExistingModel, &TextureFilter, ModelWarnings);

		if (!Prepared)
			return Prepared.error();

		Models.emplace_back(ModelName, std::move(Prepared.value()));

		return QString();
	};

	if (QFileInfo(Path.value()).suffix().compare(QLatin1String("io"), Qt::CaseInsensitive))
	{
		QFile File(Path.value());

		if (!File.open(QIODevice::ReadOnly) || File.size() > std::numeric_limits<int>::max())
			return lcMcpToolResult::Error(QString::fromLatin1("The file '%1' can't be read or is too large.").arg(Path.value()));

		QByteArray Document = File.readAll();

		if (File.error() != QFileDevice::NoError)
			return lcMcpToolResult::Error(QString::fromLatin1("Error reading the file '%1': %2").arg(Path.value(), File.errorString()));

		const lcResult<std::vector<lcMcpDocumentModel>> DocumentModels = lcMcpSplitDocument(Document, QFileInfo(Path.value()).fileName(), Warnings);

		if (!DocumentModels)
			return lcMcpToolResult::Error(QString::fromLatin1("%1 Nothing was imported.").arg(DocumentModels.error()));

		for (const lcMcpDocumentModel& Model : DocumentModels.value())
		{
			const QString Error = AddModel(Model.Name, QString::fromUtf8(Document.constData() + Model.Begin, Model.End - Model.Begin), Model.FirstLine);

			if (!Error.isEmpty())
				return lcMcpToolResult::Error(Error);
		}
	}
	else
	{
		lcResult<lcStudioDocument> Document = lcReadStudioFile(Path.value(), true); // The name of the main model is often the same in all of these files.

		if (!Document)
			return lcMcpToolResult::Error(Document.error());

		for (auto& [ModelName, LDraw] : Document.value().Models)
		{
			const QString Error = AddModel(ModelName, QString::fromUtf8(LDraw), 1);

			if (!Error.isEmpty())
				return lcMcpToolResult::Error(Error);

			LDraw.clear();
		}

		StudioReport = std::move(Document.value().Report);
		Warnings = StudioReport->GetWarnings();
	}

	if (!Conflicts.isEmpty() && !Arguments.value(QLatin1String("replace")).toBool())
		return lcMcpToolResult::Error(QString::fromLatin1("These models already exist: %1. Set replace to true to replace their contents if the user agrees to that. Nothing was imported.").arg(lcMcpJoinModels(Conflicts)));

	QStringList Added;
	QStringList Replaced;
	std::set<QString> Missing;
	size_t PieceCount = 0;

	for (const auto& Model : Models)
	{
		const lcModel* ExistingModel = lcMcpFindExistingModel(Model.first);

		if (ExistingModel)
			Replaced.append(ExistingModel->GetFileName());
		else
			Added.append(Model.first);
	}

	const lcResult<std::vector<lcModel*>> ModelsResult = lcMcpApplyModels(std::move(Models), Warnings, Progress);

	if (!ModelsResult)
		return lcMcpToolResult::Error(ModelsResult.error() + QLatin1String(" Nothing was imported."));

	for (const lcModel* Model : ModelsResult.value())
	{
		const std::set<QString> ModelMissing = lcMcpGetMissingPieces(Model);

		Missing.insert(ModelMissing.begin(), ModelMissing.end());
		PieceCount += Model->GetPieces().size();
	}

	QString Text = QString::fromLatin1("Imported %1 models with %2 pieces from %3\n").arg(QString::number(ModelsResult.value().size()), QString::number(PieceCount), Path.value());

	if (!Added.isEmpty())
		Text += QLatin1String("Added: ") + lcMcpJoinModels(Added) + QLatin1Char('\n');

	if (!Replaced.isEmpty())
		Text += QLatin1String("Replaced: ") + lcMcpJoinModels(Replaced) + QLatin1Char('\n');

	if (!SkippedPictures.isEmpty())
		Warnings.append(QLatin1String("the lines with these pictures were not imported, because the pictures aren't in the project: ") + lcMcpJoinModels(SkippedPictures) + QLatin1String(". The parts are there without them. Use open_project to get the pictures of the file."));

	QJsonObject Data{
		{ "added", QJsonArray::fromStringList(Added) },
		{ "replaced", QJsonArray::fromStringList(Replaced) },
		{ "pieces", static_cast<double>(PieceCount) }
	};

	Warnings += lcMcpAddMissingPieces(Missing, Data);

	if (StudioReport)
		lcMcpAddStudioReport(StudioReport.value(), Data);

	lcMcpAddWarnings(Warnings, Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}
