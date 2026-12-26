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

// Text that was checked, for lcMcpApplyModel().
struct lcMcpPreparedModel
{
	QByteArray LDraw;
	std::set<std::string> References; // Normalized names of the pieces.
};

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
static lcResult<lcMcpPreparedModel> lcMcpPrepareLDraw(const QString& Text, const lcModel* Existing)
{
	lcMcpPreparedModel Prepared;
	QByteArray& LDraw = Prepared.LDraw;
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

			Prepared.References.insert(lcPiecesLibrary::NormalizePieceDataName(Name.toLatin1().constData()));
		}

		LDraw += Line.toUtf8();
		LDraw += "\r\n";
	}

	return Prepared;
}

static lcModel* lcMcpFindExistingModel(const QString& Name)
{
	return lcMcpModelExists(Name) ? lcGetActiveProject()->FindPieceData(lcPiecesLibrary::NormalizePieceDataName(Name.toLatin1().constData()))->GetModel() : nullptr;
}

// Creates a model or replaces its contents.
static lcResult<lcModel*> lcMcpApplyModel(const QString& Name, const QByteArray& LDraw)
{
	const bool Exists = lcMcpModelExists(Name);
	const lcModel* PreviousActiveModel = gMainWindow->GetActiveModel();
	const lcResult<lcModel*> ModelResult = lcGetActiveProject()->SetModelLDraw(Name, LDraw);

	if (!ModelResult)
		return ModelResult;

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

	return Model;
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

	const lcModel* ExistingModel = lcMcpFindExistingModel(Name);

	if (ExistingModel && !Arguments.value(QLatin1String("replace")).toBool())
		return lcMcpToolResult::Error(QString::fromLatin1("A model named '%1' already exists. Set replace to true to replace its contents.").arg(Name));

	const lcResult<lcMcpPreparedModel> Prepared = lcMcpPrepareLDraw(Arguments.value(QLatin1String("ldraw")).toString(), ExistingModel);

	if (!Prepared)
		return lcMcpToolResult::Error(Prepared.error());

	const lcResult<lcModel*> ModelResult = lcMcpApplyModel(Name, Prepared.value().LDraw);

	if (!ModelResult)
		return lcMcpToolResult::Error(ModelResult.error());

	const lcModel* Model = ModelResult.value();
	const QString PieceCount = QString::number(Model->GetPieces().size());
	QString Text = QString::fromLatin1("%1 %2: %3 pieces, %4 steps\n").arg(ExistingModel ? QLatin1String("Replaced") : QLatin1String("Created"), Model->GetFileName(), PieceCount, QString::number(Model->GetLastStep()));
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

	lcMcpAddWarnings(lcMcpAddMissingPieces(lcMcpGetMissingPieces(Model), Data), Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}

struct lcMcpDocumentModel
{
	QString Name;
	int Begin;
	int End;
};

// Finds the models in a file, like Project::LoadLDrawDocument().
static std::vector<lcMcpDocumentModel> lcMcpSplitDocument(const QByteArray& Document, const QString& FileName, QStringList& Warnings)
{
	std::vector<lcMcpDocumentModel> Models;
	QStringList EmbeddedData;
	bool InModel = false;
	int FirstBlockEnd = -1;

	for (int Begin = 0; Begin < Document.size();)
	{
		int End = Document.indexOf('\n', Begin);
		End = End == -1 ? Document.size() : End + 1;

		int First = Begin;

		while (First < End && isspace(static_cast<unsigned char>(Document[First])))
			First++;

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

				if (FirstBlockEnd == -1)
					FirstBlockEnd = Begin;

				const QString Name = Line.section(QRegularExpression(QLatin1String("\\s+")), 2).trimmed();

				if (IsFile)
					Models.push_back({ Name, End, static_cast<int>(Document.size()) });

				if (IsData)
					EmbeddedData.append(Name);

				InModel = IsFile;
			}
		}

		Begin = End;
	}

	// A file with a single model doesn't need a name for it.
	if (Models.empty())
		Models.push_back({ FileName, 0, FirstBlockEnd == -1 ? static_cast<int>(Document.size()) : FirstBlockEnd });

	if (!EmbeddedData.isEmpty())
		Warnings.append(QLatin1String("embedded data was not imported: ") + EmbeddedData.join(QLatin1String(", ")));

	return Models;
}

