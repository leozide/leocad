#include "lc_global.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_application.h"
#include "lc_exportfolder.h"
#include "lc_instructionsdialog.h"
#include "lc_mainwindow.h"
#include "lc_model.h"
#include "project.h"

void lcMcpCommands::AddState(QString& Text, QJsonObject& Data) const
{
	const auto GetReason = [](lcMcpBusyReason Reason)
	{
		switch (Reason)
		{
		case lcMcpBusyReason::Exporting:
			return QLatin1String("exporting");

		case lcMcpBusyReason::Dialog:
			return QLatin1String("dialog");

		case lcMcpBusyReason::Progress:
			return QLatin1String("progress");

		case lcMcpBusyReason::NoProject:
			return QLatin1String("no_project");

		case lcMcpBusyReason::NoWindow:
			return QLatin1String("no_window");

		case lcMcpBusyReason::Mouse:
			return QLatin1String("mouse");

		case lcMcpBusyReason::Menu:
			return QLatin1String("menu");

		case lcMcpBusyReason::Tool:
			return QLatin1String("tool");

		case lcMcpBusyReason::Editing:
			break;
		}

		return QLatin1String("editing");
	};

	// The same check as the one of the other tools, so that both always agree.
	const std::optional<lcMcpBusyState> BusyState = mTask ? GetToolState(mTaskName, mTaskTimer) : GetBusyState();
	const QLatin1String Window(!gMainWindow ? "none" : gMainWindow->isMinimized() ? "minimized" : gMainWindow->isVisible() ? "open" : "hidden");
	QJsonObject State{ { "accepts_changes", !BusyState }, { "window", Window } };

	const lcInstructionsDialog* const InstructionsWindow = gMainWindow ? gMainWindow->GetInstructionsWindow() : nullptr;

	if (InstructionsWindow)
		State.insert(QLatin1String("instructions_window"), QLatin1String(InstructionsWindow->IsExporting() ? "exporting" : InstructionsWindow->isMinimized() ? "minimized" : "open"));

	if (BusyState)
	{
		State.insert(QLatin1String("reason"), GetReason(BusyState->Reason));
		State.insert(QLatin1String("message"), BusyState->Message);

		if (!BusyState->Dialog.isEmpty())
			State.insert(QLatin1String("dialog"), BusyState->Dialog);

		if (mTask)
			State.insert(QLatin1String("tool"), GetToolData(mTaskName, mTaskTimer));

		Text += QLatin1String("Can't be changed at the moment: ") + BusyState->Message + QLatin1Char('\n');
	}
	else if (const std::optional<lcMcpBusyState> DialogState = GetDialogState())
	{
		State.insert(QLatin1String("dialog"), DialogState->Dialog);
		Text += QString::fromLatin1("The window '%1' is open in LeoCAD. The project can be changed, but the user can't use the main window, also not to undo something, before it's closed.\n").arg(DialogState->Dialog);
	}

	Data.insert(QLatin1String("state"), State);
}

