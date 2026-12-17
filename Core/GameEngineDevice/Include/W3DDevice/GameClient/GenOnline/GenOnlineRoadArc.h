#pragma once

#include "WWMath/vector2.h"

#include <cmath>

// A road bend laid as a circular arc, ported from Ronin's D3D9 renderer.
// The maths is free of the game and the renderer so a test can include it alone.
struct GenOnlineRoadArc
{
	// A near U-turn in steps of 5 degrees.
	enum { MAX_PIECES = 36 };
	enum Why { MADE = 0, STRAIGHT_ON, HAIRPIN, NO_ROOM, NO_ENDS };

	// Zero pieces means no arc, and the corner stays a mitre for the reason in why.
	int pieces;
	int why;
	float radius;
	float turn;
	// The centre line runs from loc[0] on the road coming in to loc[pieces] on the road going out.
	Vector2 loc[MAX_PIECES + 1];
	// The unit normal left of travel, so the edges are loc plus and minus left times the half width.
	Vector2 left[MAX_PIECES + 1];
};

inline int GenOnlineRoadArcSteps(float turn, float maxStep)
{
	// The small bias keeps 90 over 5 at 18 steps where float rounding would give 19.
	const int pieces = (int)std::ceil(turn / maxStep - 0.001f);
	return (pieces < 1) ? 1 : pieces;
}

// Fills the points round centre from heading a0, turning by turn to the side given, where +1 turns left.
inline void GenOnlineRoadArcPoints(GenOnlineRoadArc &arc, const Vector2 &centre, float side, float a0, float turn, float radius,
	int pieces)
{
	for (int k = 0; k <= pieces; ++k)
	{
		const float a = a0 + side * turn * (float)k / (float)pieces;
		const Vector2 left(-std::sin(a), std::cos(a));
		arc.left[k] = left;
		arc.loc[k] = centre - left * (side * radius);
	}
	arc.pieces = pieces;
	arc.why = GenOnlineRoadArc::MADE;
	arc.radius = radius;
	arc.turn = turn;
}

// Builds the arc for the corner where two straights meet, with their unit directions of travel and their lengths.
// The arc takes at most half of each straight because the other half belongs to the next bend.
// The radius grows to keep the inner edge round and shrinks to fit the straights. Returns the steps, or zero for a mitre.
inline int GenOnlineRoadArcBuild(GenOnlineRoadArc &arc, const Vector2 &corner, const Vector2 &dirIn, const Vector2 &dirOut,
	float lenIn, float lenOut, float radius, float halfWidth, float maxStep)
{
	arc.pieces = 0;
	arc.radius = 0.0f;
	arc.turn = 0.0f;
	float c = dirIn.X * dirOut.X + dirIn.Y * dirOut.Y;
	c = (c > 1.0f) ? 1.0f : ((c < -1.0f) ? -1.0f : c);
	const float turn = std::acos(c);
	arc.turn = turn;
	if (turn < 0.0087f)
	{
		arc.why = GenOnlineRoadArc::STRAIGHT_ON;
		return 0;
	}
	// Past 162 degrees the bend is a hairpin and keeps the retail mitre.
	if (turn > 2.83f)
	{
		arc.why = GenOnlineRoadArc::HAIRPIN;
		return 0;
	}
	const float side = (dirIn.X * dirOut.Y - dirIn.Y * dirOut.X >= 0.0f) ? 1.0f : -1.0f;
	const float tanHalf = std::tan(turn * 0.5f);
	const float minRadius = 1.1f * halfWidth;
	if (radius < minRadius)
	{
		radius = minRadius;
	}
	const float room = 0.5f * ((lenIn < lenOut) ? lenIn : lenOut);
	if (radius * tanHalf > room)
	{
		radius = room / tanHalf;
	}
	const int pieces = GenOnlineRoadArcSteps(turn, maxStep);
	if (radius < minRadius || pieces > GenOnlineRoadArc::MAX_PIECES)
	{
		arc.why = GenOnlineRoadArc::NO_ROOM;
		return 0;
	}

	const float t = radius * tanHalf;
	const Vector2 leftIn(-dirIn.Y, dirIn.X);
	const Vector2 start = corner - dirIn * t;
	const Vector2 end = corner + dirOut * t;
	GenOnlineRoadArcPoints(arc, start + leftIn * (side * radius), side, std::atan2(dirIn.Y, dirIn.X), turn, radius, pieces);
	// The ends are set exactly because the straights end on them.
	arc.loc[0] = start;
	arc.loc[pieces] = end;
	arc.left[0] = leftIn;
	arc.left[pieces] = Vector2(-dirOut.Y, dirOut.X);
	return pieces;
}

// Rebuilds an arc from its start, the unit normal left of travel there, its end and its radius. Returns the steps.
inline int GenOnlineRoadArcFromEnds(GenOnlineRoadArc &arc, const Vector2 &start, const Vector2 &leftStart, const Vector2 &end,
	float radius, float maxStep)
{
	arc.pieces = 0;
	arc.why = GenOnlineRoadArc::NO_ENDS;
	arc.radius = 0.0f;
	arc.turn = 0.0f;
	const Vector2 chord = end - start;
	const float c = chord.Length();
	if (c < 1.0e-3f || radius <= 0.0f)
	{
		return 0;
	}
	const float side = (chord.X * leftStart.X + chord.Y * leftStart.Y >= 0.0f) ? 1.0f : -1.0f;
	float s = c / (2.0f * radius);
	s = (s > 1.0f) ? 1.0f : s;
	const float turn = 2.0f * std::asin(s);
	const int pieces = GenOnlineRoadArcSteps(turn, maxStep);
	if (pieces > GenOnlineRoadArc::MAX_PIECES)
	{
		return 0;
	}
	GenOnlineRoadArcPoints(arc, start + leftStart * (side * radius), side, std::atan2(-leftStart.X, leftStart.Y), turn, radius,
		pieces);
	arc.loc[0] = start;
	arc.loc[pieces] = end;
	arc.left[0] = leftStart;
	return pieces;
}

// Irons evenly spaced column heights as the retail straights are ironed.
// A column is dropped onto the line between its neighbours when that line runs above it by less than maxError.
// No column is ever lowered, and both ends stay.
inline void GenOnlineRoadArcIronHeights(float *z, int count, float maxError)
{
	int a = 0;
	for (int c = 1; c < count; ++c)
	{
		bool drop = (c < count - 1);
		for (int m = a + 1; m <= c && drop; ++m)
		{
			const float line = z[a] + (z[c + 1] - z[a]) * (float)(m - a) / (float)(c + 1 - a);
			drop = (line >= z[m] && line < z[m] + maxError);
		}
		if (drop)
		{
			continue;
		}
		for (int m = a + 1; m < c; ++m)
		{
			z[m] = z[a] + (z[c] - z[a]) * (float)(m - a) / (float)(c - a);
		}
		a = c;
	}
}
