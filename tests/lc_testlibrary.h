#pragma once

#include "lc_application.h"
#include "lc_category.h"
#include "lc_library.h"

// Shared by the integration tests that need parts or connections that the built-in library doesn't have.

// Returns a ZIP archive with uncompressed files.
QByteArray lcCreateTestArchive(const std::map<QByteArray, QByteArray>& Files);

// Replaces the library of the application with a folder of parts until it's destroyed.
struct lcTestLibrary
{
	lcTestLibrary();
	~lcTestLibrary();

	// Names are relative to the library, such as "parts/3001.dat". The library has no connection library if there are no files for it.
	bool Load(const std::map<QByteArray, QByteArray>& Files, const std::map<QByteArray, QByteArray>& Connections);

	lcPiecesLibrary* PreviousLibrary = gApplication->mLibrary;
	std::vector<lcLibraryCategory> PreviousCategories = gCategories;
	std::unique_ptr<lcPiecesLibrary> Library = std::make_unique<lcPiecesLibrary>(lcStudStyle::Plain, false);
	QTemporaryDir Directory;
};
