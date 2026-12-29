#pragma once

#include "lc_pythonprivate.h"
#include "lc_handletarget.h"
#include "lc_pythonruntime.h"
#include "lc_result.h"

class Project;
class lcModel;

int lcPythonReadColorIndex(pybind11::handle Value);
QSize lcPythonImageSize(pybind11::handle Width, pybind11::handle Height);
std::vector<lcVector3> lcPythonVisiblePoints(const lcModel& Model);
lcStep lcPythonStep(const lcModel& Model, pybind11::handle Value);
QString lcPythonEditText(pybind11::handle Value);
void lcPythonCheckFileEdit(const std::shared_ptr<Project>& Target);

class lcPythonDocumentError : public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

template <typename T>
T lcPythonDocumentResult(const lcResult<T>& Result)
{
	if (!Result)
		throw lcPythonDocumentError(Result.error().toStdString());

	if constexpr (!std::is_void_v<T>)
		return Result.value();
}

class lcPythonInvalidHandle : public std::runtime_error
{
public:
	lcPythonInvalidHandle() : std::runtime_error("The referenced LeoCAD object is no longer available.") {}
};

inline constexpr char lcPythonEqualityDoc[] =
	"Compare native identities, even after invalidation. Handles are unhashable.";

class lcPythonModel
{
public:
	lcPythonModel(const std::shared_ptr<Project>& Owner, lcModel& Model);
	lcModel& Get() const;
	std::pair<lcModel&, std::shared_ptr<Project>> GetWithOwner() const;
	bool operator==(const lcPythonModel& Other) const;

private:
	lcModel* mModel;
	std::weak_ptr<Project> mProject;
	std::weak_ptr<lcHandleTarget::Lifetime> mModelLifetime;
};

struct lcPythonEdit
{
	lcPythonModel Model;
	QString Label;
	std::optional<bool> AddKeysOverride;
	std::shared_ptr<Project> Owner;

	bool Begin();
	void Finish(bool Accept);
};

class lcPythonFile
{
public:
	explicit lcPythonFile(const std::shared_ptr<Project>& Owner);

	const std::shared_ptr<Project>& Get() const;
	bool operator==(const lcPythonFile& Other) const;
	void Close() const;
	void Exit(pybind11::handle, pybind11::handle, pybind11::handle) const;

private:
	std::shared_ptr<Project> mProject;
};

QString lcPythonFilePath(pybind11::handle Path);
lcPythonFile lcPythonCreateFile();

pybind11::object lcPythonRegisterEnum(const pybind11::object& Owner, const char* Name, const char* Members, const char* Doc);
void lcPythonRegisterApplication(pybind11::module_& Module);
void lcPythonRegisterCamera(pybind11::module_& Module);
void lcPythonRegisterFile(pybind11::module_& Module);
void lcPythonRegisterLibrary(pybind11::module_& Module);
void lcPythonRegisterLight(pybind11::module_& Module);
void lcPythonRegisterModel(pybind11::module_& Module);
void lcPythonRegisterPiece(pybind11::module_& Module);
