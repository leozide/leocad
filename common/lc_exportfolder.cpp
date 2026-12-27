#include "lc_global.h"
#include "lc_exportfolder.h"
#include "lc_mcpruntime.h"

constexpr int LC_EXPORT_FOLDER_DAYS = 1;
constexpr qint64 LC_EXPORT_FOLDER_MAX_MARKER_SIZE = 16 * 1024 * 1024;
static const QLatin1String gExportFolderMarker("leocad-export");

// Identifies the computer, or the container, and the user, because only their processes can be checked. Can be empty.
static QByteArray lcGetExportFolderComputer()
{
	const QByteArray HostName = QSysInfo::machineHostName().toUtf8();
	QByteArray Computer = HostName == "localhost" ? QByteArray() : HostName;

#if (QT_VERSION >= QT_VERSION_CHECK(5, 11, 0))
	Computer += QSysInfo::machineUniqueId();
#endif

	if (Computer.isEmpty())
		return QByteArray();

#ifdef Q_OS_LINUX
	Computer += QFile::symLinkTarget(QLatin1String("/proc/self/ns/pid")).toUtf8();
#endif

	Computer += QDir::homePath().toUtf8();

	return QCryptographicHash::hash(Computer, QCryptographicHash::Sha256).toHex().left(16);
}

QStringList lcExportLeftovers::GetMessages() const
{
	QStringList Messages;

	if (!Restored.isEmpty())
		Messages.append(lcExportFolder::tr("An earlier export was interrupted. These files from before it are at their places again: %1").arg(Restored.join(QLatin1String(", "))));

	if (!Kept.isEmpty())
		Messages.append(lcExportFolder::tr("An earlier export was interrupted after it moved these files away. They are still there, because other files have their names now or the names are not known. Move them back yourself if you need them: %1").arg(Kept.join(QLatin1String(", "))));

	return Messages;
}

lcExportFolder::lcExportFolder(const QDir& TargetDirectory)
	: mFolder(TargetDirectory.filePath(QLatin1String(".leocad-XXXXXX")))
{
	CleanFolders(TargetDirectory, nullptr);

	// It stays there if the program is killed, the marker says that the next export can remove it.
	if (mFolder.isValid())
		WriteMarker(QStringList());
}

// The first line has the process, and the others have the names of the files from before the export in the order of their numbers.
bool lcExportFolder::WriteMarker(const QStringList& FileNames) const
{
	const qint64 ProcessId = QCoreApplication::applicationPid();
	QByteArray Text = QByteArray::number(ProcessId) + ' ' + QByteArray::number(lcMcpGetProcessStartTime(ProcessId));

	if (const QByteArray Computer = lcGetExportFolderComputer(); !Computer.isEmpty())
		Text += ' ' + Computer;

	Text += '\n';

	for (const QString& FileName : FileNames)
		Text += QUrl::toPercentEncoding(QFileInfo(FileName).fileName()) + '\n';

	QSaveFile Marker(QDir(mFolder.path()).filePath(gExportFolderMarker));

	return Marker.open(QIODevice::WriteOnly) && Marker.write(Text) == Text.size() && Marker.commit();
}

QString lcExportFolder::GetFilePath(int Index) const
{
	return QDir(mFolder.path()).filePath(QString::fromLatin1("new-%1").arg(Index));
}

lcExportLeftovers lcExportFolder::RestoreFiles(const QDir& Directory)
{
	lcExportLeftovers Leftovers;

	CleanFolders(Directory, &Leftovers);

	return Leftovers;
}

