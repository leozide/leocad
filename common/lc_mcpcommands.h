#pragma once

#include "lc_math.h"
#include "lc_mcpprotocol.h"
#include "lc_result.h"

// Placement in LDraw units and axes (x right, y down, z back), with the numbers in the order used by LDraw type 1 lines.
struct lcMcpTransform
{
	std::array<float, 3> Position; // x y z
	std::array<float, 9> Rotation; // a b c d e f g h i, row-major.
};

lcMcpTransform lcMcpTransformFromMatrix(const lcMatrix44& Matrix);
lcMatrix44 lcMcpMatrixFromTransform(const lcMcpTransform& Transform);

// Converts an LDraw color code, a color name or a direct color as #RRGGBB to a color index, without adding unknown codes to the color list.
lcResult<int> lcMcpParseColor(const QJsonValue& Value);

// Finds a library part or a model of the project by file name, with or without the .dat extension. Never looks for files.
// Placeholders for missing parts and files outside of the project are not returned.
lcPieceData* lcMcpFindPieceData(const QString& Name, Project* CurrentProject);

class lcMcpCommands;
struct lcMirrorResult;

// What a tool uses, which decides when it has to wait for the user.
enum class lcMcpAccess
{
	Read, // Leaves the project, the window and files alone.
	WriteFiles, // Reads the project and writes files.
	Change // Changes the project or what the window shows.
};

enum class lcMcpBusyReason
{
	Exporting, // The models are used for files or for the printer.
	Dialog,
	Progress, // LeoCAD itself is working on something and shows how far it is.
	NoProject,
	NoWindow,
	Mouse,
	Menu,
	Editing
};

// Why the tools can't change the project at the moment.
struct lcMcpBusyState
{
	lcMcpBusyReason Reason;
	QString Message;
	QString Dialog; // The title of the window that the user has to close, or the text of a message without one.
};

struct lcMcpCommand
{
	QString Name;
	QString Title;
	QString Description;
	QJsonObject InputSchema;
	lcMcpAccess Access;
	bool Destructive; // Can discard existing work, only meaningful if the command doesn't only read.
	lcMcpToolResult (lcMcpCommands::*Handler)(const QJsonObject& Arguments);
	lcMcpAccess (*GetCallAccess)(const QJsonObject& Arguments) = nullptr; // For a tool that uses less with some arguments.

	bool IsReadOnly() const
	{
		return Access == lcMcpAccess::Read;
	}
};

// Lets the tools change the project while a modal dialog is open, also while it shows another one. The dialog must not keep pointers into the project while its
// event loop runs, and has to look at the project again before it uses the result.
void lcMcpSetIndependentDialog(QDialog* Dialog);

// Tools that work on the active project. Must be used from the GUI thread; handlers never show dialogs and never process events.
// The event loop of a dialog or a menu also delivers calls, so the tools that only read can run in the middle of another function that waits for the user.
// They have to leave everything as it was. The other tools require a main window, and fail while the user is in the middle of a change or while a modal dialog
// is open that isn't independent of the project.
class lcMcpCommands : public lcMcpToolProvider
{
public:
	lcMcpCommands();

	lcMcpCommands(const lcMcpCommands&) = delete;
	lcMcpCommands& operator=(const lcMcpCommands&) = delete;

	QJsonArray ListTools() const override;
	bool HasTool(const QString& Name) const override;
	lcMcpToolResult CallTool(const QString& Name, const QJsonObject& Arguments) override;

	const lcMcpCommand* FindCommand(const QString& Name) const;

	// Describes the server to the client, sent in the initialize response.
	static QString GetInstructions();

protected:
	// Returns the model named in the "model" argument, or the active model if there isn't one.
	static lcResult<lcModel*> GetModelArgument(const QJsonObject& Arguments);

	// Returns the path of the LDraw file in the "path" argument if the tools are allowed to read it.
	static lcResult<QString> GetInputPath(const QJsonObject& Arguments);

	// Returns the reason why the project can't be changed at the moment, or nothing.
	static std::optional<lcMcpBusyState> GetBusyState();

