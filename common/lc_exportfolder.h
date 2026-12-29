#pragma once

#include "lc_result.h"

// What an export left that didn't end, because the program was killed while it replaced files.
struct lcExportLeftovers
{
	QStringList Restored; // Files that are at their places again.
	QStringList Kept; // Files that are still in the folder of the export, because their places are taken or not known.

	// Returns what to tell the user about it.
	QStringList GetMessages() const;
};

// Several files that are written together. They are made in a hidden folder next to their places, and moved there at the end. The folder is deleted in any case, except if the program is killed.
class lcExportFolder
{
	Q_DECLARE_TR_FUNCTIONS(lcExportFolder)

public:
	// Also removes the folders of exports that didn't end, if they only have new files.
	explicit lcExportFolder(const QDir& TargetDirectory);

	lcExportFolder(const lcExportFolder&) = delete;
	lcExportFolder& operator=(const lcExportFolder&) = delete;

	// Moves the files back that were there before an export that didn't end. Must be called before anyone checks which files exist. They are never deleted.
	static lcExportLeftovers RestoreFiles(const QDir& Directory);

	bool IsValid() const
	{
		return mFolder.isValid();
	}

	// Returns where to write a file.
	QString GetFilePath(int Index) const;

	// Moves all files to their places, or none of them.
	lcResult<void> PlaceFiles(const QStringList& FileNames);

	// Brings back what was there before PlaceFiles().
	void UndoPlaceFiles();

private:
	static void CleanFolders(const QDir& Directory, lcExportLeftovers* Leftovers);
	bool WriteMarker(const QStringList& FileNames) const;
	void RestoreOldFile(const QString& Old, const QString& FileName);
	QString GetOldFilePath(int Index) const;

	QTemporaryDir mFolder;
	QStringList mPlacedFiles;
};

// Tells the user about them, if there are any.
void lcShowExportLeftovers(QWidget* Parent, const QString& Title, const lcExportLeftovers& Leftovers);
