#include "lc_global.h"
#include "lc_pythonbindings.h"
#include "lc_application.h"
#include "lc_colors.h"
#include "project.h"

struct lcPythonColorInfo
{
	quint32 Code;
	std::string Name;
	lcVector4 Value;
};

static pybind11::typing::Tuple<lcPythonColorInfo, pybind11::ellipsis> lcPythonGetColors()
{
	lcPythonRuntime::CheckApi();
	size_t Count = 0;

	for (const lcColorGroup& Group : gColorGroups)
		Count += Group.Colors.size();

	pybind11::typing::Tuple<lcPythonColorInfo, pybind11::ellipsis> Colors(Count);
	size_t Index = 0;

	for (const lcColorGroup& Group : gColorGroups)
		for (int ColorIndex : Group.Colors)
		{
			const lcColor& Color = gColorList[ColorIndex];
			Colors[Index++] = lcPythonColorInfo{ Color.Code, Color.Name, Color.Value };
		}

	return Colors;
}

static bool lcPythonGetAddKeys()
{
	lcPythonRuntime::CheckApi();
	return gApplication->GetAddKeys();
}

static void lcPythonSetAddKeys(pybind11::handle Enabled)
{
	lcPythonRuntime::CheckApi();

	if (!PyBool_Check(Enabled.ptr()))
		throw pybind11::type_error("enabled must be a bool.");

	gApplication->SetAddKeys(Enabled.ptr() == Py_True);
}

static std::optional<lcPythonFile> lcPythonGetCurrentFile()
{
	lcPythonRuntime::CheckApi();

	if (!lcGetActiveProject())
		return std::nullopt;

	return lcPythonFile(gApplication->GetProject());
}

static bool lcPythonSetCurrentFile(const lcPythonFile& Document)
{
	lcPythonRuntime::CheckNotEditing();
	return lcPythonDocumentResult(gApplication->ActivateProject(Document.Get()));
}

static std::optional<lcPythonFile> lcPythonNewFile()
{
	lcPythonRuntime::CheckNotEditing();
	lcPythonFile Document = lcPythonCreateFile();

	if (!lcPythonSetCurrentFile(Document))
		return std::nullopt;

	return Document;
}

static QString lcPythonWindowPath(pybind11::handle Path)
{
	lcPythonRuntime::CheckApi();
	const std::shared_ptr<Project> Target = gApplication->GetProject();
	lcPythonCheckFileEdit(Target);
	const quint64 Revision = Target ? Target->GetFileRevision() : 0;
	const QString FileName = lcPythonFilePath(Path);

	// A path-like object may switch or reload the displayed file in __fspath__.
	if (Target != gApplication->GetProject() || (Target && Target->GetFileRevision() != Revision))
		throw lcPythonDocumentError("The current file changed during path conversion.");

	return QFileInfo(FileName).absoluteFilePath();
}

static std::optional<lcPythonFile> lcPythonOpenFile(pybind11::handle Path)
{
	lcPythonRuntime::CheckNotEditing();
	const QString FileName = lcPythonWindowPath(Path);
	lcPythonRuntime::CheckNotEditing();

	if (!lcGetPiecesLibrary())
		throw lcPythonDocumentError("The parts library is unavailable.");

	// A confirmed save may write the very file we are opening.
	if (lcGetActiveProject() && !lcPythonDocumentResult(gApplication->ConfirmSave(gApplication->GetProject())))
		return std::nullopt;

	lcPythonDocumentResult(gApplication->LoadAndSetProject(FileName));
	return lcPythonGetCurrentFile();
}

static bool lcPythonSaveFile()
{
	lcPythonRuntime::CheckApi();
	return lcPythonDocumentResult(gApplication->SaveProject(gApplication->GetProject()));
}

static bool lcPythonSaveFileAs(pybind11::handle Path)
{
	const QString FileName = lcPythonWindowPath(Path);
	return lcPythonDocumentResult(gApplication->SaveProjectAs(gApplication->GetProject(), FileName));
}

void lcPythonRegisterApplication(pybind11::module_& Module)
{
	Module.def("get_add_keys", lcPythonGetAddKeys,
		"Return the global Add Keys setting used by the toolbar and model edits. Calls must run during Python execution on the application thread.");
	Module.def("set_add_keys", lcPythonSetAddKeys, pybind11::arg("enabled"),
		"Set the global Add Keys setting to a bool without creating an undo entry or changing a file. Calls must run during Python execution on the application thread.");
	pybind11::class_<lcPythonColorInfo>(Module, "ColorInfo", pybind11::is_final(),
		"A read-only snapshot of one palette color.")
		.def_readonly("code", &lcPythonColorInfo::Code, "LDraw color code accepted by Piece.color. Code 16 inherits the parent color.")
		.def_readonly("name", &lcPythonColorInfo::Name, "Display name from the loaded palette.")
		.def_property_readonly("rgba", [](const lcPythonColorInfo& Color) -> pybind11::typing::Tuple<float, float, float, float>
		{
			return pybind11::make_tuple(Color.Value[0], Color.Value[1], Color.Value[2], Color.Value[3]);
		}, "Red, green, blue and alpha channels from 0 to 1. For code 16 this is the palette preview.");

	Module.def("get_colors", lcPythonGetColors,
		"Return a tuple of color snapshots in palette order. Use each color's code to set Piece.color.");
	Module.def("get_current_file", lcPythonGetCurrentFile,
		"Return an owning handle to the displayed file, or None if there is no current file.");
	Module.def("new_file", lcPythonNewFile,
		"Create and display an untitled file. Return None if the user cancels the switch.");
	Module.def("open_file", lcPythonOpenFile, pybind11::arg("path"),
		"Load and display a new file after any confirmed save. Return None on cancellation or raise DocumentError on failure.");
	Module.def("save_file", lcPythonSaveFile,
		"Save the displayed file, asking for a path if untitled. Return True on success or False on cancellation. Failures raise DocumentError.");
	Module.def("save_file_as", lcPythonSaveFileAs, pybind11::arg("path"),
		"Write the displayed file to the given path and adopt it on success. Return True or raise DocumentError.");
	Module.def("set_current_file", lcPythonSetCurrentFile, pybind11::arg("document"),
		"Display a live file and restore its views. Return True on success, including when already current, or False on cancellation.");
}