// Leaves everything alone that isn't known. Without somewhere to report them, that's also the case for files from before an export.
void lcExportFolder::CleanFolders(const QDir& Directory, lcExportLeftovers* Leftovers)
{
	const QDateTime OldTime = QDateTime::currentDateTime().addDays(-LC_EXPORT_FOLDER_DAYS);
	const QRegularExpression NewName(QLatin1String("^new-[0-9]+$"));
	const QRegularExpression OldName(QLatin1String("^old-([0-9]{1,9})$"));

	for (const QFileInfo& Info : Directory.entryInfoList({ QLatin1String(".leocad-??????") }, QDir::Dirs | QDir::Hidden | QDir::NoSymLinks))
	{
		const QDir Folder(Info.filePath());
		const QFileInfo MarkerInfo(Folder.filePath(gExportFolderMarker));

		if (!MarkerInfo.isFile() || MarkerInfo.isSymLink() || MarkerInfo.size() > LC_EXPORT_FOLDER_MAX_MARKER_SIZE)
			continue;

		QFile Marker(MarkerInfo.filePath());

		if (!Marker.open(QIODevice::ReadOnly))
			continue;

		QList<QByteArray> Lines = Marker.readAll().split('\n');
		const QList<QByteArray> Owner = Lines.takeFirst().trimmed().split(' ');

		Marker.close();

		if (Owner.size() != 2 && Owner.size() != 3)
			continue;

		// Another computer can use the same folder, so it must be old if it isn't from this one.
		if ((Owner.size() == 2 || Owner[2] != lcGetExportFolderComputer()) && MarkerInfo.lastModified() > OldTime)
			continue;

		const qint64 StartTime = lcMcpGetProcessStartTime(Owner[0].toLongLong());

		if (StartTime && StartTime == Owner[1].toLongLong())
			continue;

		QStringList FileNames = Folder.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
		QStringList OldFileNames;

		FileNames.removeOne(gExportFolderMarker);

		for (const QString& FileName : FileNames)
			if (OldName.match(FileName).hasMatch())
				OldFileNames.append(FileName);

		if (std::any_of(FileNames.begin(), FileNames.end(), [&](const QString& FileName) { return !OldFileNames.contains(FileName) && (!NewName.match(FileName).hasMatch() || !QFileInfo(Folder.filePath(FileName)).isFile()); }))
		{
			// There is something else, but the user should know about the files anyway.
			if (Leftovers)
				for (const QString& OldFileName : OldFileNames)
					Leftovers->Kept.append(Folder.absoluteFilePath(OldFileName));

			continue;
		}

		if (!OldFileNames.isEmpty() && !Leftovers)
			continue;

		bool Empty = true;

		for (const QString& OldFileName : OldFileNames)
		{
			// The names are only used for pictures in this folder, whoever wrote them.
			const QString Name = QString::fromUtf8(QByteArray::fromPercentEncoding(Lines.value(OldName.match(OldFileName).captured(1).toInt()).trimmed()));
			const QFileInfo Target(Directory.absoluteFilePath(Name));
			const bool Valid = Name.endsWith(QLatin1String(".png"), Qt::CaseInsensitive) && !Name.contains(QLatin1Char('/')) && !Name.contains(QLatin1Char('\\')) && !Name.contains(QLatin1Char(':'));

			if (Valid && !Target.exists() && !Target.isSymLink() && QFile::rename(Folder.filePath(OldFileName), Target.filePath()))
				Leftovers->Restored.append(Target.filePath());
			else
			{
				Leftovers->Kept.append(Folder.absoluteFilePath(OldFileName) + (Valid ? QString::fromLatin1(" (%1)").arg(Name) : QString()));
				Empty = false;
			}
		}

		if (!Empty)
			continue;

		for (const QString& FileName : FileNames)
			if (!OldFileNames.contains(FileName))
				QFile::remove(Folder.filePath(FileName));

		QFile::remove(MarkerInfo.filePath());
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

	// If the program is killed now, the next export needs the names to bring back the files from before.
	if (std::any_of(FileNames.begin(), FileNames.end(), [](const QString& FileName) { return QFile::exists(FileName); }) && !WriteMarker(FileNames))
		return lcUnexpected(tr("Error writing file '%1'.").arg(FileNames.front()));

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

		if (Free)
			RestoreOldFile(Old, FileName);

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
		RestoreOldFile(Old, FileName);
	}
}

void lcExportFolder::RestoreOldFile(const QString& Old, const QString& FileName)
{
	// If it's not possible, a later export can try it again or tell the user.
	if (QFile::exists(Old) && !QFile::rename(Old, FileName))
		mFolder.setAutoRemove(false);
}

void lcShowExportLeftovers(QWidget* Parent, const QString& Title, const lcExportLeftovers& Leftovers)
{
	if (const QStringList Messages = Leftovers.GetMessages(); !Messages.isEmpty())
		QMessageBox::information(Parent, Title, Messages.join(QLatin1String("\n\n")));
}
