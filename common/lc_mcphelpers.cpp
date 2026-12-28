#include "lc_global.h"
#include "lc_mcphelpers.h"
#include "lc_application.h"
#include "lc_colors.h"
#include "lc_library.h"
#include "lc_mainwindow.h"
#include "lc_piecedata.h"
#include "lc_qutils.h"
#include "project.h"

lcMcpTransform lcMcpTransformFromMatrix(const lcMatrix44& Matrix)
{
	// Same conversion as lcPiece::SaveLDraw().
	const float* Floats = Matrix.GetFloats();

	return lcMcpTransform{
		{ Floats[12], -Floats[14], Floats[13] },
		{ Floats[0], -Floats[8], Floats[4], -Floats[2], Floats[10], -Floats[6], Floats[1], -Floats[9], Floats[5] }
	};
}

lcMatrix44 lcMcpMatrixFromTransform(const lcMcpTransform& Transform)
{
	// Same conversion as lcModel::LoadLDraw().
	const std::array<float, 3>& Position = Transform.Position;
	const std::array<float, 9>& Rotation = Transform.Rotation;

	return lcMatrix44(lcVector4(Rotation[0], Rotation[6], -Rotation[3], 0.0f), lcVector4(Rotation[2], Rotation[8], -Rotation[5], 0.0f),
	                  lcVector4(-Rotation[1], -Rotation[7], Rotation[4], 0.0f), lcVector4(Position[0], Position[2], -Position[1], 1.0f));
}

bool lcMcpIsSingular(const lcMatrix33& Matrix)
{
	const float Scale[3] = { lcLength(Matrix[0]), lcLength(Matrix[1]), lcLength(Matrix[2]) };

	// Files don't have enough digits for smaller numbers.
	if (!(Scale[0] >= 0.000001f && Scale[1] >= 0.000001f && Scale[2] >= 0.000001f))
		return true;

	return !(fabsf(lcDot(lcCross(Matrix[0] / Scale[0], Matrix[1] / Scale[1]), Matrix[2] / Scale[2])) >= 0.000001f);
}

QString lcMcpNormalizeColorName(const QString& Name)
{
	QString Normalized = Name.toLower();

	Normalized.replace(QLatin1Char('_'), QLatin1Char(' '));
	Normalized.replace(QLatin1String("gray"), QLatin1String("grey"));
	Normalized.replace(QLatin1String("color"), QLatin1String("colour"));

	return Normalized.simplified();
}

lcResult<int> lcMcpParseColor(const QJsonValue& Value)
{
	bool IsCode = false;
	double Code = 0.0;

	if (Value.isDouble())
	{
		Code = Value.toDouble();
		IsCode = true;
	}
	else if (Value.isString())
	{
		const QString Text = Value.toString().trimmed();

		if (Text.startsWith(QLatin1Char('#')))
		{
			const quint32 Color = Text.mid(1).toUInt(&IsCode, 16);

			if (!IsCode || !QRegularExpression(QLatin1String("^#[0-9a-fA-F]{6}$")).match(Text).hasMatch())
				return lcUnexpected(QString::fromLatin1("Invalid color '%1', a direct color must have six hexadecimal digits like #FF8000.").arg(Text));

			Code = LC_COLOR_LDRAW_DIRECT | Color;
		}
		else
			Code = Text.toUInt(&IsCode, Text.startsWith(QLatin1String("0x"), Qt::CaseInsensitive) ? 16 : 10);
	}
	else
		return lcUnexpected(QLatin1String("A color must be an LDraw color code, a color name or a direct color like #FF8000."));

	if (IsCode && Code >= 0.0 && Code <= 4294967295.0 && std::floor(Code) == Code && lcIsDirectColor(static_cast<quint32>(Code)))
		return lcGetColorIndex(static_cast<quint32>(Code));

	const QString Name = IsCode ? QString() : lcMcpNormalizeColorName(Value.toString());

	for (size_t ColorIndex = 0; ColorIndex < gColorList.size(); ColorIndex++)
	{
		const lcColor& Color = gColorList[ColorIndex];

		if (Color.Code == LC_COLOR_NOCOLOR)
			continue;

		if (IsCode ? static_cast<double>(Color.Code) == Code : lcMcpNormalizeColorName(QString::fromLatin1(Color.Name)) == Name)
			return static_cast<int>(ColorIndex);
	}

	return lcUnexpected(QString::fromLatin1("Unknown color '%1', use list_colors to find the available colors.").arg(Value.toVariant().toString()));
}