	// The same for a modal dialog, which is the only thing that matters without a window. Also returns the ones that the tools can ignore.
	static std::optional<lcMcpBusyState> GetDialogState();

	// Returns true if all modal dialogs that are open are independent of the project, or were opened by one that is.
	static bool AreDialogsIndependent();

	// Ends the edits of properties that the user started without changing something yet. Must be called after the check, which only lets these pass.
	static void EndUnchangedEdits();

	// Adds the state of the user interface to the result of get_project.
	static void AddState(QString& Text, QJsonObject& Data);

	// Returns true if a mouse button is held down and it's not only the leftover of a release that was sent to another program.
	static bool IsMouseBusy(Qt::MouseButtons Buttons, const QPoint& Position, int Timeout);

	// Returns how long to believe that a button is held down while the mouse doesn't move, in milliseconds.
	static int GetMouseTimeout(bool PointerInWindow);

	static lcResult<std::vector<lcPiece*>> ApplyOps(lcModel* Model, const QJsonArray& Ops, const QString& Description, lcMirrorResult* MirrorResult, QStringList& Warnings);

	lcMcpToolResult SearchParts(const QJsonObject& Arguments);
	lcMcpToolResult GetPart(const QJsonObject& Arguments);
	lcMcpToolResult FindSets(const QJsonObject& Arguments);
	lcMcpToolResult ListColors(const QJsonObject& Arguments);
	lcMcpToolResult GetProject(const QJsonObject& Arguments);
	lcMcpToolResult ListModels(const QJsonObject& Arguments);
	lcMcpToolResult GetModel(const QJsonObject& Arguments);
	lcMcpToolResult GetLDraw(const QJsonObject& Arguments);
	lcMcpToolResult GetPartsList(const QJsonObject& Arguments);
	lcMcpToolResult CheckModel(const QJsonObject& Arguments);
	lcMcpToolResult ListConnectors(const QJsonObject& Arguments);
	lcMcpToolResult GetSnapshot(const QJsonObject& Arguments);

	lcMcpToolResult NewProject(const QJsonObject& Arguments);
	lcMcpToolResult OpenProject(const QJsonObject& Arguments);
	lcMcpToolResult SaveProject(const QJsonObject& Arguments);
	lcMcpToolResult Export(const QJsonObject& Arguments);
	lcMcpToolResult SetActiveModel(const QJsonObject& Arguments);
	lcMcpToolResult AddModel(const QJsonObject& Arguments);
	lcMcpToolResult PutModel(const QJsonObject& Arguments);
	lcMcpToolResult ImportModels(const QJsonObject& Arguments);
	lcMcpToolResult ListPartFaces(const QJsonObject& Arguments);
	lcMcpToolResult DecoratePart(const QJsonObject& Arguments);
	lcMcpToolResult RemoveDecoratedPart(const QJsonObject& Arguments);
	lcMcpToolResult EditModel(const QJsonObject& Arguments);
	lcMcpToolResult Attach(const QJsonObject& Arguments);
	lcMcpToolResult Select(const QJsonObject& Arguments);
	lcMcpToolResult SetStep(const QJsonObject& Arguments);
	lcMcpToolResult InsertStep(const QJsonObject& Arguments);
	lcMcpToolResult RemoveStep(const QJsonObject& Arguments);
	lcMcpToolResult SuggestSteps(const QJsonObject& Arguments);
	lcMcpToolResult GetInstructionsPages(const QJsonObject& Arguments);
	lcMcpToolResult GetInstructionsPage(const QJsonObject& Arguments);
	lcMcpToolResult EditInstructions(const QJsonObject& Arguments);
	lcMcpToolResult ExportInstructions(const QJsonObject& Arguments);
	lcMcpToolResult Undo(const QJsonObject& Arguments);
	lcMcpToolResult Redo(const QJsonObject& Arguments);

	std::vector<lcMcpCommand> mCommands;
	QString mRunningTool; // Empty if there is none.
	qint64 mMaxInstructionsTime = 300000; // The same for an export of the pages.
	qint64 mMaxCheckTime = 300000; // In milliseconds, LeoCAD can't do anything else during a check.
};
