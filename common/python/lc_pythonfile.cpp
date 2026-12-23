#include "lc_global.h"
#include "lc_pythonbindings.h"
#include "lc_model.h"
#include "project.h"

bool lcPythonIsCurrent(const Project& File)
{
	return gApplication && lcGetActiveProject() == &File;
}

static std::optional<lcPythonFile> lcPythonFileCurrent(const pybind11::type&)
{
	lcPythonRuntime::CheckApi();
	Project* File = gApplication ? lcGetActiveProject() : nullptr;
	if (!File)
		return std::nullopt;

	return lcPythonFile(*File);
}

static std::optional<std::string> lcPythonFileGetPath(const lcPythonFile& Self)
{
	const QString Path = Self.Get().GetFileName();
	if (Path.isEmpty())
		return std::nullopt;

	return Path.toStdString();
}

static std::string lcPythonFileGetTitle(const lcPythonFile& Self)
{
	return Self.Get().GetTitle().toStdString();
}

static bool lcPythonFileGetModified(const lcPythonFile& Self)
{
	return Self.Get().IsModified();
}

static pybind11::tuple lcPythonFileGetModels(const lcPythonFile& Self)
{
	const std::vector<std::unique_ptr<lcModel>>& Models = Self.Get().GetModels();
	pybind11::tuple Snapshot(Models.size());

	for (size_t Index = 0; Index < Models.size(); Index++)
		Snapshot[Index] = lcPythonModel(*Models[Index]);

	return Snapshot;
}

static std::optional<lcPythonModel> lcPythonOptionalModel(lcModel* Model)
{
	if (!Model)
		return std::nullopt;

	return lcPythonModel(*Model);
}

static std::optional<lcPythonModel> lcPythonFileGetMainModel(const lcPythonFile& Self)
{
	return lcPythonOptionalModel(Self.Get().GetMainModel());
}

static std::optional<lcPythonModel> lcPythonFileGetActiveModel(const lcPythonFile& Self)
{
	return lcPythonOptionalModel(Self.Get().GetActiveModel());
}

void lcPythonRegisterFile(pybind11::module_& Module)
{
	pybind11::class_<lcPythonFile> File(Module, "File", pybind11::is_final());
	const pybind11::object ClassMethod = pybind11::module_::import("builtins").attr("classmethod");
	File.attr("current") = ClassMethod(pybind11::cpp_function(lcPythonFileCurrent, pybind11::name("current")));

	File.def("__eq__", &lcPythonFile::operator==, pybind11::is_operator())
		.def_property_readonly("path", lcPythonFileGetPath)
		.def_property_readonly("title", lcPythonFileGetTitle)
		.def_property_readonly("modified", lcPythonFileGetModified)
		.def_property_readonly("models", lcPythonFileGetModels)
		.def_property_readonly("main_model", lcPythonFileGetMainModel)
		.def_property_readonly("active_model", lcPythonFileGetActiveModel);
}
