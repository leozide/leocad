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

lcResult<void> lcExportFolder::PlaceFiles(const QStringList& FileNames)
{
	const QDir Folder(mFolder.path());
	QString ErrorFileName;
	int Moved = 0;

	for (; Moved < FileNames.size() && ErrorFileName.isEmpty(); Moved++)
	{
		const QString& FileName = FileNames[Moved];
		const QString Old = Folder.filePath(QString("old-%1").arg(Moved));

		if (QFile::exists(FileName) && !QFile::rename(FileName, Old))
		{
			ErrorFileName = FileName;
			break;
		}

		if (!QFile::rename(GetFilePath(Moved), FileName))
		{
			if (QFile::exists(Old))
				QFile::rename(Old, FileName);

			ErrorFileName = FileName;
			break;
		}
	}

	if (ErrorFileName.isEmpty())
		return lcResult<void>();

	while (Moved--)
	{
		QFile::remove(FileNames[Moved]);

		const QString Old = Folder.filePath(QString("old-%1").arg(Moved));

		if (QFile::exists(Old))
			QFile::rename(Old, FileNames[Moved]);
	}

	return lcUnexpected(tr("Error writing file '%1'.").arg(ErrorFileName));
}
