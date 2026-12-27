#include "lc_global.h"
#include "lc_exportfolder.h"
#include "lc_mcpruntime.h"

constexpr int LC_EXPORT_FOLDER_DAYS = 1;
static const QLatin1String gExportFolderMarker("leocad-export");

static QString lcGetExportFolderOwner()
{
	const qint64 ProcessId = QCoreApplication::applicationPid();

	return QString::fromLatin1("%1 %2\n").arg(QString::number(ProcessId), QString::number(lcMcpGetProcessStartTime(ProcessId)));
}

lcExportFolder::lcExportFolder(const QDir& TargetDirectory)
	: mFolder(TargetDirectory.filePath(QLatin1String(".leocad-XXXXXX")))
{
	RemoveOldFolders(TargetDirectory);

	if (!mFolder.isValid())
		return;

	// It stays there if the program is killed, the marker says that the next export can remove it.
	QFile Marker(QDir(mFolder.path()).filePath(gExportFolderMarker));

	if (Marker.open(QIODevice::WriteOnly))
		Marker.write(lcGetExportFolderOwner().toLatin1());
}

QString lcExportFolder::GetFilePath(int Index) const
{
	return QDir(mFolder.path()).filePath(QString::fromLatin1("new-%1").arg(Index));
}

// Leaves everything alone that isn't known.
void lcExportFolder::RemoveOldFolders(const QDir& Directory)
{
	const QDateTime OldTime = QDateTime::currentDateTime().addDays(-LC_EXPORT_FOLDER_DAYS);
	const QRegularExpression NewName(QLatin1String("^new-[0-9]+$"));

	for (const QFileInfo& Info : Directory.entryInfoList({ QLatin1String(".leocad-??????") }, QDir::Dirs | QDir::Hidden | QDir::NoSymLinks))
	{
		const QDir Folder(Info.filePath());
		const QFileInfo MarkerInfo(Folder.filePath(gExportFolderMarker));

		// Another computer can use the same folder, so it must be old.
		if (!MarkerInfo.isFile() || MarkerInfo.isSymLink() || MarkerInfo.size() > 100 || MarkerInfo.lastModified() > OldTime)
			continue;

		QFile Marker(MarkerInfo.filePath());

		if (!Marker.open(QIODevice::ReadOnly))
			continue;

		const QStringList Owner = QString::fromLatin1(Marker.readAll()).trimmed().split(QLatin1Char(' '));
		const qint64 StartTime = lcMcpGetProcessStartTime(Owner.front().toLongLong());

		Marker.close();

		if (Owner.size() != 2 || (StartTime && StartTime == Owner.back().toLongLong()))
			continue;

		QStringList FileNames = Folder.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);

		FileNames.removeOne(gExportFolderMarker);

		// The others can be files of the user that were there before the export.
		if (std::any_of(FileNames.begin(), FileNames.end(), [&](const QString& FileName) { return !NewName.match(FileName).hasMatch() || !QFileInfo(Folder.filePath(FileName)).isFile(); }))
			continue;

		for (const QString& FileName : FileNames)
			QFile::remove(Folder.filePath(FileName));

		QFile::remove(Marker.fileName());
		Directory.rmdir(Info.fileName());
	}
}

QString lcExportFolder::GetOldFilePath(int Index) const
{
	return QDir(mFolder.path()).filePath(QString::fromLatin1("old-%1").arg(Index));
}

lcResult<void> lcExportFolder::PlaceFiles(const QStringList& FileNames)
{
	mPlacedFiles.clear();

	for (const QString& FileName : FileNames)
	{
		const int Index = static_cast<int>(mPlacedFiles.size());
		const QString Old = GetOldFilePath(Index);
		const QFileInfo Info(FileName);
		// A folder or a protected file would be moved and deleted with the others.
		const bool Free = !Info.exists() || (Info.isFile() && Info.isWritable() && QFile::rename(FileName, Old));

		if (Free && QFile::rename(GetFilePath(Index), FileName))
		{
			mPlacedFiles.append(FileName);
			continue;
		}

		if (Free && QFile::exists(Old))
			QFile::rename(Old, FileName);

		UndoPlaceFiles();

		return lcUnexpected(tr("Error writing file '%1'.").arg(FileName));
	}

	return lcResult<void>();
}

void lcExportFolder::UndoPlaceFiles()
{
	while (!mPlacedFiles.isEmpty())
	{
		const QString FileName = mPlacedFiles.takeLast();
		const QString Old = GetOldFilePath(static_cast<int>(mPlacedFiles.size()));

		QFile::remove(FileName);

		if (QFile::exists(Old))
			QFile::rename(Old, FileName);
	}
}
