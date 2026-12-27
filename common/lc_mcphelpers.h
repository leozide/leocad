#pragma once

#include "lc_mcpcommands.h"
#include "lc_bricklink.h"
#include "lc_model.h"
#include "lc_studioimport.h"
#include "piece.h"

// Shared by the files that implement the tools, not used by other code.

constexpr int LC_MCP_SEARCH_DEFAULT_LIMIT = 50;
constexpr int LC_MCP_PIECES_DEFAULT_LIMIT = 500;
constexpr int LC_MCP_CHECK_DEFAULT_LIMIT = 20;
constexpr int LC_MCP_CHECK_MAX_LIMIT = 1000;
constexpr int LC_MCP_CONNECTORS_DEFAULT_LIMIT = 100;
constexpr int LC_MCP_CONNECTORS_MAX_LIMIT = 1000;
constexpr int LC_MCP_MAX_NEW_STEPS = 10000; // Number of steps that a single call can add after the last one.
constexpr double LC_MCP_MAX_POSITION = 10000000.0; // There is no useful precision left in larger numbers.
constexpr double LC_MCP_MAX_SCALE = 10000.0;
constexpr int LC_MCP_SETS_DEFAULT_LIMIT = 50;
constexpr int LC_MCP_SETS_MAX_LIMIT = 500;
constexpr int LC_MCP_STEPS_DEFAULT_LIMIT = 100;
constexpr int LC_MCP_STEPS_MAX_LIMIT = 1000;
constexpr int LC_MCP_STEPS_MAX_NOTES = 200; // Pieces and models that are listed by a suggestion, the counts include all of them.
constexpr int LC_MCP_INSTRUCTIONS_DEFAULT_LIMIT = 50;
constexpr int LC_MCP_INSTRUCTIONS_MAX_LIMIT = 200;
constexpr int LC_MCP_INSTRUCTIONS_DEFAULT_WIDTH = 800;
constexpr int LC_MCP_INSTRUCTIONS_MIN_WIDTH = 200;
constexpr int LC_MCP_INSTRUCTIONS_MAX_WIDTH = 2048;
constexpr size_t LC_MCP_INSTRUCTIONS_MAX_ISSUES = 20;
constexpr size_t LC_MCP_INSTRUCTIONS_MAX_STEP_PIECES = 20; // More of them in one step are probably a mistake.
constexpr int LC_MCP_MAX_PICTURE_SIZE = 2 * 1024 * 1024; // The Base64 text has to fit in a message.
constexpr int LC_MCP_MAX_ISSUES = 100;
constexpr int LC_MCP_MAX_ISSUE_PIECES = 20;
constexpr int LC_MCP_SNAPSHOT_DEFAULT_WIDTH = 800;
constexpr int LC_MCP_SNAPSHOT_DEFAULT_HEIGHT = 600;
constexpr int LC_MCP_SNAPSHOT_EDGE_PIXELS = 25; // Edge lines cover the colors of a model if it has fewer pixels for each part.

// Uses the same precision as LDraw files.
double lcMcpRound(float Value, int Precision);

template<size_t Size>
QJsonArray lcMcpFloatsToJson(const std::array<float, Size>& Values, int Precision)
{
	QJsonArray Array;

	for (float Value : Values)
		Array.append(lcMcpRound(Value, Precision));

	return Array;
}

template<size_t Size>
QString lcMcpFloatsToText(const std::array<float, Size>& Values, int Precision)
{
	QStringList List;

	for (float Value : Values)
		List.append(QString::number(lcMcpRound(Value, Precision), 'g', 12));

	return List.join(QLatin1Char(' '));
}

bool lcMcpIsSingular(const lcMatrix33& Matrix);
QString lcMcpNormalizeColorName(const QString& Name);

// Direct colors are returned as #RRGGBB, other ones as their code.
QJsonValue lcMcpColorToJson(quint32 Code);
QString lcMcpColorToText(quint32 Code);
lcModel* lcMcpGetPieceDataModel(const lcPieceData* PieceData);
QStringList lcMcpGetModelExtensions();

