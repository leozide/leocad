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
		mModel.Get();
		if (mLifetime.expired() || mObject->GetType() != Type || mObject->GetId() != mId)
			throw lcPythonInvalidHandle();

		return *mObject;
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

using lcPythonVector3 = pybind11::typing::Tuple<float, float, float>;

inline lcPythonVector3 lcPythonVector(const lcVector3& Vector)
{
	return pybind11::make_tuple(Vector.x, Vector.y, Vector.z);
}
