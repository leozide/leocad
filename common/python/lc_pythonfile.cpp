#include "lc_global.h"
#include "lc_pythonbindings.h"
#include "lc_model.h"
#include "project.h"

bool lcPythonIsCurrent(const Project& File)
{
	return gApplication && lcGetActiveProject() == &File;
}

static std::optional<lcPythonFile> lcPythonCurrentFile(const pybind11::type&)
{
	lcPythonRuntime::CheckApi();
	Project* File = gApplication ? lcGetActiveProject() : nullptr;
	if (!File)
		return std::nullopt;

	return lcPythonFile(*File);
}

static std::optional<lcPythonModel> lcPythonOptionalModel(lcModel* Model)
{
	if (!Model)
		return std::nullopt;

	return lcPythonModel(*Model);
}

void lcPythonRegisterFile(pybind11::module_& Module)
{
	pybind11::class_<lcPythonFile> File(Module, "File", pybind11::is_final());
	const pybind11::object ClassMethod = pybind11::module_::import("builtins").attr("classmethod");
	File.attr("current") = ClassMethod(pybind11::cpp_function(lcPythonCurrentFile, pybind11::name("current")));

	File.def("__eq__", &lcPythonFile::operator==, pybind11::is_operator())
		.def_property_readonly("path", [](const lcPythonFile& Self) -> std::optional<std::string>
		{
			const QString Path = Self.Get().GetFileName();
			if (Path.isEmpty())
				return std::nullopt;

			return Path.toStdString();
		})
		.def_property_readonly("title", [](const lcPythonFile& Self)
		{
			return Self.Get().GetTitle().toStdString();
		})
		.def_property_readonly("modified", [](const lcPythonFile& Self)
		{
			return Self.Get().IsModified();
		})
		.def_property_readonly("models", [](const lcPythonFile& Self)
		{
			const std::vector<std::unique_ptr<lcModel>>& Models = Self.Get().GetModels();
			pybind11::tuple Snapshot(Models.size());

			for (size_t Index = 0; Index < Models.size(); Index++)
				Snapshot[Index] = lcPythonModel(*Models[Index]);

			return Snapshot;
		})
		.def_property_readonly("main_model", [](const lcPythonFile& Self)
		{
			return lcPythonOptionalModel(Self.Get().GetMainModel());
		})
		.def_property_readonly("active_model", [](const lcPythonFile& Self)
		{
			return lcPythonOptionalModel(Self.Get().GetActiveModel());
		});
}