lcPieceData* lcMcpFindPieceData(const QString& Name, Project* CurrentProject)
{
	lcPiecesLibrary* Library = lcGetPiecesLibrary();

	if (!Library)
		return nullptr;

	for (const QString& FileName : { Name, Name + QLatin1String(".dat") })
	{
		lcPieceData* PieceData = Library->FindPieceData(FileName.toLatin1().constData(), CurrentProject);

		if (PieceData && (PieceData->IsLibraryPiece() || PieceData->IsModel()))
			return PieceData;
	}

	return nullptr;
}

lcModel* lcMcpGetPieceDataModel(const lcPieceData* PieceData)
{
	if (PieceData->IsModel())
		return PieceData->GetModel();

	if (PieceData->IsProject())
		return PieceData->GetProject()->GetMainModel();

	return nullptr;
}

double lcMcpRound(float Value, int Precision)
{
	const double Rounded = lcFormatValue(Value, Precision).toDouble();

	return Rounded == 0.0 ? 0.0 : Rounded; // Remove the sign from negative zeros.
}

static bool lcMcpIsBoundingBoxValid(const lcBoundingBox& Box)
{
	return Box.Min.x <= Box.Max.x && Box.Min.y <= Box.Max.y && Box.Min.z <= Box.Max.z;
}

void lcMcpAddBoundingBox(const lcBoundingBox& Box, QString& Text, QJsonObject& Data)
{
	if (!lcMcpIsBoundingBoxValid(Box))
	{
		Text += QLatin1String("Bounding box: empty\n");
		Data.insert(QLatin1String("bounding_box"), QJsonValue::Null);
		return;
	}

	const std::array<float, 3> Min = { Box.Min.x, -Box.Max.z, Box.Min.y };
	const std::array<float, 3> Max = { Box.Max.x, -Box.Min.z, Box.Max.y };
	const std::array<float, 3> Size = { Max[0] - Min[0], Max[1] - Min[1], Max[2] - Min[2] };

	Text += QString::fromLatin1("Bounding box in LDU (x y z): min %1, max %2, size %3\n").arg(lcMcpFloatsToText(Min, 4), lcMcpFloatsToText(Max, 4), lcMcpFloatsToText(Size, 4));
	Data.insert(QLatin1String("bounding_box"), QJsonObject{ { "min", lcMcpFloatsToJson(Min, 4) }, { "max", lcMcpFloatsToJson(Max, 4) }, { "size", lcMcpFloatsToJson(Size, 4) } });
}

QStringList lcMcpGetModelExtensions()
{
	return { QLatin1String("ldr"), QLatin1String("mpd"), QLatin1String("dat") };
}

bool lcMcpHasControlCharacters(const QString& Text)
{
	return std::any_of(Text.begin(), Text.end(), [](QChar Character)
	{
		const QChar::Category Category = Character.category();

		return Category == QChar::Other_Control || Category == QChar::Separator_Line || Category == QChar::Separator_Paragraph;
	});
}

QString lcMcpCheckStep(const lcModel* Model, lcStep Step)
{
	const lcStep LastStep = Model->GetLastStep();

	if (Step <= LastStep || Step - LastStep == 1 || Step <= Model->GetCurrentStep())
		return QString();

	return QString::fromLatin1("Step %1 is too far after the last step of %2, which is %3.").arg(QString::number(Step), Model->GetFileName(), QString::number(LastStep));
}

QString lcMcpMakeUnknownModelsWarning(const QStringList& Names)
{
	return QLatin1String("these models are not in the project yet, they are shown as a placeholder until they are created with put_model: ") + Names.join(QLatin1String(", "));
}

std::set<QString> lcMcpGetMissingPieces(const lcModel* Model)
{
	std::set<QString> Missing;

	for (const std::unique_ptr<lcPiece>& Piece : Model->GetPieces())
		if (Piece->mPieceData->mState == lcAssetState::Failed && !lcMcpGetPieceDataModel(Piece->mPieceData.Get()))
			Missing.insert(Piece->GetID());

	return Missing;
}

void lcMcpAddRemovedRotations(const lcModel* Model, size_t PreviousCount, QStringList& Warnings, QJsonObject& Data)
{
	const size_t Count = Model->GetStepRotationCount();
	const size_t RemovedCount = PreviousCount > Count ? PreviousCount - Count : 0;

	if (RemovedCount)
		Warnings.append(QString::fromLatin1("%1 rotation steps (ROTSTEP) were removed, because none of their pieces are left or their step was joined with another one").arg(RemovedCount));

	Data.insert(QLatin1String("removed_rotations"), static_cast<double>(RemovedCount));
}

void lcMcpAddWarnings(const QStringList& Warnings, QString& Text, QJsonObject& Data)
{
	for (const QString& Warning : Warnings)
		Text += QLatin1String("Warning: ") + Warning + QLatin1Char('\n');

	Data.insert(QLatin1String("warnings"), QJsonArray::fromStringList(Warnings));
}

