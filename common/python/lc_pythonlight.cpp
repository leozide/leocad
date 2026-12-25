#include "lc_global.h"
#include "lc_pythonobjecthandle.h"
#include "lc_modelhistory.h"
#include "light.h"

static std::string lcPythonLightGetName(const lcPythonLight& Self)
{
	return Self.Get().GetName().toStdString();
}

static void lcPythonLightSetName(const lcPythonLight& Self, pybind11::handle Value)
{
	const QString Name = lcPythonEditText(Value);

	if (Name.contains('"'))
		throw pybind11::value_error("A light name cannot contain double quotes.");

	auto [Model, Light] = Self.GetWithModel();

	lcPythonCheckUniqueName(Model.GetLights(), Light, Name);
	lcPythonDocumentResult(Model.SetObjectsProperty({ &Light }, lcObjectPropertyId::LightName, Name, lcModelHistoryEditMerge::None));
}

static std::string lcPythonLightGetType(const lcPythonLight& Self)
{
	return QString(Self.Get().GetLightTypeToken()).toLower().toStdString();
}

static lcPythonVector3 lcPythonLightGetPosition(const lcPythonLight& Self)
{
	return lcPythonVector(Self.Get().GetPositionAtStep(Self.GetStep()));
}

static lcPythonVector3 lcPythonLightGetColor(const lcPythonLight& Self)
{
	return lcPythonVector(Self.Get().GetColorAtStep(Self.GetStep()));
}

void lcPythonRegisterLight(pybind11::module_& Module)
{
	pybind11::class_<lcPythonLight>(Module, "Light", pybind11::is_final(),
		"A non-owning model light. Values follow the owning model's current step. Keep the file alive.")
		.def("__eq__", &lcPythonLight::operator==, pybind11::is_operator(), lcPythonEqualityDoc)
		.def_property("selected", &lcPythonLight::IsSelected, &lcPythonLight::SetSelected,
			"Whether this light is selected in its owning model.")
		.def_property("focused", &lcPythonLight::IsFocused, &lcPythonLight::SetFocused,
			"Whether this light has focus. New focus selects its position. Existing focus keeps its section.")
		.def_property("name", lcPythonLightGetName, lcPythonLightSetName,
			"Name unique among lights in this model. Assign a nonempty single line without surrounding whitespace or NUL. Double quotes are invalid.")
		.def_property_readonly("type", lcPythonLightGetType,
			"Light kind as a stable string independent of the interface language.")
		.def_property_readonly("position", lcPythonLightGetPosition,
			"Model-local light position (x, y, z) in LDraw units, with positive Z up.")
		.def_property_readonly("color", lcPythonLightGetColor,
			"Red, green and blue components as a tuple of floats.");
}