lcMcpToolResult lcMcpCommands::GetProject(const QJsonObject& Arguments)
{
	Q_UNUSED(Arguments);

	const lcResult<lcModel*> ActiveModel = GetModelArgument(QJsonObject());

	if (!ActiveModel)
		return lcMcpToolResult::Error(ActiveModel.error());

	const Project* CurrentProject = lcGetActiveProject();
	const QString FileName = CurrentProject->GetFileName();
	const QString ActiveName = ActiveModel.value()->GetFileName();
	const lcStep CurrentStep = ActiveModel.value()->GetCurrentStep();
	const bool Modified = CurrentProject->IsModified();
	const bool HasEdits = CurrentProject->HasEdits();

	QString Text = QLatin1String("Project: ") + CurrentProject->GetTitle() + QLatin1Char('\n');

	Text += QLatin1String("File: ") + (FileName.isEmpty() ? QString::fromLatin1("never saved") : FileName) + QLatin1Char('\n');
	Text += QLatin1String("Unsaved changes: ") + (Modified ? QLatin1String("yes") : QLatin1String("no"));
	Text += QLatin1String(Modified && !HasEdits ? ", but only because another program changed the file. Nothing was changed in LeoCAD since it was opened or saved.\n" : "\n");
	Text += QLatin1String("Active model: ") + ActiveName + QString::fromLatin1(", at step %1 of %2\n").arg(QString::number(CurrentStep), QString::number(ActiveModel.value()->GetStepCount()));

	if (CurrentProject->IsFileChangePending())
		Text += QLatin1String("Another program changed the file since it was opened. The user is asked if it should be opened again, which discards the changes in LeoCAD.\n");

	QJsonObject Data;
	AddState(Text, Data);

	const QStringList RecoveryFiles = lcApplication::GetMcpRecoveryFiles();

	if (!RecoveryFiles.isEmpty())
		Text += QString::fromLatin1("Unsaved work of an earlier session was saved to %1. Tell the user about it. Open it with open_project if the user wants that, and then save it to another file with save_project.\n").arg(RecoveryFiles.first());

	Text += QLatin1String("\nModels:\n");

	const QJsonArray Models = lcMcpAddModels(CurrentProject, Text);

	Data.insert(QLatin1String("recovery_files"), QJsonArray::fromStringList(RecoveryFiles));
	Data.insert(QLatin1String("title"), CurrentProject->GetTitle());
	Data.insert(QLatin1String("file"), FileName.isEmpty() ? QJsonValue() : QJsonValue(FileName));
	Data.insert(QLatin1String("modified"), Modified);

	if (Modified)
		Data.insert(QLatin1String("modified_reason"), QLatin1String(HasEdits ? "edits" : "file_changed"));

	Data.insert(QLatin1String("file_changed"), CurrentProject->IsFileChangePending());
	Data.insert(QLatin1String("active_model"), ActiveName);
	Data.insert(QLatin1String("current_step"), static_cast<double>(CurrentStep));
	Data.insert(QLatin1String("models"), Models);

	return lcMcpToolResult::Success(Text, Data);
}

lcMcpToolResult lcMcpCommands::NewProject(const QJsonObject& Arguments)
{
	if (lcGetActiveProject()->IsModified() && !Arguments.value(QLatin1String("discard_changes")).toBool())
		return lcMcpToolResult::Error(QLatin1String("The open project has unsaved changes. Save it with save_project, or set discard_changes to true if the user agrees to lose them."));

	gApplication->SetProject(gApplication->CreateProject());

	return GetProject(QJsonObject());
}

lcResult<QString> lcMcpCommands::GetInputPath(const QJsonObject& Arguments)
{
	const QString Path = QDir::cleanPath(Arguments.value(QLatin1String("path")).toString());
	const QString PathError = lcMcpCheckPath(Path, lcMcpGetModelExtensions() + QStringList(QLatin1String("io")));

	if (!PathError.isEmpty())
		return lcUnexpected(PathError);

	if (!QFileInfo(Path).isFile())
		return lcUnexpected(QString::fromLatin1("The file '%1' does not exist.").arg(Path));

	return Path;
}

