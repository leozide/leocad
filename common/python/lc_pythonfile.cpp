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

static std::optional<lcPythonFile> lcPythonGetCurrentFile()
{
	lcPythonRuntime::CheckApi();
	if (!lcGetActiveProject())
		return std::nullopt;

	return lcPythonFile(gApplication->GetProject());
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
	File.def("__eq__", &lcPythonFile::operator==, pybind11::is_operator())
		.def_property_readonly("path", lcPythonFileGetPath)
		.def_property_readonly("title", lcPythonFileGetTitle)
		.def_property_readonly("modified", lcPythonFileGetModified)
		.def_property_readonly("models", lcPythonFileGetModels)
		.def_property_readonly("main_model", lcPythonFileGetMainModel)
		.def_property_readonly("active_model", lcPythonFileGetActiveModel);

	Module.def("get_current_file", lcPythonGetCurrentFile);
}