void lcMcpModelChanged(lcModel* Model)
{
	if (!Model->IsActive())
		Model->SetActive(false);

	const lcModel* ActiveModel = gMainWindow->GetActiveModel();

	if (ActiveModel && ActiveModel != Model)
		gMainWindow->UpdateUndoRedo(ActiveModel->GetUndoDescription(), ActiveModel->GetRedoDescription());

	gMainWindow->ScheduleAssetUpdate();
}

QJsonArray lcMcpAddModels(const Project* CurrentProject, QString& Text)
{
	const std::vector<lcModel*> UnusedParts = CurrentProject->GetUnusedDecoratedParts();
	QJsonArray Models;

	for (const std::unique_ptr<lcModel>& Model : CurrentProject->GetModels())
	{
		const bool Main = Model.get() == CurrentProject->GetMainModel();
		const bool Active = Model.get() == CurrentProject->GetActiveModel();
		const QString Name = Model->GetFileName();
		const QString Description = Model->GetProperties().mDescription;

		Text += Name + QString::fromLatin1(" | %1 pieces | %2 steps").arg(QString::number(Model->GetPieces().size()), QString::number(Model->GetStepCount()));

		if (!Description.isEmpty())
			Text += QLatin1String(" | ") + Description;

		if (Model->IsInlinePart())
			Text += QLatin1String(" | drawn part");

		const bool Unused = std::find(UnusedParts.begin(), UnusedParts.end(), Model.get()) != UnusedParts.end();

		if (Unused)
			Text += QLatin1String(" | no piece uses it, not saved");

		if (Main)
			Text += QLatin1String(" | main");

		if (Active)
			Text += QLatin1String(" | active");

		Text += QLatin1Char('\n');

		QJsonObject Entry{
			{ "name", Name },
			{ "description", Description },
			{ "pieces", static_cast<double>(Model->GetPieces().size()) },
			{ "steps", static_cast<double>(Model->GetStepCount()) },
			{ "main", Main },
			{ "active", Active }
		};

		if (Model->IsInlinePart())
			Entry.insert(QLatin1String("inline_part"), true);

		if (Unused)
			Entry.insert(QLatin1String("not_saved"), true);

		Models.append(Entry);
	}

	return Models;
}

QString lcMcpCheckPath(const QString& Path, const QStringList& Extensions)
{
	// Qt also treats the resources in the executable as absolute paths.
	if (!QDir::isAbsolutePath(Path) || Path.startsWith(QLatin1Char(':')) || Path.startsWith(QLatin1String("qrc:")))
		return QString::fromLatin1("'%1' is not an absolute path.").arg(Path);

	if (std::any_of(Path.begin(), Path.end(), [](QChar Character) { return Character.unicode() < 32; }))
		return QLatin1String("The path contains control characters.");

	const QFileInfo FileInfo(Path);

	if (FileInfo.isDir())
		return QString::fromLatin1("'%1' is a directory.").arg(Path);

	if (!Extensions.contains(FileInfo.suffix(), Qt::CaseInsensitive))
		return QString::fromLatin1("The file name in '%1' must have the extension .%2.").arg(Path, Extensions.join(QLatin1String(" or .")));

	// A link must not give access to other types of files. Links to directories don't matter because the name in the path is the one of the file.
	if (FileInfo.isSymLink() && !Extensions.contains(QFileInfo(FileInfo.canonicalFilePath()).suffix(), Qt::CaseInsensitive))
		return QString::fromLatin1("'%1' is a link to a missing file, or to one that doesn't have the extension .%2.").arg(Path, Extensions.join(QLatin1String(" or .")));

	return QString();
}

QString lcMcpResolveLinks(const QString& Path)
{
	const QFileInfo FileInfo(Path);

	if (FileInfo.isSymLink())
		return FileInfo.canonicalFilePath();

	return QDir(QFileInfo(FileInfo.absolutePath()).canonicalFilePath()).filePath(FileInfo.fileName());
}

QString lcMcpCheckOutputPath(const QString& Path, const QStringList& Extensions, bool Overwrite)
{
	const QString Error = lcMcpCheckPath(Path, Extensions);

	if (!Error.isEmpty())
		return Error;

	const QFileInfo FileInfo(Path);

	if (!QFileInfo(FileInfo.absolutePath()).isDir())
		return QString::fromLatin1("The directory '%1' does not exist.").arg(FileInfo.absolutePath());

	if (!FileInfo.exists() && !FileInfo.isSymLink())
		return QString();

	if (!FileInfo.isFile())
		return QString::fromLatin1("'%1' is not a regular file.").arg(Path);

	if (!Overwrite)
		return QString::fromLatin1("The file '%1' already exists. Set overwrite to true to replace it if the user agrees to that.").arg(Path);

	return QString();
}
