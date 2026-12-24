#pragma once

#include "lc_pythonbindings.h"
#include "lc_model.h"
#include "object.h"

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

	lcStep GetStep() const
	{
		return mModel.Get().GetCurrentStep();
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