lcMcpToolResult lcMcpCommands::OpenProject(const QJsonObject& Arguments)
{
	const lcResult<QString> Path = GetInputPath(Arguments);

	if (!Path)
		return lcMcpToolResult::Error(Path.error());

	if (lcGetActiveProject()->IsModified() && !Arguments.value(QLatin1String("discard_changes")).toBool())
		return lcMcpToolResult::Error(QLatin1String("The open project has unsaved changes. Save it with save_project, or set discard_changes to true if the user agrees to lose them."));

	const lcResult<void> LoadResult = gApplication->LoadAndSetProject(Path.value(), GetPollFunction());

	if (!LoadResult)
		return lcMcpToolResult::Error(LoadResult.error());

	// The tabs that the user had in this file are opened again, but the active model must not depend on them.
	const auto ShowModel = []() { lcGetActiveProject()->SetActiveModel(lcGetActiveProject()->GetMainModel(), true); };

	if (gMainWindow)
		gMainWindow->ShowToolModel(ShowModel);
	else
		ShowModel();

	const Project* CurrentProject = lcGetActiveProject();
	std::set<QString> MissingPieces;
	QStringList Missing;
	QStringList Warnings;

	for (const QString& Warning : CurrentProject->GetLoadWarningDetails())
		Warnings.append(Warning);

	for (const std::unique_ptr<lcModel>& Model : CurrentProject->GetModels())
		for (const QString& Name : lcMcpGetMissingPieces(Model.get()))
			if (MissingPieces.insert(Name).second)
				Missing.append(Name);

	if (!Missing.isEmpty())
		Warnings.append(QLatin1String("these parts or files were not found, they are shown as a placeholder: ") + Missing.join(QLatin1String(", ")));

	lcMcpToolResult Result = GetProject(QJsonObject());
	QJsonObject Data = Result.Data.toObject();

	if (const lcStudioImportReport* const Report = CurrentProject->GetStudioImportReport())
		lcMcpAddStudioReport(*Report, Data);

	lcMcpAddWarnings(Warnings, Result.Text, Data);
	Result.Data = Data;

	return Result;
}

lcMcpToolResult lcMcpCommands::SaveProject(const QJsonObject& Arguments)
{
	const Project* CurrentProject = lcGetActiveProject();
	const QString ProjectFileName = CurrentProject->GetFileName();
	const QString Path = Arguments.contains(QLatin1String("path")) ? QDir::cleanPath(Arguments.value(QLatin1String("path")).toString()) : ProjectFileName;
	const bool Overwrite = Arguments.value(QLatin1String("overwrite")).toBool();

	if (Path.isEmpty())
		return lcMcpToolResult::Error(QLatin1String("The project was never saved, set path to the file to save it to."));

	const bool SameFile = !ProjectFileName.isEmpty() && QFileInfo(Path) == QFileInfo(ProjectFileName);
	const QString PathError = lcMcpCheckOutputPath(Path, lcMcpGetModelExtensions(), Overwrite || SameFile);

	if (!PathError.isEmpty())
		return lcMcpToolResult::Error(PathError);

	if (SameFile && !Overwrite && CurrentProject->HasFileChangedOnDisk())
		return lcMcpToolResult::Error(QString::fromLatin1("Another program changed or removed the file '%1' since it was opened. Set overwrite to true to replace it if the user agrees to that, or save to another path.").arg(Path));

	const QString FileName = SameFile ? ProjectFileName : Path;
	const lcResult<bool> SaveResult = gApplication->SaveProjectAs(gApplication->GetProject(), FileName);

	if (!SaveResult)
		return lcMcpToolResult::Error(SaveResult.error());

	// The copy isn't needed anymore when the user has the project in another file.
	if (!SameFile && lcApplication::GetMcpRecoveryFiles().contains(ProjectFileName))
		QFile::remove(ProjectFileName);

	QString Text = QString::fromLatin1("Saved the project to %1\n").arg(FileName);
	QJsonObject Data{ { "file", FileName } };
	QStringList UnusedParts;

	for (const lcModel* Model : lcGetActiveProject()->GetUnusedDecoratedParts())
		UnusedParts.append(Model->GetFileName());

	if (!UnusedParts.isEmpty())
	{
		Text += QLatin1String("These decorated parts are not in the file, because no piece uses them: ") + UnusedParts.join(QLatin1String(", ")) + QLatin1Char('\n');
		Data.insert(QLatin1String("not_saved"), QJsonArray::fromStringList(UnusedParts));
	}

	return lcMcpToolResult::Success(Text, Data);
}

