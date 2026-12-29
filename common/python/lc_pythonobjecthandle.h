#pragma once

#include "lc_pythonbindings.h"
#include "lc_model.h"
#include "object.h"

inline void lcPythonCheckSelection(bool Applied)
{
	if (!Applied)
		throw lcPythonDocumentError("The model already has an edit in progress.");
}

// A model may retain its identity while undo recreates an object with its old ID.
// The weak token guards the borrowed pointer independently of model history.
template<typename T, lcObjectType Type>
class lcPythonObjectHandle
{
public:
	lcPythonObjectHandle(const lcPythonModel& Model, T& Object)
		: mModel(Model), mObject(&Object), mId(Object.GetId()), mLifetime(Object.GetHandleLifetime())
	{
	}

	const T& Get() const
	{
		return GetWithModel().second;
	}

	std::pair<lcModel&, T&> GetWithModel() const
	{
		lcModel& Model = mModel.Get();

		if (mLifetime.expired() || mObject->GetType() != Type || mObject->GetId() != mId)
			throw lcPythonInvalidHandle();

		return { Model, *mObject };
	}

	bool IsSelected() const
	{
		return Get().IsSelected();
	}

	void SetSelected(pybind11::handle Value) const
	{
		auto [Model, Object] = GetWithModel();

		if (!PyBool_Check(Value.ptr()))
			throw pybind11::type_error("selected must be a bool.");

		if (Value.ptr() == Py_True)
			lcPythonCheckSelection(Model.AddToSelectionAction({ &Object }));
		else
			lcPythonCheckSelection(Model.RemoveFromSelectionAction({ &Object }));
	}

	bool IsFocused() const
	{
		return Get().IsFocused();
	}

	void SetFocused(pybind11::handle Value) const
	{
		auto [Model, Object] = GetWithModel();

		if (!PyBool_Check(Value.ptr()))
			throw pybind11::type_error("focused must be a bool.");

		const bool Focused = Value.ptr() == Py_True;

		if (Focused != Object.IsFocused())
			lcPythonCheckSelection(Model.FocusOrDeselectObjectAction(Focused ? &Object : nullptr, 0, lcSelectionMode::Single));
	}

	std::shared_ptr<Project> GetOwner() const
	{
		return mModel.GetWithOwner().second;
	}

	lcStep GetStep() const
	{
		return mModel.Get().GetCurrentStep();
	}

	static void RegisterHandle(pybind11::class_<lcPythonObjectHandle>& Class)
	{
		Class.def_property_readonly("_identity", [](const lcPythonObjectHandle& Self)
		{
			Self.Get();
			return Self.mLifetime.lock()->Id;
		});
		Class.def_property_readonly("_model", [](const lcPythonObjectHandle& Self)
		{
			Self.Get();
			return Self.mModel;
		});
	}

	bool operator==(const lcPythonObjectHandle& Other) const
	{
		return mModel == Other.mModel && mId == Other.mId &&
		       !mLifetime.owner_before(Other.mLifetime) && !Other.mLifetime.owner_before(mLifetime);
	}

private:
	lcPythonModel mModel;
	T* mObject;
	lcObjectId mId;
	std::weak_ptr<lcHandleTarget::Lifetime> mLifetime;
};

using lcPythonPiece = lcPythonObjectHandle<lcPiece, lcObjectType::Piece>;
using lcPythonCamera = lcPythonObjectHandle<lcCamera, lcObjectType::Camera>;
using lcPythonLight = lcPythonObjectHandle<lcLight, lcObjectType::Light>;

template<typename T>
void lcPythonCheckUniqueName(const std::vector<std::unique_ptr<T>>& Objects, const T& Self, const QString& Name)
{
	// The loader renames duplicates when reopening the file.
	for (const std::unique_ptr<T>& Object : Objects)
		if (Object.get() != &Self && Object->GetName() == Name)
			throw pybind11::value_error("The name is already in use by another object of this type.");
}

using lcPythonVector3 = pybind11::typing::Tuple<float, float, float>;

inline lcPythonVector3 lcPythonVector(const lcVector3& Vector)
{
	return pybind11::make_tuple(Vector.x, Vector.y, Vector.z);
}

inline float lcPythonReadFloat(pybind11::handle Value)
{
	if (PyBool_Check(Value.ptr()) || (!PyFloat_Check(Value.ptr()) && !PyLong_Check(Value.ptr())))
		throw pybind11::type_error("Expected a number.");

	const double Number = PyFloat_AsDouble(Value.ptr());

	if (PyErr_Occurred())
		throw pybind11::error_already_set();

	if (!std::isfinite(Number) || std::abs(Number) > std::numeric_limits<float>::max())
		throw pybind11::value_error("Expected a finite single-precision number.");

	return static_cast<float>(Number);
}

inline pybind11::tuple lcPythonComponents(pybind11::handle Value, size_t Count)
{
	if (!PyTuple_Check(Value.ptr()) && !PyList_Check(Value.ptr()))
		throw pybind11::type_error("Expected a tuple or list.");

	pybind11::tuple Components = pybind11::reinterpret_steal<pybind11::tuple>(PySequence_Tuple(Value.ptr()));

	if (!Components)
		throw pybind11::error_already_set();

	if (Components.size() != Count)
		throw pybind11::value_error("Incorrect number of components.");

	return Components;
}

template<typename T>
T lcPythonReadVector(pybind11::handle Value, int Count)
{
	const pybind11::tuple Components = lcPythonComponents(Value, Count);
	T Vector;

	for (int Index = 0; Index < Count; Index++)
		Vector[Index] = lcPythonReadFloat(Components[Index]);

	return Vector;
}
