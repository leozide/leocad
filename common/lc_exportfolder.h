#pragma once

#include "lc_result.h"

// Several files that are written together. They are made in a hidden folder next to their places, and moved there at the end. The folder is deleted in any case, except if the program is killed.
class lcExportFolder
{
	Q_DECLARE_TR_FUNCTIONS(lcExportFolder)

public:
	// Also removes the folders of exports that didn't end.
	explicit lcExportFolder(const QDir& TargetDirectory);

	lcExportFolder(const lcExportFolder&) = delete;
	lcExportFolder& operator=(const lcExportFolder&) = delete;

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
	static void RemoveOldFolders(const QDir& Directory);
	QString GetOldFilePath(int Index) const;

	QTemporaryDir mFolder;
	QStringList mPlacedFiles;
};
