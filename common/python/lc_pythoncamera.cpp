#include "lc_global.h"
#include "lc_pythonobjecthandle.h"
#include "camera.h"

static std::string lcPythonCameraGetName(const lcPythonCamera& Self)
{
	return Self.Get().GetName().toStdString();
}

static pybind11::tuple lcPythonCameraGetPosition(const lcPythonCamera& Self)
{
	return lcPythonVector(Self.Get().GetPositionAtStep(Self.GetStep()));
}

static pybind11::tuple lcPythonCameraGetTarget(const lcPythonCamera& Self)
{
	return lcPythonVector(Self.Get().GetTargetPositionAtStep(Self.GetStep()));
}

static pybind11::tuple lcPythonCameraGetUp(const lcPythonCamera& Self)
{
	return lcPythonVector(Self.Get().GetUpVectorAtStep(Self.GetStep()));
}

static float lcPythonCameraGetFovDegrees(const lcPythonCamera& Self)
{
	return Self.Get().m_fovy;
}

static bool lcPythonCameraGetOrthographic(const lcPythonCamera& Self)
{
	return Self.Get().GetProjection() == lcCameraProjection::Orthographic;
}

void lcPythonRegisterCamera(pybind11::module_& Module)
{
	pybind11::class_<lcPythonCamera>(Module, "Camera", pybind11::is_final())
		.def("__eq__", &lcPythonCamera::operator==, pybind11::is_operator())
		.def_property_readonly("name", lcPythonCameraGetName)
		.def_property_readonly("position", lcPythonCameraGetPosition)
		.def_property_readonly("target", lcPythonCameraGetTarget)
		.def_property_readonly("up", lcPythonCameraGetUp)
		.def_property_readonly("fov_degrees", lcPythonCameraGetFovDegrees)
		.def_property_readonly("orthographic", lcPythonCameraGetOrthographic);
}