// Names of the types of connectors.
QJsonArray lcMcpGetConnectorTypes();

// Returns true if a text can't be a part of a line in a file. Other programs can use more characters than LDraw as the end of a line.
bool lcMcpHasControlCharacters(const QString& Text);

// Returns an error if a model can't be created or replaced with this name.
QString lcMcpCheckModelName(const QString& Name);

// Updates the main window after a function that creates models or replaces their contents.
lcResult<std::vector<lcModel*>> lcMcpApplyModelChange(const std::function<lcResult<std::vector<lcModel*>>()>& Change);

// Returns an error if the name of a part in LDraw text could refer to a file outside of the library and the project.
QString lcMcpCheckReference(const QString& Name);

// Returns an error if a step is more than one after the last step of the model and it's not the one that is shown.
QString lcMcpCheckStep(const lcModel* Model, lcStep Step);

// These return an error if the tools can't read a file with this path, or can't write it.
QString lcMcpCheckPath(const QString& Path, const QStringList& Extensions);
QString lcMcpCheckOutputPath(const QString& Path, const QStringList& Extensions, bool Overwrite);

// Returns the file that a link leads to, or the path with the links to its folders resolved.
QString lcMcpResolveLinks(const QString& Path);

QString lcMcpMakeUnknownModelsWarning(const QStringList& Names);

// Names of the pieces that are only shown as a placeholder, because they are not in the library or in the project.
std::set<QString> lcMcpGetMissingPieces(const lcModel* Model);

// These add the same information to the text and to the data of a result.
void lcMcpAddBoundingBox(const lcBoundingBox& Box, QString& Text, QJsonObject& Data);
QJsonArray lcMcpAddModels(const Project* CurrentProject, QString& Text);
void lcMcpAddWantedList(const lcBrickLinkReport& Report, QString& Text, QJsonObject& Data);
void lcMcpAddStudioReport(const lcStudioImportReport& Report, QJsonObject& Data);
// Adds how many rotations of steps were removed from a model that had more of them before.
void lcMcpAddRemovedRotations(const lcModel* Model, size_t PreviousCount, QStringList& Warnings, QJsonObject& Data);
void lcMcpAddWarnings(const QStringList& Warnings, QString& Text, QJsonObject& Data);

// Updates the parts of the interface that a change to a model leaves out if the model isn't the one that the user is looking at.
void lcMcpModelChanged(lcModel* Model);

// Finds the pieces in a list of ids, without duplicates.
class lcMcpPieceLookup
{
public:
	explicit lcMcpPieceLookup(const lcModel* Model)
		: mPieces(Model->GetPieceList())
	{
	}

	lcResult<std::vector<lcPiece*>> FindPieces(const QJsonArray& Ids) const
	{
		std::vector<lcPiece*> Pieces;
		std::unordered_set<const lcPiece*> Found;

		for (const QJsonValue Id : Ids)
		{
			// JSON numbers can be larger than any id, or have a fraction.
			const double Number = Id.toDouble();
			const uint32_t PieceId = Number >= 0.0 && Number <= std::numeric_limits<uint32_t>::max() ? static_cast<uint32_t>(Number) : 0;
			lcPiece* Piece = static_cast<double>(PieceId) == Number ? mPieces.Find(PieceId) : nullptr;

			if (!Piece)
				return lcUnexpected(QString::fromLatin1("there is no piece with the id %1 in the model").arg(QString::number(Number, 'f', 0)));

			if (mRemoved.find(Piece) != mRemoved.end())
				return lcUnexpected(QString::fromLatin1("piece %1 was removed by an earlier op").arg(QString::number(Number, 'f', 0)));

			if (Found.insert(Piece).second)
				Pieces.push_back(Piece);
		}

		return Pieces;
	}

	void SetRemoved(const std::vector<lcPiece*>& Pieces)
	{
		mRemoved.insert(Pieces.begin(), Pieces.end());
	}

protected:
	const lcPieceList& mPieces;
	std::unordered_set<const lcPiece*> mRemoved;
};
