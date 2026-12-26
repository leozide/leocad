#pragma once

// Numbers of a part in other catalogs, and of sets that it's in, from the keywords that the authors of the parts library wrote.
// Most ordinary parts have none, and lists of sets are not complete.
struct lcPartKeywords
{
	QStringList BrickLink;
	QStringList Rebrickable;
	QStringList Sets; // Only numbers that a set can have.
};

// Reads the header of an LDraw file, everything after it is ignored.
lcPartKeywords lcParsePartKeywords(const QByteArray& Header);
