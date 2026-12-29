#pragma once

#include "lc_handletarget.h"
#include "lc_math.h"
#include "lc_objectproperty.h"

enum class lcObjectType
{
	Piece,
	Camera,
	Light
};

enum class lcObjectId : uint32_t;

struct lcObjectSection
{
	lcObject* Object = nullptr;
	quint32 Section = 0;
};

struct lcPieceRayTest
{
	const lcPieceData* PieceData = nullptr;
	lcMatrix44 Transform;
	lcVector3 Plane;

	// Models that use each other can have hundreds of thousands of copies in the same place, so each mesh and model is only tested once with the same line.
	// Returns true if there is a result, and repeats it like another test would if it was a hit that is still the closest one.
	bool FindResult(const void* Object, const lcVector3& Start, const lcVector3& End, float& MinDistance, bool& Hit);
	void AddResult(const void* Object, const lcVector3& Start, const lcVector3& End, float MinDistance, bool Hit);

	// The results are only valid until something changes, so each search starts without them.
	void ClearResults()
	{
		mResults.clear();
	}

	size_t GetResultCount() const
	{
		return mResults.size();
	}

private:
	using lcKey = std::pair<const void*, std::array<quint32, 6>>;

	struct lcHit
	{
		bool Valid;
		float Distance;
		const lcPieceData* PieceData;
		lcMatrix44 Transform;
		lcVector3 Plane;
	};

	static lcKey GetKey(const void* Object, const lcVector3& Start, const lcVector3& End);

	std::map<lcKey, lcHit> mResults;
};

struct lcObjectRayTest
{
	lcCamera* ViewCamera;
	bool PiecesOnly;
	bool IgnoreSelected;
	lcVector3 Start;
	lcVector3 End;
	float Distance = FLT_MAX;
	lcObjectSection ObjectSection;
	lcPieceRayTest PieceRayTest;
};

struct lcObjectBoxTest
{
	lcCamera* ViewCamera;
	lcVector4 Planes[6];
	std::vector<lcObject*> Objects;
};

#define LC_OBJECT_TRANSFORM_MOVE_X    0x001
#define LC_OBJECT_TRANSFORM_MOVE_Y    0x002
#define LC_OBJECT_TRANSFORM_MOVE_Z    0x004
#define LC_OBJECT_TRANSFORM_MOVE_XYZ (LC_OBJECT_TRANSFORM_MOVE_X | LC_OBJECT_TRANSFORM_MOVE_Y | LC_OBJECT_TRANSFORM_MOVE_Z)
#define LC_OBJECT_TRANSFORM_ROTATE_X  0x010
#define LC_OBJECT_TRANSFORM_ROTATE_Y  0x020
#define LC_OBJECT_TRANSFORM_ROTATE_Z  0x040
#define LC_OBJECT_TRANSFORM_ROTATE_XYZ (LC_OBJECT_TRANSFORM_ROTATE_X | LC_OBJECT_TRANSFORM_ROTATE_Y | LC_OBJECT_TRANSFORM_ROTATE_Z)
#define LC_OBJECT_TRANSFORM_SCALE_X   0x100
#define LC_OBJECT_TRANSFORM_SCALE_Y   0x200
#define LC_OBJECT_TRANSFORM_SCALE_Z   0x400
#define LC_OBJECT_TRANSFORM_SCALE_XYZ (LC_OBJECT_TRANSFORM_SCALE_X | LC_OBJECT_TRANSFORM_SCALE_Y | LC_OBJECT_TRANSFORM_SCALE_Z)

#define LC_OBJECT_SECTION_INVALID 0xffffffff

class lcObject : public lcHandleTarget
{
public:
	lcObject(lcObjectType ObjectType);
	virtual ~lcObject();

	lcObject(const lcObject&) = delete;
	lcObject(lcObject&&) = delete;
	lcObject& operator=(const lcObject&) = delete;
	lcObject& operator=(lcObject&&) = delete;

public:
	bool IsPiece() const
	{
		return mObjectType == lcObjectType::Piece;
	}

	bool IsCamera() const
	{
		return mObjectType == lcObjectType::Camera;
	}

	bool IsLight() const
	{
		return mObjectType == lcObjectType::Light;
	}

	lcObjectType GetType() const
	{
		return mObjectType;
	}

	lcObjectId GetId() const
	{
		return mId;
	}

	bool IsSelected() const
	{
		return mSelected;
	}

	void SetSelected(bool Selected)
	{
		mSelected = Selected;

		if (!Selected)
			mFocusedSection = LC_OBJECT_SECTION_INVALID;
	}

	bool IsFocused() const
	{
		return mFocusedSection != LC_OBJECT_SECTION_INVALID;
	}

	bool IsFocused(quint32 Section) const
	{
		return mFocusedSection == Section;
	}

	void SetFocused(quint32 Section, bool Focused)
	{
		if (Focused)
		{
			mFocusedSection = Section;
			mSelected = true;
		}
		else
			mFocusedSection = LC_OBJECT_SECTION_INVALID;
	}

	quint32 GetFocusSection() const
	{
		return mFocusedSection;
	}

	virtual void UpdatePosition(lcStep Step) = 0;
	virtual quint32 GetAllowedTransforms() const = 0;
	virtual lcVector3 GetSectionPosition(quint32 Section) const = 0;
	virtual void RayTest(lcObjectRayTest& ObjectRayTest) const = 0;
	virtual void BoxTest(lcObjectBoxTest& ObjectBoxTest) const = 0;
	virtual void DrawInterface(lcContext* Context, const lcScene& Scene) const = 0;
	virtual QVariant GetPropertyValue(lcObjectPropertyId PropertyId, std::optional<lcStep> Step) const = 0;
	virtual bool SetPropertyValue(lcObjectPropertyId PropertyId, lcStep Step, bool AddKey, QVariant Value) = 0;
	virtual bool HasKeyFrame(lcObjectPropertyId PropertyId, lcStep Time) const = 0;
	virtual lcStep GetLastStep() const = 0;
	virtual bool SetKeyFrame(lcObjectPropertyId PropertyId, lcStep Time, bool KeyFrame) = 0;
	virtual void RemoveKeyFrames() = 0;
	virtual QString GetName() const = 0;

	static bool SupportsKeyFrames(lcObjectPropertyId PropertyId);
	static QString GetCheckpointString(lcObjectPropertyId PropertyId);

private:
	lcObjectType mObjectType;

protected:
	bool mHidden = false;
	bool mSelected = false;
	quint32 mFocusedSection = LC_OBJECT_SECTION_INVALID;
	lcObjectId mId = static_cast<lcObjectId>(0);

	static lcObjectId mNextId;
};