// Returns the name of a model that would contain itself, or an empty string.
static std::string lcMcpFindCircularReference(const std::map<std::string, std::set<std::string>>& Models)
{
	const Project* CurrentProject = lcGetActiveProject();
	std::map<std::string, std::set<std::string>> References = Models;

	for (const std::unique_ptr<lcModel>& Model : CurrentProject->GetModels())
	{
		const std::string Name = lcPiecesLibrary::NormalizePieceDataName(Model->GetFileName().toLatin1().constData());

		if (Models.find(Name) != Models.end())
			continue;

		std::set<std::string>& ModelReferences = References[Name];

		for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
			if (!Piece->mPieceData->IsLibraryPiece())
				ModelReferences.insert(lcPiecesLibrary::NormalizePieceDataName(Piece->GetID().toLatin1().constData()));
	}

	std::map<std::string, bool> Finished;
	const std::function<std::string(const std::string&)> Visit = [&References, &Finished, &Visit](const std::string& Name)
	{
		const auto Model = References.find(Name);

		if (Model == References.end())
			return std::string();

		const auto [State, New] = Finished.emplace(Name, false);

		if (!New)
			return State->second ? std::string() : Name;

		for (const std::string& Reference : Model->second)
		{
			const std::string Circular = Visit(Reference);

			if (!Circular.empty())
				return Circular;
		}

		Finished[Name] = true;

		return std::string();
	};

	for (const auto& [Name, ModelReferences] : Models)
	{
		const std::string Circular = Visit(Name);

		if (!Circular.empty())
			return Circular;
	}

	return std::string();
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

	QFile File(Path.value());

	if (!File.open(QIODevice::ReadOnly) || File.size() > std::numeric_limits<int>::max())
		return lcMcpToolResult::Error(QString::fromLatin1("The file '%1' can't be read or is too large.").arg(Path.value()));

	QByteArray Document = File.readAll();

	if (File.error() != QFileDevice::NoError)
		return lcMcpToolResult::Error(QString::fromLatin1("Error reading the file '%1': %2").arg(Path.value(), File.errorString()));

	QStringList Warnings;
	QStringList Conflicts;
	QStringList Duplicates;
	std::vector<std::pair<QString, QByteArray>> Models;
	std::map<std::string, std::set<std::string>> References;

	// Check everything before the first change.
	for (const lcMcpDocumentModel& Model : lcMcpSplitDocument(Document, QFileInfo(Path.value()).fileName(), Warnings))
	{
		const QString NameError = lcMcpCheckModelName(Model.Name);

		if (!NameError.isEmpty())
			return lcMcpToolResult::Error(NameError);

		const std::string Name = lcPiecesLibrary::NormalizePieceDataName(Model.Name.toLatin1().constData());

		if (References.find(Name) != References.end())
		{
			Duplicates.append(Model.Name);
			continue;
		}

		const lcModel* ExistingModel = lcMcpFindExistingModel(Model.Name);

		if (ExistingModel)
			Conflicts.append(ExistingModel->GetFileName());

		lcResult<lcMcpPreparedModel> Prepared = lcMcpPrepareLDraw(QString::fromUtf8(Document.constData() + Model.Begin, Model.End - Model.Begin), ExistingModel);

		if (!Prepared)
			return lcMcpToolResult::Error(QString::fromLatin1("Model '%1': %2").arg(Model.Name, Prepared.error()));

		Models.emplace_back(Model.Name, std::move(Prepared.value().LDraw));
		References.emplace(Name, std::move(Prepared.value().References));
	}

	Document.clear();

	if (!Conflicts.isEmpty() && !Arguments.value(QLatin1String("replace")).toBool())
		return lcMcpToolResult::Error(QString::fromLatin1("These models already exist: %1. Set replace to true to replace their contents if the user agrees to that. Nothing was imported.").arg(lcMcpJoinModels(Conflicts)));

	const std::string Circular = lcMcpFindCircularReference(References);

	if (!Circular.empty())
		return lcMcpToolResult::Error(QString::fromLatin1("Model '%1' can't contain itself, directly or in one of its submodels. Nothing was imported.").arg(QString::fromStdString(Circular)));

	QStringList Added;
	QStringList Replaced;
	std::set<QString> Missing;
	size_t PieceCount = 0;

	for (auto& [Name, LDraw] : Models)
	{
		const bool Exists = lcMcpModelExists(Name);
		const lcResult<lcModel*> Model = lcMcpApplyModel(Name, LDraw);

		if (!Model)
			return lcMcpToolResult::Error(QString::fromLatin1("%1 %2 models were already imported.").arg(Model.error(), QString::number(Added.size() + Replaced.size())));

		LDraw.clear();
		(Exists ? Replaced : Added).append(Model.value()->GetFileName());
		PieceCount += Model.value()->GetPieces().size();
	}

	// A model can use one that is after it in the file.
	for (const auto& Imported : Models)
	{
		const std::set<QString> ModelMissing = lcMcpGetMissingPieces(lcMcpFindExistingModel(Imported.first));

		Missing.insert(ModelMissing.begin(), ModelMissing.end());
	}

	QString Text = QString::fromLatin1("Imported %1 models with %2 pieces from %3\n").arg(QString::number(Models.size()), QString::number(PieceCount), Path.value());

	if (!Added.isEmpty())
		Text += QLatin1String("Added: ") + lcMcpJoinModels(Added) + QLatin1Char('\n');

	if (!Replaced.isEmpty())
		Text += QLatin1String("Replaced: ") + lcMcpJoinModels(Replaced) + QLatin1Char('\n');

	if (!Duplicates.isEmpty())
		Warnings.append(QLatin1String("only the first model with each of these names was imported: ") + lcMcpJoinModels(Duplicates));

	QJsonObject Data{
		{ "added", QJsonArray::fromStringList(Added) },
		{ "replaced", QJsonArray::fromStringList(Replaced) },
		{ "pieces", static_cast<double>(PieceCount) }
	};

	Warnings += lcMcpAddMissingPieces(Missing, Data);
	lcMcpAddWarnings(Warnings, Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}
