#include "lc_global.h"
#include "lc_mcpcommands.h"
#include "lc_mcphelpers.h"
#include "lc_application.h"
#include "lc_mainwindow.h"
#include "lc_model.h"
#include "project.h"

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

	QString Text = QLatin1String("Project: ") + CurrentProject->GetTitle() + QLatin1Char('\n');

	Text += QLatin1String("File: ") + (FileName.isEmpty() ? QString::fromLatin1("never saved") : FileName) + QLatin1Char('\n');
	Text += QLatin1String("Unsaved changes: ") + (Modified ? QLatin1String("yes") : QLatin1String("no")) + QLatin1Char('\n');
	Text += QLatin1String("Active model: ") + ActiveName + QString::fromLatin1(", at step %1 of %2\n").arg(QString::number(CurrentStep), QString::number(ActiveModel.value()->GetStepCount()));

	const QStringList RecoveryFiles = lcApplication::GetMcpRecoveryFiles();

	if (!RecoveryFiles.isEmpty())
		Text += QString::fromLatin1("Unsaved work of an earlier session was saved to %1. Tell the user about it. Open it with open_project if the user wants that, and then save it to another file with save_project.\n").arg(RecoveryFiles.first());

	Text += QLatin1String("\nModels:\n");

	const QJsonArray Models = lcMcpAddModels(CurrentProject, Text);

	return lcMcpToolResult::Success(Text, QJsonObject{
		{ "recovery_files", QJsonArray::fromStringList(RecoveryFiles) },
		{ "title", CurrentProject->GetTitle() },
		{ "file", FileName.isEmpty() ? QJsonValue() : QJsonValue(FileName) },
		{ "modified", Modified },
		{ "active_model", ActiveName },
		{ "current_step", static_cast<double>(CurrentStep) },
		{ "models", Models }
	});
}

lcMcpToolResult lcMcpCommands::NewProject(const QJsonObject& Arguments)
{
	if (lcGetActiveProject()->IsModified() && !Arguments.value(QLatin1String("discard_changes")).toBool())
		return lcMcpToolResult::Error(QLatin1String("The open project has unsaved changes. Save it with save_project, or set discard_changes to true if the user agrees to lose them."));

	gApplication->SetProject(new Project());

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

	const lcResult<void> LoadResult = gMainWindow->LoadProjectFile(Path.value());

	if (!LoadResult)
		return lcMcpToolResult::Error(LoadResult.error());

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
	const lcResult<void> SaveResult = gMainWindow->SaveProjectFile(FileName);

	if (!SaveResult)
		return lcMcpToolResult::Error(SaveResult.error());

	// The copy isn't needed anymore when the user has the project in another file.
	if (!SameFile && lcApplication::GetMcpRecoveryFiles().contains(ProjectFileName))
		QFile::remove(ProjectFileName);

	return lcMcpToolResult::Success(QString::fromLatin1("Saved the project to %1\n").arg(FileName), QJsonObject{ { "file", FileName } });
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

	if (Format == QLatin1String("obj"))
		ExportResult = CurrentProject->ExportWavefront(ExportPath);
	else if (Format == QLatin1String("dae"))
		ExportResult = CurrentProject->ExportCOLLADA(ExportPath);
	else if (Format == QLatin1String("csv"))
		ExportResult = CurrentProject->ExportCSV(ExportPath);
	else if (Format == QLatin1String("pov"))
	{
		// The names are only known when the model is loaded.
		ExportResult = CurrentProject->ExportPOVRay(ExportPath, [&Files, Overwrite](const QString& ImageFile)
		{
			Files.append(ImageFile);

			return lcMcpCheckOutputPath(ImageFile, { QLatin1String("png") }, Overwrite);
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
		return lcMcpToolResult::Error(ExportResult.error().isEmpty() ? QLatin1String("The export failed.") : ExportResult.error());

	const QString ModelName = CurrentProject->GetMainModel()->GetFileName();

	QString Text = QString::fromLatin1("Exported %1 to %2\n").arg(ModelName, Files.join(QLatin1String(" and ")));
	QJsonObject Data{ { "model", ModelName }, { "files", QJsonArray::fromStringList(Files) } };

	if (WantedList)
		lcMcpAddWantedList(WantedList.value(), Text, Data);

	return lcMcpToolResult::Success(Text, Data);
}
