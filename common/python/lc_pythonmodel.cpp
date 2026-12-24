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

std::pair<lcModel&, std::shared_ptr<Project>> lcPythonModel::GetWithOwner() const
{
	lcPythonRuntime::CheckApi();
	std::shared_ptr<Project> Owner = mProject.lock();

	if (!Owner || mModelLifetime.expired() || mModel->GetProject() != Owner.get())
		throw lcPythonInvalidHandle();

	return { *mModel, std::move(Owner) };
}

lcModel& lcPythonModel::Get() const
{
	return GetWithOwner().first;
}

bool lcPythonModel::operator==(const lcPythonModel& Other) const
{
	lcPythonRuntime::CheckApi();
	return !mModelLifetime.owner_before(Other.mModelLifetime) && !Other.mModelLifetime.owner_before(mModelLifetime) &&
	       !mProject.owner_before(Other.mProject) && !Other.mProject.owner_before(mProject);
}

QString lcPythonEditText(pybind11::handle Value)
{
	lcPythonRuntime::CheckApi();

	if (!PyUnicode_Check(Value.ptr()))
		throw pybind11::type_error("Expected a string.");

	const QString Text = QString::fromStdString(Value.cast<std::string>());

	if (Text.isEmpty() || Text.trimmed() != Text || Text.contains(QChar::Null) || Text.contains('\r') || Text.contains('\n'))
		throw pybind11::value_error("Expected nonempty single-line text without surrounding whitespace or NUL.");

	return Text;
}

struct lcPythonEdit
{
	lcPythonModel Model;
	QString Label;
	std::shared_ptr<Project> Owner;
};

// Only an entered context pins its file. Keep it alive even if Python drops the
// context after calling __enter__ directly, and unwind it at the execution boundary.
static std::shared_ptr<lcPythonEdit> lcPythonActiveEdit;

void lcPythonCheckNotEditing()
{
	lcPythonRuntime::CheckApi();

	if (lcPythonActiveEdit)
		throw lcPythonDocumentError("This operation is unavailable during a model edit.");
}

static void lcPythonBeginEdit(lcModel& Model)
{
	if (!Model.BeginScriptEdit())
		throw lcPythonDocumentError("The model already has an edit in progress.");
}

static void lcPythonEnterEdit(const std::shared_ptr<lcPythonEdit>& Edit)
{
	lcPythonCheckNotEditing();
	auto [Model, Owner] = Edit->Model.GetWithOwner();

	lcPythonBeginEdit(Model);
	Edit->Owner = std::move(Owner);
	lcPythonActiveEdit = Edit;
}

static void lcPythonFinishEdit(bool Accept)
{
	lcPythonActiveEdit->Model.Get().EndScriptEdit(lcPythonActiveEdit->Label, Accept);
	lcPythonActiveEdit->Owner.reset();
	lcPythonActiveEdit.reset();
}

bool lcPythonCancelEdit()
{
	if (!lcPythonActiveEdit)
		return false;

	lcPythonFinishEdit(false);
	return true;
}

static void lcPythonExitEdit(lcPythonEdit& Edit, pybind11::handle Type, pybind11::handle, pybind11::handle)
{
	lcPythonRuntime::CheckApi();

	if (lcPythonActiveEdit.get() != &Edit)
		throw lcPythonDocumentError("This edit is not active.");

	lcPythonFinishEdit(Type.is_none());
}

void lcPythonSetProperty(lcModel& Model, lcObject& Object, lcObjectPropertyId PropertyId, const QVariant& Value)
{
	if (lcPythonActiveEdit && &lcPythonActiveEdit->Model.Get() != &Model)
		throw lcPythonDocumentError("An edit can only change its own model.");

	if (Object.GetPropertyValue(PropertyId) == Value)
		return;

	if (lcPythonActiveEdit)
	{
		Model.ApplyObjectProperty(Object, PropertyId, Value, false);
		return;
	}

	const QString Description = lcObject::GetCheckpointString(PropertyId);
	lcPythonBeginEdit(Model);

	try
	{
		Model.ApplyObjectProperty(Object, PropertyId, Value, false);
	}
	catch (...)
	{
		Model.EndScriptEdit(Description, false);
		throw;
	}

	Model.EndScriptEdit(Description, true);
}

static lcPythonEdit lcPythonModelEdit(const lcPythonModel& Self, pybind11::handle Label)
{
	Self.Get();
	return lcPythonEdit{ Self, lcPythonEditText(Label), nullptr };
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
static pybind11::typing::Tuple<Handle, pybind11::ellipsis> lcPythonModelSnapshot(const lcPythonModel& Self, const std::vector<std::unique_ptr<T>>& Objects)
{
	pybind11::typing::Tuple<Handle, pybind11::ellipsis> Snapshot(Objects.size());

	for (size_t Index = 0; Index < Objects.size(); Index++)
		Snapshot[Index] = Handle(Self, *Objects[Index]);

	return Snapshot;
}

static pybind11::typing::Tuple<lcPythonPiece, pybind11::ellipsis> lcPythonModelGetPieces(const lcPythonModel& Self)
{
	return lcPythonModelSnapshot<lcPythonPiece>(Self, Self.Get().GetPieces());
}

static pybind11::typing::Tuple<lcPythonCamera, pybind11::ellipsis> lcPythonModelGetCameras(const lcPythonModel& Self)
{
	return lcPythonModelSnapshot<lcPythonCamera>(Self, Self.Get().GetCameras());
}

static pybind11::typing::Tuple<lcPythonLight, pybind11::ellipsis> lcPythonModelGetLights(const lcPythonModel& Self)
{
	return lcPythonModelSnapshot<lcPythonLight>(Self, Self.Get().GetLights());
}

void lcPythonRegisterModel(pybind11::module_& Module)
{
	pybind11::class_<lcPythonEdit, std::shared_ptr<lcPythonEdit>>(Module, "_Edit", pybind11::is_final())
		.def("__enter__", lcPythonEnterEdit)
		.def("__exit__", lcPythonExitEdit);

	pybind11::class_<lcPythonModel>(Module, "Model", pybind11::is_final(),
		"A non-owning model handle from a file. Keep its File alive. Reloading or removing the model invalidates the handle.")
		.def("__eq__", &lcPythonModel::operator==, pybind11::is_operator(), lcPythonEqualityDoc)
		.def("edit", lcPythonModelEdit, pybind11::arg("label"),
			"Group writes to this model into one undo entry. Use with model.edit(label) and a nonempty single-line label. "
			"An escaping exception rolls back the group. Nesting, writes to other models, switching, reloading, saving, closing and leocad.exit() raise DocumentError.")
		.def_property_readonly("name", lcPythonModelGetName,
			"Filename shown for the model in the model list.")
		.def_property_readonly("current_step", lcPythonModelGetCurrentStep,
			"Current editing step used to sample the animated scene.")
		.def_property_readonly("pieces", lcPythonModelGetPieces,
			"Snapshot of piece handles in model order, including hidden pieces and other steps. Each submodel instance counts once.")
		.def_property_readonly("cameras", lcPythonModelGetCameras,
			"Snapshot of model cameras in order, excluding temporary view cameras.")
		.def_property_readonly("lights", lcPythonModelGetLights,
			"Snapshot of model lights in order.");
}
