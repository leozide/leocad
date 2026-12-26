#pragma once

#include "lc_result.h"

class lcFile;

constexpr quint64 LC_STUDIO_MAX_FILE_SIZE = 256 * 1024 * 1024;
constexpr quint64 LC_STUDIO_MAX_ENTRY_SIZE = 256 * 1024 * 1024;
constexpr quint64 LC_STUDIO_MAX_TEXT_SIZE = 512 * 1024 * 1024;
constexpr int LC_STUDIO_MAX_ENTRIES = 10000;
constexpr int LC_STUDIO_MAX_MODELS = 10000; // For each file in the archive.
constexpr int LC_STUDIO_MAX_CUSTOM_PARTS = 5000;
constexpr int LC_STUDIO_MAX_UNKNOWN_PARTS = 10000;
constexpr int LC_STUDIO_MAX_PIECES = 1000000; // The ones of submodels are only counted once.
constexpr int LC_STUDIO_MAX_LINES = 5000000;
constexpr int LC_STUDIO_MAX_OBJECTS = 10000; // Lines with cameras, lights or groups.
constexpr int LC_STUDIO_MAX_LISTED_NAMES = 100;

// What a BrickLink Studio file has that isn't in the project after the import, or that is different.
struct lcStudioImportReport
{
	QString StudioVersion;            // Empty if the file wasn't written by Studio.
	QStringList SkippedEntries;       // Files in the archive that were not used, only the first ones.
	int SkippedEntryCount = 0;
	QStringList LostEntries;          // The skipped ones that aren't only a copy of the model, such as instructions.
	int SkippedTextures = 0;          // Pictures on parts in the format of Studio.
	int SkippedTextureLines = 0;      // LDraw textures, which are in other files.
	QStringList SkippedBlocks;        // Embedded data and models with a name that was already used.
	QStringList CustomParts;          // Parts from the file that are now in the project.
	QStringList ReplacedCustomParts;  // The parts library has its own version of these, which is used instead.
	QStringList MatchedParts;         // Parts of the library with the same BrickLink number, with both names.
	QStringList CopiedParts;          // Parts that are not in the library, with the shape from the copy of the model in the file.
	QStringList UnknownParts;         // With the names in the file.
	QStringList RenamedModels;        // Models and unknown parts with another name in the project than in the file, with both names.
	QStringList UnknownColors;

	// Describes all of them.
	QStringList GetWarnings() const;
};

struct lcStudioDocument
{
	std::vector<std::pair<QString, QByteArray>> Models; // The main model is the first one, custom parts are the last ones.
	lcStudioImportReport Report;
};

// Reads an .io file, also if it is encrypted with the password of BrickLink Studio. Its contents are not trusted: nothing is written to the disk, and nothing in it can use other files.
// Unknown parts only keep a name that is the one of a file in the same folder, so that a project that was saved can't use files of other folders either.
// BrickLink didn't publish a description of the format. This follows the one of the LDraw wiki, and files from Studio 1.0 to 2.26.
// The main model only gets the name if it has none, or if it's renamed.
lcResult<lcStudioDocument> lcReadStudioFile(std::unique_ptr<lcFile> File, const QString& ModelName, bool RenameMainModel = false);
lcResult<lcStudioDocument> lcReadStudioFile(const QString& FileName, bool RenameMainModel = false);
