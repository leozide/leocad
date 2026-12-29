#pragma once

#include "lc_math.h"

#define LC_MAX_COLOR_NAME 64
#define LC_COLOR_DIRECT 0x80000000
#define LC_COLOR_LDRAW_DIRECT 0x02000000
#define LC_COLOR_NOCOLOR 0xffffffff
#define LC_STUD_CYLINDER_COLOR_CODE 4242

struct lcColor
{
	quint32 Code;
	int Group;
	bool Translucent = false;
	bool Chrome = false;
	bool Rubber = false;
	bool Adjusted = false;
	lcVector4 Value;
	lcVector4 Edge;
	char Name[LC_MAX_COLOR_NAME];
	char SafeName[LC_MAX_COLOR_NAME];
};

enum
{
	LC_COLORGROUP_SOLID,
	LC_COLORGROUP_TRANSLUCENT,
	LC_COLORGROUP_SPECIAL,
	LC_NUM_COLORGROUPS
};

struct lcColorGroup
{
	std::vector<int> Colors;
	QString Name;
};

extern std::vector<lcColor> gColorList;
extern lcColorGroup gColorGroups[LC_NUM_COLORGROUPS];
extern int gEdgeColor;
extern int gDefaultColor;

void lcLoadDefaultColors(lcStudStyle StudStyle);
bool lcLoadColorFile(lcFile& File, lcStudStyle StudStyle);
int lcFindColorIndex(quint32 ColorCode);
int lcGetColorIndex(quint32 ColorCode);

// Returns false for codes that are not in the configuration file and only have a default color.
bool lcIsKnownColor(quint32 ColorCode);

inline bool lcIsDirectColor(quint32 ColorCode)
{
	// LDraw files use the first form, LeoCAD uses the second one for the colors that it adds to the color list.
	return (ColorCode & 0xff000000) == LC_COLOR_LDRAW_DIRECT || (ColorCode & 0xff000000) == LC_COLOR_DIRECT;
}

inline quint32 lcGetColorCode(int ColorIndex)
{
	return gColorList[ColorIndex].Code;
}

// Changes when a color gets another value.
quint32 lcGetColorsRevision();

inline bool lcIsColorTranslucent(size_t ColorIndex)
{
	return gColorList[ColorIndex].Translucent;
}

inline bool lcIsColorChrome(size_t ColorIndex)
{
	return gColorList[ColorIndex].Chrome;
}

inline bool lcIsColorRubber(size_t ColorIndex)
{
	return gColorList[ColorIndex].Rubber;
}

QString lcGetColorToolTip(int ColorIndex);
void lcDrawNoColorRect(QPainter& Painter, const QRect& Rect);
