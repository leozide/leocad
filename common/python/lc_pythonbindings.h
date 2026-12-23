#pragma once

#include "lc_pythonprivate.h"
#include "lc_handletarget.h"
#include "lc_pythonruntime.h"

class Project;
class lcModel;

class lcPythonInvalidHandle : public std::runtime_error
{
public:
	lcPythonInvalidHandle() : std::runtime_error("The referenced LeoCAD object is no longer available.") {}
};

bool lcPythonIsCurrent(const Project& File);
bool lcPythonIsCurrent(const lcModel& Model);

template<typename T>
class lcPythonHandle
{
public:
	explicit lcPythonHandle(T& Object)
		: mObject(&Object), mLifetime(Object.GetHandleLifetime())
	{
	}

	T& Get() const
	{
		lcPythonRuntime::CheckApi();
		if (mLifetime.expired() || !lcPythonIsCurrent(*mObject))
			throw lcPythonInvalidHandle();

		return *mObject;
	}

	bool operator==(const lcPythonHandle& Other) const
	{
		lcPythonRuntime::CheckApi();
		// Ownership order compares control blocks even after both tokens expire.
		return !mLifetime.owner_before(Other.mLifetime) && !Other.mLifetime.owner_before(mLifetime);
	}

private:
	T* mObject;
	std::weak_ptr<lcHandleTarget::Lifetime> mLifetime;
};

using lcPythonFile = lcPythonHandle<Project>;
using lcPythonModel = lcPythonHandle<lcModel>;

void lcPythonRegisterCamera(pybind11::module_& Module);
void lcPythonRegisterFile(pybind11::module_& Module);
void lcPythonRegisterLight(pybind11::module_& Module);
void lcPythonRegisterModel(pybind11::module_& Module);
void lcPythonRegisterPiece(pybind11::module_& Module);
