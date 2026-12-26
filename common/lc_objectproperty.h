#pragma once

enum class lcObjectPropertyId
{
	PieceId,
	PieceColor,
	PieceStepShow,
	PieceStepHide,
	CameraName,
	CameraProjection,
	CameraFOV,
	CameraNear,
	CameraFar,
	CameraPositionX,
	CameraPositionY,
	CameraPositionZ,
	CameraTargetX,
	CameraTargetY,
	CameraTargetZ,
	CameraUpX,
	CameraUpY,
	CameraUpZ,
	LightName,
	LightType,
	LightColor,
	LightBlenderPower,
	LightPOVRayPower,
	LightCastShadow,
	LightPOVRayFadeDistance,
	LightPOVRayFadePower,
	LightBlenderRadius,
	LightBlenderAngle,
	LightAreaSizeX,
	LightAreaSizeY,
	LightSpotConeAngle,
	LightSpotPenumbraAngle,
	LightPOVRaySpotTightness,
	LightAreaShape,
	LightPOVRayAreaGridX,
	LightPOVRayAreaGridY,
	ObjectPositionX,
	ObjectPositionY,
	ObjectPositionZ,
	ObjectRotationX,
	ObjectRotationY,
	ObjectRotationZ,
	Count
};

enum class lcFloatPropertySnap
{
	Auto,
	PiecePositionXY,
	PiecePositionZ,
	Position,
	Rotation
};

template<typename T>
struct lcObjectPropertyKey
{
	lcStep Step;
	T Value;

	bool operator==(const lcObjectPropertyKey& Other) const
	{
		return Step == Other.Step && Value == Other.Value;
	}
};

template<typename T>
class lcObjectProperty
{
public:
	lcObjectProperty() = default;

	explicit lcObjectProperty(const T& DefaultValue)
		: mValue(DefaultValue)
	{
	}

	operator const T& () const
	{
		return mValue;
	}

	bool operator==(const lcObjectProperty& Other) const
	{
		// For animated properties mValue is only the sample cached by Update().
		return mKeys == Other.mKeys && (!mKeys.empty() || mValue == Other.mValue);
	}

	void SetValue(const T& Value)
	{
		mValue = Value;
	}

	void RemoveAllKeys()
	{
		mKeys.clear();
	}

	lcStep GetLastKeyFrame() const
	{
		return mKeys.empty() ? 0 : mKeys.back().Step;
	}

	// A missing step reads the cached value without evaluating keys.
	const T& GetValue(std::optional<lcStep> Step) const;
	void Update(lcStep Step);
	bool ChangeKey(const T& Value, lcStep Step, bool AddKey);
	void InsertTime(lcStep Start, lcStep Time);
	void RemoveTime(lcStep Start, lcStep Time);
	bool HasKeyFrame(lcStep Time) const;
	bool SetKeyFrame(lcStep Time, bool KeyFrame);

	void Save(QTextStream& Stream, const char* ObjectName, const char* VariableName, bool SaveEmpty) const;
	bool Load(QTextStream& Stream, const QString& Token, const char* VariableName);

protected:
	T mValue;
	std::vector<lcObjectPropertyKey<T>> mKeys;
};
