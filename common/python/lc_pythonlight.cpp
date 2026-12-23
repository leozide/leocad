#include "lc_global.h"
#include "lc_pythonobjecthandle.h"
#include "light.h"

static std::string lcPythonLightGetName(const lcPythonLight& Self)
{
	return Self.Get().GetName().toStdString();
}

static std::string lcPythonLightGetType(const lcPythonLight& Self)
{
	return QString(Self.Get().GetLightTypeToken()).toLower().toStdString();
}

static pybind11::tuple lcPythonLightGetPosition(const lcPythonLight& Self)
{
	return lcPythonVector(Self.Get().GetPositionAtStep(Self.GetStep()));
}

static pybind11::tuple lcPythonLightGetColor(const lcPythonLight& Self)
{
	return lcPythonVector(Self.Get().GetColorAtStep(Self.GetStep()));
}

void lcPythonRegisterLight(pybind11::module_& Module)
{
	pybind11::class_<lcPythonLight>(Module, "Light", pybind11::is_final())
		.def("__eq__", &lcPythonLight::operator==, pybind11::is_operator())
		.def_property_readonly("name", lcPythonLightGetName)
		.def_property_readonly("type", lcPythonLightGetType)
		.def_property_readonly("position", lcPythonLightGetPosition)
		.def_property_readonly("color", lcPythonLightGetColor);
}
