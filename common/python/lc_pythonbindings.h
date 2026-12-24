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

class lcPythonModel
{
public:
	lcPythonModel(const std::shared_ptr<Project>& Owner, lcModel& Model);
	lcModel& Get() const;
	bool operator==(const lcPythonModel& Other) const;

private:
	lcModel* mModel;
	std::weak_ptr<Project> mProject;
	std::weak_ptr<lcHandleTarget::Lifetime> mModelLifetime;
};

class lcPythonFile
{
public:
	explicit lcPythonFile(const std::shared_ptr<Project>& Owner);

	const std::shared_ptr<Project>& Get() const;
	bool operator==(const lcPythonFile& Other) const;

private:
	std::shared_ptr<Project> mProject;
};

void lcPythonRegisterCamera(pybind11::module_& Module);
void lcPythonRegisterFile(pybind11::module_& Module);
void lcPythonRegisterLight(pybind11::module_& Module);
void lcPythonRegisterModel(pybind11::module_& Module);
void lcPythonRegisterPiece(pybind11::module_& Module);
