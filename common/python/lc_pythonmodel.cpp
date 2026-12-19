#include "lc_global.h"
#include "lc_pythonbindings.h"
#include "lc_model.h"
#include "project.h"

bool lcPythonIsCurrent(const lcModel& Model)
{
	const Project* File = Model.GetProject();
	return File && lcPythonIsCurrent(*File) && !File->GetPythonLifetime().expired();
}

void lcPythonRegisterModel(pybind11::module_& Module)
{
	pybind11::class_<lcPythonModel>(Module, "Model", pybind11::is_final())
		.def("__eq__", &lcPythonModel::operator==, pybind11::is_operator())
		.def_property_readonly("name", [](const lcPythonModel& Self)
		{
			return Self.Get().GetFileName().toStdString();
		})
		.def_property_readonly("current_step", [](const lcPythonModel& Self)
		{
			return Self.Get().GetCurrentStep();
		});
}
