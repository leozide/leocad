#include "lc_global.h"
#include "lc_pythonbindings.h"
#include "lc_model.h"
#include "project.h"
#include "lc_application.h"

lcPythonFile::lcPythonFile(const std::shared_ptr<Project>& Owner)
	: mProject(Owner)
{
}

const std::shared_ptr<Project>& lcPythonFile::Get() const
{
	lcPythonRuntime::CheckApi();
	if (!mProject || mProject->IsClosed())
		throw lcPythonInvalidHandle();

	return mProject;
}

bool lcPythonFile::operator==(const lcPythonFile& Other) const
{
	lcPythonRuntime::CheckApi();
	return mProject == Other.mProject;
}

QString lcPythonFilePath(pybind11::handle Path)
{
	lcPythonRuntime::CheckApi();
	pybind11::object Name = pybind11::reinterpret_steal<pybind11::object>(PyOS_FSPath(Path.ptr()));

	if (!Name)
		throw pybind11::error_already_set();

	if (!PyUnicode_Check(Name.ptr()))
		throw pybind11::type_error("Expected str or os.PathLike[str].");

	const QString FileName = QString::fromStdString(Name.cast<std::string>());

	if (FileName.isEmpty() || FileName.contains(QChar::Null))
		throw pybind11::value_error("A file path cannot be empty or contain NUL.");

	return FileName;
}

lcPythonFile lcPythonCreateFile()
{
	lcPythonRuntime::CheckApi();

	if (!lcGetPiecesLibrary())
		throw lcPythonDocumentError("The parts library is unavailable.");

	return lcPythonFile(gApplication->CreateProject());
}

static lcPythonFile lcPythonLoadFile(pybind11::handle Path)
{
	const QString FileName = lcPythonFilePath(Path);

	if (!lcGetPiecesLibrary())
		throw lcPythonDocumentError("The parts library is unavailable.");

	return lcPythonFile(lcPythonDocumentResult(gApplication->LoadProject(FileName)));
}

static bool lcPythonFileOpen(const lcPythonFile& Self, pybind11::handle Path)
{
	Self.Get();
	const QString FileName = lcPythonFilePath(Path);

	// __fspath__ can run Python and close the receiver through another alias.
	return lcPythonDocumentResult(gApplication->ReplaceProject(Self.Get(), FileName));
}

static bool lcPythonFileSave(const lcPythonFile& Self)
{
	return lcPythonDocumentResult(gApplication->SaveProject(Self.Get()));
}

static bool lcPythonFileSaveAs(const lcPythonFile& Self, pybind11::handle Path)
{
	Self.Get();
	const QString FileName = lcPythonFilePath(Path);

	return lcPythonDocumentResult(gApplication->SaveProjectAs(Self.Get(), FileName));
}

void lcPythonFile::Close() const
{
	lcPythonRuntime::CheckApi();
	lcPythonDocumentResult(mProject->Close());
}

static const lcPythonFile& lcPythonFileEnter(const lcPythonFile& Self)
{
	Self.Get();
	return Self;
}

void lcPythonFile::Exit(pybind11::handle, pybind11::handle, pybind11::handle) const
{
	lcPythonRuntime::CheckApi();

	if (mProject.get() != lcGetActiveProject())
		Close();
}

static std::optional<std::string> lcPythonFileGetPath(const lcPythonFile& Self)
{
	const QString Path = Self.Get()->GetFileName();

	if (Path.isEmpty())
		return std::nullopt;

	return Path.toStdString();
}

static std::string lcPythonFileGetTitle(const lcPythonFile& Self)
{
	return Self.Get()->GetTitle().toStdString();
}

static bool lcPythonFileGetModified(const lcPythonFile& Self)
{
	return Self.Get()->IsModified();
}

static pybind11::tuple lcPythonFileGetModels(const lcPythonFile& Self)
{
	const std::shared_ptr<Project>& Owner = Self.Get();
	const std::vector<std::unique_ptr<lcModel>>& Models = Owner->GetModels();
	pybind11::tuple Snapshot(Models.size());

	for (size_t Index = 0; Index < Models.size(); Index++)
		Snapshot[Index] = lcPythonModel(Owner, *Models[Index]);

	return Snapshot;
}

static std::optional<lcPythonModel> lcPythonOptionalModel(const std::shared_ptr<Project>& Owner, lcModel* Model)
{
	if (!Model)
		return std::nullopt;

	return lcPythonModel(Owner, *Model);
}

static std::optional<lcPythonModel> lcPythonFileGetMainModel(const lcPythonFile& Self)
{
	const std::shared_ptr<Project>& Owner = Self.Get();
	return lcPythonOptionalModel(Owner, Owner->GetMainModel());
}

static std::optional<lcPythonModel> lcPythonFileGetActiveModel(const lcPythonFile& Self)
{
	const std::shared_ptr<Project>& Owner = Self.Get();
	return lcPythonOptionalModel(Owner, Owner->GetActiveModel());
}

void lcPythonRegisterFile(pybind11::module_& Module)
{
	pybind11::class_<lcPythonFile> File(Module, "File", pybind11::is_final());
	File.def(pybind11::init(&lcPythonCreateFile))
		.def(pybind11::init(&lcPythonLoadFile), pybind11::arg("path"))
		.def("open", lcPythonFileOpen, pybind11::arg("path"))
		.def("save", lcPythonFileSave)
		.def("save_as", lcPythonFileSaveAs, pybind11::arg("path"))
		.def("close", &lcPythonFile::Close)
		.def("__enter__", lcPythonFileEnter, pybind11::return_value_policy::reference)
		.def("__exit__", &lcPythonFile::Exit)
		.def("__eq__", &lcPythonFile::operator==, pybind11::is_operator())
		.def_property_readonly("path", lcPythonFileGetPath)
		.def_property_readonly("title", lcPythonFileGetTitle)
		.def_property_readonly("modified", lcPythonFileGetModified)
		.def_property_readonly("models", lcPythonFileGetModels)
		.def_property_readonly("main_model", lcPythonFileGetMainModel)
		.def_property_readonly("active_model", lcPythonFileGetActiveModel);
}
