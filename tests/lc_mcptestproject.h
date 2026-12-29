#pragma once

#include "lc_mcpcommands.h"
#include "lc_application.h"
#include "lc_category.h"
#include "lc_library.h"
#include "lc_mainwindow.h"
#include "lc_model.h"
#include "project.h"
#include <QtTest/QtTest>

// Shared by the integration tests for the MCP tools.

// Runs the tools on a project that uses the built-in parts library, without a main window.
struct lcMcpTestProject
{
	lcMcpTestProject()
	{
		gApplication->mLibrary = Library.get();
		LibraryLoaded = Library->LoadBuiltinPieceLibrary();
	}

	~lcMcpTestProject()
	{
		gApplication->SetProject(PreviousProject);
		Current.reset();
		Library.reset();
		gApplication->mLibrary = PreviousLibrary;
		gCategories = PreviousCategories;
	}

	bool Load(const QByteArray& LDraw)
	{
		QFile File(Directory.filePath("model.mpd"));

		if (!LibraryLoaded || !File.open(QIODevice::WriteOnly) || File.write(LDraw) != LDraw.size())
			return false;

		File.close();
		Current = gApplication->CreateProject();

		if (!Current->Load(File.fileName()))
			return false;

		gApplication->SetProject(Current);
		Current->SetActiveModel(0, false);

		return true;
	}

	lcMcpToolResult Call(const char* Name, const QJsonObject& Arguments = QJsonObject())
	{
		return Commands.CallTool(Name, Arguments);
	}

	lcPiecesLibrary* PreviousLibrary = gApplication->mLibrary;
	std::shared_ptr<Project> PreviousProject = gApplication->GetProject();
	std::vector<lcLibraryCategory> PreviousCategories = gCategories;
	std::unique_ptr<lcPiecesLibrary> Library = std::make_unique<lcPiecesLibrary>(lcStudStyle::Plain, false);
	bool LibraryLoaded = false;
	QTemporaryDir Directory;
	std::shared_ptr<Project> Current;
	lcMcpCommands Commands;
};

// Runs the tools with a main window. The project belongs to the application because the tools can replace it.
struct lcMcpTestWindow
{
	~lcMcpTestWindow()
	{
		if (!Window)
			return;

		Window->RemoveAllModelTabs();
		Window.reset();
		gApplication->SetProject(nullptr);
	}

	bool Load(const QByteArray& LDraw)
	{
		if (!Test.Load(LDraw))
			return false;

		Test.Current.reset();
		Window = std::make_unique<lcMainWindow>();
		Window->CreateWidgets();
		lcGetActiveProject()->SetActiveModel(0, true);

		return true;
	}

	lcMcpToolResult Call(const char* Name, const QJsonObject& Arguments = QJsonObject())
	{
		return Test.Call(Name, Arguments);
	}

	lcMcpToolResult Edit(const QJsonArray& Ops)
	{
		return Test.Call("edit_model", { { "ops", Ops } });
	}

	QJsonArray GetPieces(const QJsonObject& Arguments = QJsonObject())
	{
		return Test.Call("get_model", Arguments).Data.toObject()["pieces"].toArray();
	}

	QJsonArray GetIds()
	{
		QJsonArray Ids;

		for (const QJsonValue Piece : GetPieces())
			Ids.append(Piece.toObject()["id"]);

		return Ids;
	}

	QString GetLDraw(const QJsonObject& Arguments = QJsonObject())
	{
		return Test.Call("get_ldraw", Arguments).Text;
	}

	lcModel* GetModel() const
	{
		return lcGetActiveProject()->GetActiveModel();
	}

	QString FilePath(const char* FileName) const
	{
		return Test.Directory.filePath(FileName);
	}

	lcMcpTestProject Test;
	std::unique_ptr<lcMainWindow> Window;
};

#define MCP_VERIFY(Result) \
do \
{ \
	const lcMcpToolResult ToolResult = Result; \
	QVERIFY2(ToolResult.Ok, qPrintable(ToolResult.Text)); \
} while (false)

#define MCP_ERROR(Result, Error) \
do \
{ \
	const lcMcpToolResult ToolResult = Result; \
	QVERIFY(!ToolResult.Ok); \
	QVERIFY2(ToolResult.Text.contains(Error), qPrintable(ToolResult.Text)); \
} while (false)

// The questions that don't block the window.
inline QList<QMessageBox*> lcMcpGetQuestions()
{
	QList<QMessageBox*> Questions;

	for (QMessageBox* const MessageBox : gMainWindow->findChildren<QMessageBox*>())
		if (MessageBox->isVisible() && !MessageBox->isModal())
			Questions.append(MessageBox);

	return Questions;
}

// Writes the file of the project like another program does.
inline bool lcMcpReplaceFile(const QString& FileName, const QByteArray& Data)
{
	QFile File(FileName);

	return File.open(QIODevice::WriteOnly) && File.write(Data) == Data.size() && File.flush();
}
