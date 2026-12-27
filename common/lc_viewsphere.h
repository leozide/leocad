#pragma once

#include "lc_math.h"
#include "lc_context.h"
#include <bitset>

enum class lcViewSphereLocation
{
	TopLeft,
	TopRight,
	BottomLeft,
	BottomRight
};

class lcViewSphere
{
public:
	lcViewSphere(lcView* View);

	void Draw(const lcMatrix44& WorldViewMatrix);
	bool OnMouseMove();
	bool OnLeftButtonUp();
	bool OnLeftButtonDown();
	bool IsDragging() const;

	static void CreateResources(lcContext* Context);
	static void DestroyResources(lcContext* Context);

protected:
	void UpdateSettings();
	static lcMatrix44 GetViewMatrix(lcMatrix44 WorldViewMatrix);
	lcMatrix44 GetProjectionMatrix() const;
	std::bitset<6> GetIntersectionFlags(lcVector3& Intersection) const;

	lcView* const mView = nullptr;

	int mSize = 1;
	bool mEnabled = false;
	lcViewSphereLocation mLocation = lcViewSphereLocation::TopRight;

	int mMouseDownX = 0;
	int mMouseDownY = 0;
	bool mMouseDown = false;

	lcVector3 mIntersection;
	std::bitset<6> mIntersectionFlags;

	static lcTexture* mTexture;
	static lcVertexBuffer mVertexBuffer;
	static lcIndexBuffer mIndexBuffer;
	static int mSphereIndexCount;
	static const float mRadius;
	static const float mHighlightRadius;
	static const int mSubdivisions;
};