lcMcpToolResult lcMcpCommands::Export(const QJsonObject& Arguments)
{
	Project* CurrentProject = lcGetActiveProject();
	const QString Format = Arguments.value(QLatin1String("format")).toString();
	QString Path = QDir::cleanPath(Arguments.value(QLatin1String("path")).toString());
	const bool Overwrite = Arguments.value(QLatin1String("overwrite")).toBool();
	QStringList Extensions{ Format };

	if (Format == QLatin1String("ldr"))
		Extensions.append(QLatin1String("mpd"));
	else if (Format == QLatin1String("bricklink"))
		Extensions = QStringList{ QLatin1String("xml") };

	QString PathError = lcMcpCheckOutputPath(Path, Extensions, Overwrite);

	// The files next to a file are the ones next to the target of a link.
	if (PathError.isEmpty() && QFileInfo(Path).isSymLink())
		Path = lcMcpResolveLinks(Path);

	QStringList Files{ Path };

	if (PathError.isEmpty() && Format == QLatin1String("obj"))
	{
		const QFileInfo FileInfo(Path);

		Files.append(QDir(FileInfo.absolutePath()).absoluteFilePath(FileInfo.completeBaseName() + QLatin1String(".mtl")));
		PathError = lcMcpCheckOutputPath(Files.back(), { QLatin1String("mtl") }, Overwrite);
	}

	if (!PathError.isEmpty())
		return lcMcpToolResult::Error(PathError);

	if (!CurrentProject->GetFileName().isEmpty() && QFileInfo(Path) == QFileInfo(CurrentProject->GetFileName()))
		return lcMcpToolResult::Error(QLatin1String("This is the file of the open project, use save_project to save it."));

	const QString ExportPath = lcMcpResolveLinks(Path);
	lcResult<void> ExportResult;
	std::optional<lcBrickLinkReport> WantedList;
	QStringList Warnings;

	if (Format == QLatin1String("obj"))
		ExportResult = CurrentProject->ExportWavefront(ExportPath);
	else if (Format == QLatin1String("dae"))
		ExportResult = CurrentProject->ExportCOLLADA(ExportPath);
	else if (Format == QLatin1String("csv"))
		ExportResult = CurrentProject->ExportCSV(ExportPath);
	else if (Format == QLatin1String("pov"))
	{
		// The names are only known when the model is loaded.
		ExportResult = CurrentProject->ExportPOVRay(ExportPath, nullptr, [&Files, &Warnings, Overwrite](const QStringList& ImageFiles) -> lcResult<void>
		{
			Warnings = lcExportFolder::RestoreFiles(QFileInfo(ImageFiles.front()).dir()).GetMessages();
			Files += ImageFiles;

			for (const QString& ImageFile : ImageFiles)
				if (const QString Error = lcMcpCheckOutputPath(ImageFile, { QLatin1String("png") }, Overwrite); !Error.isEmpty())
					return lcUnexpected(Error);

			return lcResult<void>();
		});
	}
	else if (Format == QLatin1String("bricklink"))
	{
		WantedList = lcCheckBrickLink(CurrentProject->GetMainModel());
		ExportResult = lcSaveBrickLinkXml(ExportPath, WantedList->Items);
	}
	else
		ExportResult = CurrentProject->ExportModel(ExportPath, CurrentProject->GetMainModel());

	if (!ExportResult)
		return lcMcpToolResult::Error((QStringList(ExportResult.error().isEmpty() ? QLatin1String("The export failed.") : ExportResult.error()) + Warnings).join(QLatin1Char('\n')));

	const QStringList MissingPictures = Format == QLatin1String("pov") ? CurrentProject->GetMissingPictures(true) : QStringList();

	if (!MissingPictures.isEmpty())
		Warnings.append(QLatin1String("these pictures were not found or can't be read, the parts are in the file without them: ") + Project::GetNameList(MissingPictures));

	const QString ModelName = CurrentProject->GetMainModel()->GetFileName();

	QString Text = QString::fromLatin1("Exported %1 to %2\n").arg(ModelName, Files.join(QLatin1String(" and ")));
	QJsonObject Data{ { "model", ModelName }, { "files", QJsonArray::fromStringList(Files) } };

	if (WantedList)
		lcMcpAddWantedList(WantedList.value(), Text, Data);

	if (!Warnings.isEmpty())
		lcMcpAddWarnings(Warnings, Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}
