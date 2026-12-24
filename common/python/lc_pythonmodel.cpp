#include "lc_global.h"
#include "lc_pythonobjecthandle.h"
#include "camera.h"
#include "light.h"
#include "piece.h"
#include "project.h"

lcPythonModel::lcPythonModel(const std::shared_ptr<Project>& Owner, lcModel& Model)
	: mModel(&Model), mProject(Owner), mModelLifetime(Model.GetHandleLifetime())
{
}

lcModel& lcPythonModel::Get() const
{
	lcPythonRuntime::CheckApi();
	const std::shared_ptr<Project> Owner = mProject.lock();

	if (!Owner || mModelLifetime.expired() || mModel->GetProject() != Owner.get())
		throw lcPythonInvalidHandle();

	return *mModel;
}

bool lcPythonModel::operator==(const lcPythonModel& Other) const
{
	lcPythonRuntime::CheckApi();
	return !mModelLifetime.owner_before(Other.mModelLifetime) && !Other.mModelLifetime.owner_before(mModelLifetime) &&
	       !mProject.owner_before(Other.mProject) && !Other.mProject.owner_before(mProject);
}

static std::string lcPythonModelGetName(const lcPythonModel& Self)
{
	return Self.Get().GetFileName().toStdString();
}

static lcStep lcPythonModelGetCurrentStep(const lcPythonModel& Self)
{
	return Self.Get().GetCurrentStep();
}

template<typename Handle, typename T>
static pybind11::tuple lcPythonModelSnapshot(const lcPythonModel& Self, const std::vector<std::unique_ptr<T>>& Objects)
{
	pybind11::tuple Snapshot(Objects.size());

	for (size_t Index = 0; Index < Objects.size(); Index++)
		Snapshot[Index] = Handle(Self, *Objects[Index]);

	return Snapshot;
}

static pybind11::tuple lcPythonModelGetPieces(const lcPythonModel& Self)
{
	return lcPythonModelSnapshot<lcPythonPiece>(Self, Self.Get().GetPieces());
}

static pybind11::tuple lcPythonModelGetCameras(const lcPythonModel& Self)
{
	return lcPythonModelSnapshot<lcPythonCamera>(Self, Self.Get().GetCameras());
}

static pybind11::tuple lcPythonModelGetLights(const lcPythonModel& Self)
{
	return lcPythonModelSnapshot<lcPythonLight>(Self, Self.Get().GetLights());
}

void lcPythonRegisterModel(pybind11::module_& Module)
{
	pybind11::class_<lcPythonModel>(Module, "Model", pybind11::is_final())
		.def("__eq__", &lcPythonModel::operator==, pybind11::is_operator())
		.def_property_readonly("name", lcPythonModelGetName)
		.def_property_readonly("current_step", lcPythonModelGetCurrentStep)
		.def_property_readonly("pieces", lcPythonModelGetPieces)
		.def_property_readonly("cameras", lcPythonModelGetCameras)
		.def_property_readonly("lights", lcPythonModelGetLights);
}
