#include "W3DDevice/GameClient/W3DRoadBuffer.h"

#include "W3DDevice/GameClient/GenOnline/GenOnlineRoadArc.h"
#include "W3DDevice/GameClient/GenOnline/GenOnlineRoadRelief.h"
#include "W3DDevice/GameClient/HeightMap.h"
#include "W3DDevice/GameClient/W3DShaderManager.h"
#include "W3DDevice/GameClient/WorldHeightMap.h"
#include "WW3D2/Renderer.h"
#include "WW3D2/RenderTypes.h"
#include "WWMath/wwmath.h"

#include <cmath>

static const Real k_arcStep = PI / 36.0f;
static const Real k_radiansToDegrees = 180.0f / PI;
// Joins are inserted after the switches and need this many free road slots.
static const Int k_reservedRoadSlots = 64;
// The branch leaves the main road on an arc of this many half widths.
static const Real k_switchRadiusHalfWidths = 6.0f;
// The rails overlay spans a quarter of the road scale each side of the centre line with the whole map height.
static const Real k_railsHalfWidth = 0.25f;
// The road texture repeats once per four scale units along, so the rails map is this many times denser across.
static const Real k_railsVPerU = 0.5f * 4.0f / k_railsHalfWidth;
// The merge patch covers the outer share of the half width where the edge line of a road texture lies.
static const Real k_mergeBand = 0.12f;
// The patch narrows over this many world units at the mouth and the gore.
static const Real k_mergeTaper = 2.0f;
// How far back across the road the patch reads its texture, where 1 would mirror it.
static const Real k_mergeRead = 0.2f;
// A merge follows the line of the main road, so it is only built where that road bends this little.
static const Real k_mergeMaxMainTurnDegrees = 10.0f;

namespace
{
	struct BuiltSwitch
	{
		Int under, top;
		Bool rails, reversed, merge;
		// The arm of the main road the branch leaves and the arm it heads along.
		Int armFrom, armTo;
		// Both normals point toward the branch.
		Vector2 corner, dirFrom, dirTo, nFrom, nTo;
		// Distances along the main road from the corner, negative on the arm the branch leaves.
		Real sMouth, sGore, overlap, halfWidth;
		// The inner edge line of the branch half a band in, which the gore end of the patch follows.
		Vector2 goreLinePt, goreLineDir;
	};

	enum { MAX_SWITCHES = 256 };
	BuiltSwitch s_switches[MAX_SWITCHES];
	Int s_switchCount = 0;

	// The road texture as loadFloat4PtSection lays an arm of the main road, by its columns of a bottom and a top vertex.
	enum { ARM_COLUMNS = MAX_SEG_VERTEX / 2 };
	struct ArmMap
	{
		TRoadSegInfo info;
		Vector2 along, across;
		Int columns;
		Real ub[ARM_COLUMNS], vb[ARM_COLUMNS], ut[ARM_COLUMNS], vt[ARM_COLUMNS], z[ARM_COLUMNS];
	};
}

void W3DRoadBuffer::resetSwitches()
{
	s_switchCount = 0;
}

Bool W3DRoadBuffer::roadHasRails(Int uniqueID)
{
	for (Int i = 0; m_roadTypes != nullptr && i < m_maxRoadTypes; ++i) {
		if (m_roadTypes[i].getUniqueID() == uniqueID) {
			return m_roadTypes[i].getRailsTexture() != nullptr;
		}
	}
	return false;
}

// Returns the end of seg at loc and its far end, or false when neither end is there.
static Bool endAt(RoadSegment &seg, const Vector2 &loc, TRoadPt **at, TRoadPt **other)
{
	if (seg.m_pt1.loc == loc) {
		*at = &seg.m_pt1;
		*other = &seg.m_pt2;
		return true;
	}
	if (seg.m_pt2.loc == loc) {
		*at = &seg.m_pt2;
		*other = &seg.m_pt1;
		return true;
	}
	return false;
}

// Moves an end to at, square across its road, with its top kept on the side it was.
static void squareEnd(TRoadPt &pt, const Vector2 &at, const Vector2 &dir, Real halfWidth)
{
	const Vector2 n(-dir.Y, dir.X);
	const Real side = (Vector2::Dot_Product(pt.top - pt.loc, n) >= 0.0f) ? halfWidth : -halfWidth;
	pt.loc = at;
	pt.top = at + n * side;
	pt.bottom = at - n * side;
	pt.count = 0;
	pt.last = true;
}

static void newPiece(RoadSegment &piece, const RoadSegment &like, TCorner type, const Vector2 &start, const Vector2 &leftStart,
	const Vector2 &end, const Vector2 &leftEnd, Real radius, Real halfWidth)
{
	TRoadPt pt;
	pt.count = 0;
	pt.last = true;
	pt.multi = false;
	pt.isAngled = false;
	pt.isJoin = false;
	pt.loc = start;
	pt.top = start + leftStart * halfWidth;
	pt.bottom = start - leftStart * halfWidth;
	piece.m_pt1 = pt;
	pt.loc = end;
	pt.top = end + leftEnd * halfWidth;
	pt.bottom = end - leftEnd * halfWidth;
	piece.m_pt2 = pt;
	piece.m_type = type;
	piece.m_curveRadius = radius;
	piece.m_scale = like.m_scale;
	piece.m_widthInTexture = like.m_widthInTexture;
	piece.m_uniqueID = like.m_uniqueID;
	piece.m_visible = true;
}

static Real alongMain(const BuiltSwitch &w, const Vector2 &p)
{
	const Vector2 r = p - w.corner;
	const Real to = Vector2::Dot_Product(r, w.dirTo);
	return (to >= 0.0f) ? to : Vector2::Dot_Product(r, w.dirFrom);
}

Bool W3DRoadBuffer::buildSwitch(Vector2 loc, Int ndxA, Int ndxB, Int ndxC)
{
	if (!smoothBends() || m_roads == nullptr || m_numRoads + 3 + k_reservedRoadSlots >= m_maxRoadSegments
		|| s_switchCount >= MAX_SWITCHES) {
		return false;
	}
	if (ndxA == ndxB || ndxA == ndxC || ndxB == ndxC) {
		return false;
	}
	RoadSegment &segC = m_roads[ndxC];
	const Bool rails = roadHasRails(segC.m_uniqueID);
	TRoadPt *atA = nullptr, *farA = nullptr, *atB = nullptr, *farB = nullptr, *atC = nullptr, *farC = nullptr;
	if (!endAt(m_roads[ndxA], loc, &atA, &farA) || !endAt(m_roads[ndxB], loc, &atB, &farB) || !endAt(segC, loc, &atC, &farC)) {
		return false;
	}
	Vector2 vA = farA->loc - loc;
	Vector2 vB = farB->loc - loc;
	Vector2 c = farC->loc - loc;
	const Real lenA = vA.Length();
	const Real lenB = vB.Length();
	const Real lenC = c.Length();
	if (lenA < MIN_ROAD_SEGMENT || lenB < MIN_ROAD_SEGMENT || lenC < MIN_ROAD_SEGMENT) {
		return false;
	}
	vA /= lenA;
	vB /= lenB;
	c /= lenC;
	const Real halfWidth = segC.m_scale * segC.m_widthInTexture / 2.0f;

	// The branch heads along the arm nearer its own direction and leaves the main road on the other arm before the corner.
	const Bool headsAlongA = Vector2::Dot_Product(vA, c) >= Vector2::Dot_Product(vB, c);
	const Vector2 vFrom = headsAlongA ? vB : vA;
	const Real lenFrom = headsAlongA ? lenB : lenA;
	GenOnlineRoadArc arc;
	const Int pieces = GenOnlineRoadArcBuild(arc, loc, -vFrom, c, lenFrom, lenC, k_switchRadiusHalfWidths * halfWidth, halfWidth,
		k_arcStep);
	if (pieces == 0) {
		return false;
	}
	// The far half of the straight of the branch belongs to its next bend.
	const Vector2 arcEnd = arc.loc[pieces];
	const Real tail = GenOnlineRoadClearance(arcEnd, c, loc, farA->loc, farB->loc, 2.0f * halfWidth,
		0.5f * lenC - (arcEnd - loc).Length());
	const Vector2 clear = arcEnd + c * tail;

	// The main road runs through the corner as any bend does, or straight on.
	GenOnlineRoadArc mainArc;
	const Int mainPieces = GenOnlineRoadArcBuild(mainArc, loc, -vA, vB, lenA, lenB,
		m_roads[ndxA].m_curveRadius * m_roads[ndxA].m_scale, halfWidth, k_arcStep);
	if (mainPieces == 0 && mainArc.why != GenOnlineRoadArc::STRAIGHT_ON) {
		return false;
	}
	if (!rails && mainPieces > 0 && mainArc.turn * k_radiansToDegrees > k_mergeMaxMainTurnDegrees) {
		return false;
	}

	squareEnd(*atC, clear, c, halfWidth);
	if (mainPieces > 0) {
		squareEnd(*atA, mainArc.loc[0], vA, halfWidth);
		squareEnd(*atB, mainArc.loc[mainPieces], vB, halfWidth);
		newPiece(m_roads[m_numRoads++], m_roads[ndxA], CURVE, mainArc.loc[0], mainArc.left[0], mainArc.loc[mainPieces],
			mainArc.left[mainPieces], mainArc.radius, halfWidth);
	} else {
		squareEnd(*atA, loc, vA, halfWidth);
		squareEnd(*atB, loc, vB, halfWidth);
	}
	const Vector2 leftEnd(-c.Y, c.X);
	BuiltSwitch &w = s_switches[s_switchCount++];
	w.under = m_numRoads;
	newPiece(m_roads[m_numRoads++], segC, SWITCH_UNDER, arc.loc[0], arc.left[0], clear, leftEnd, arc.radius, halfWidth);
	w.top = m_numRoads;
	newPiece(m_roads[m_numRoads++], segC, SWITCH_RAILS, arc.loc[0], arc.left[0], clear, leftEnd, arc.radius, halfWidth);
	w.rails = rails;
	// When the straight of the branch runs into the switch, u and v run the other way so its texture meets the straight.
	w.reversed = (atC == &segC.m_pt2);
	w.merge = false;
	w.armFrom = headsAlongA ? ndxB : ndxA;
	w.armTo = headsAlongA ? ndxA : ndxB;
	w.corner = loc;
	w.dirFrom = -vFrom;
	w.dirTo = headsAlongA ? vA : vB;
	w.nFrom.Set(-w.dirFrom.Y, w.dirFrom.X);
	if (Vector2::Dot_Product(w.nFrom, c) < 0.0f) {
		w.nFrom = -w.nFrom;
	}
	w.nTo.Set(-w.dirTo.Y, w.dirTo.X);
	if (Vector2::Dot_Product(w.nTo, w.nFrom) < 0.0f) {
		w.nTo = -w.nTo;
	}
	w.halfWidth = halfWidth;
	// The strips of a bent main road overlap at the corner by this much.
	w.overlap = (mainPieces > 0) ? halfWidth * std::tan(mainArc.turn) + 1.0f : 0.0f;
	GenOnlineRoadPath path;
	Vector2 mouth, gore;
	if (!rails && GenOnlineRoadSwitchPath(path, arc.loc[0], arc.left[0], clear, leftEnd, arc.radius, k_arcStep, MAP_XY_FACTOR) > 0 &&
		GenOnlineRoadEdgeCrossing(path, halfWidth, loc, w.nFrom, w.dirTo, w.nTo, true, 1.1f * halfWidth, mouth) > 0) {
		// The patch runs from the mouth, where the outer edge of the branch leaves the main road, to the gore at its inner edge.
		const Int kg = GenOnlineRoadEdgeCrossing(path, halfWidth, loc, w.nFrom, w.dirTo, w.nTo, false, halfWidth, gore);
		const Int kc = (kg > 0) ? kg : path.columns - 1;
		const Vector2 e1 = path.loc[kc] + path.left[kc] * halfWidth;
		const Vector2 e2 = path.loc[kc] - path.left[kc] * halfWidth;
		const Bool innerLeft = GenOnlineRoadOffMain(e1, loc, w.nFrom, w.dirTo, w.nTo) < GenOnlineRoadOffMain(e2, loc, w.nFrom, w.dirTo, w.nTo);
		w.goreLineDir.Set(path.left[kc].Y, -path.left[kc].X);
		w.goreLinePt = gore + path.left[kc] * ((innerLeft ? -0.5f : 0.5f) * k_mergeBand * halfWidth);
		w.sMouth = alongMain(w, mouth);
		w.sGore = alongMain(w, gore);
		w.merge = (w.sGore > w.sMouth);
	}
	return true;
}

static Int switchPath(RoadSegment *pRoad, GenOnlineRoadPath &path)
{
	Vector2 leftStart = pRoad->m_pt1.top - pRoad->m_pt1.loc;
	Vector2 leftEnd = pRoad->m_pt2.top - pRoad->m_pt2.loc;
	leftStart.Normalize();
	leftEnd.Normalize();
	return GenOnlineRoadSwitchPath(path, pRoad->m_pt1.loc, leftStart, pRoad->m_pt2.loc, leftEnd, pRoad->m_curveRadius, k_arcStep,
		MAP_XY_FACTOR);
}

Real W3DRoadBuffer::switchLength(RoadSegment *pRoad)
{
	GenOnlineRoadPath path;
	return (pRoad != nullptr && switchPath(pRoad, path) > 0) ? path.length : 0.0f;
}

static Bool armMap(RoadSegment *arm, ArmMap &m)
{
	m.columns = 0;
	if (arm == nullptr || arm->m_type != SEGMENT) {
		return false;
	}
	arm->GetRoadSegInfo(&m.info);
	m.along = m.info.roadVector;
	m.across = m.info.roadNormal;
	if (m.along.Length() < 0.01f || m.across.Length() < 0.01f) {
		return false;
	}
	m.along.Normalize();
	m.across.Normalize();
	static VertexFormatXYZDUV1 verts[MAX_SEG_VERTEX];
	const Int n = arm->GetVertices(verts, arm->GetNumVertex());
	for (Int k = 0; 2 * k + 1 < n && k < ARM_COLUMNS; ++k) {
		const Vector2 bottom(verts[2 * k].x - m.info.loc.X, verts[2 * k].y - m.info.loc.Y);
		const Vector2 top(verts[2 * k + 1].x - m.info.loc.X, verts[2 * k + 1].y - m.info.loc.Y);
		m.ub[k] = Vector2::Dot_Product(bottom, m.along);
		m.vb[k] = Vector2::Dot_Product(bottom, m.across);
		m.ut[k] = Vector2::Dot_Product(top, m.along);
		m.vt[k] = Vector2::Dot_Product(top, m.across);
		m.z[k] = verts[2 * k].z;
		m.columns = k + 1;
	}
	return m.columns >= 2;
}

// Returns where column k crosses v, because a column leans where the far end of the arm is mitred.
static Real columnU(const ArmMap &m, Int k, Real v)
{
	const Real dv = m.vt[k] - m.vb[k];
	return (std::fabs(dv) > 0.001f) ? m.ub[k] + (m.ut[k] - m.ub[k]) * (v - m.vb[k]) / dv : 0.5f * (m.ub[k] + m.ut[k]);
}

// Returns the height of the main road as drawn, and past its ends the height of the end column.
static Real armHeight(const ArmMap &m, Real u, Real v)
{
	Real prevU = columnU(m, 0, v);
	if (u <= prevU) {
		return m.z[0];
	}
	for (Int k = 1; k < m.columns; ++k) {
		const Real cu = columnU(m, k, v);
		if (u <= cu) {
			return (cu - prevU > 0.001f) ? m.z[k - 1] + (m.z[k] - m.z[k - 1]) * (u - prevU) / (cu - prevU) : m.z[k];
		}
		prevU = cu;
	}
	return m.z[m.columns - 1];
}

// Inserts t into the ascending columns between the ends and returns the new count.
static Int insertColumn(Real *s, Int cols, Int maxCols, Real t)
{
	if (cols >= maxCols || t <= s[0] || t >= s[cols - 1]) {
		return cols;
	}
	Int k = cols;
	while (s[k - 1] > t) {
		s[k] = s[k - 1];
		--k;
	}
	s[k] = t;
	return cols + 1;
}

// Returns where the line along dir at offset y toward n crosses the gore line, or fallback when they run near parallel.
static Real alongGoreLine(const BuiltSwitch &w, const Vector2 &dir, const Vector2 &n, Real y, Real fallback)
{
	const Vector2 r = w.goreLinePt - w.corner - n * y;
	const Real den = dir.X * w.goreLineDir.Y - dir.Y * w.goreLineDir.X;
	if (std::fabs(den) < 0.05f) {
		return fallback;
	}
	return (r.X * w.goreLineDir.Y - r.Y * w.goreLineDir.X) / den;
}

// The patch reads the road texture from a little further in so the edge line of the main road disappears under it.
static void mergeStrip(const ArmMap &m, const BuiltSwitch &w, const Vector2 &dir, const Vector2 &n, Real s0, Real s1,
	VertexFormatXYZDUV1 *vb, Int &numVb, UnsignedShort *ib, Int &numIb)
{
	enum { MAX_STRIP = 80 };
	if (s1 - s0 < 0.01f || m.columns < 2) {
		return;
	}
	// Only the mouth and the gore taper, not the place where the strips of two arms meet.
	const Bool taper0 = (s0 <= w.sMouth + 0.01f);
	const Bool taper1 = (s1 >= w.sGore - 0.01f);
	const Real inner = w.halfWidth * (1.0f - k_mergeBand);
	const Real side = (Vector2::Dot_Product(m.across, n) >= 0.0f) ? 1.0f : -1.0f;
	const Bool outerLeft = (n.Y * dir.X - n.X * dir.Y >= 0.0f);
	const Real perUnit = 1.0f / (4.0f * m.info.scale);
	const Real edge = w.halfWidth;
	// The gore end slants along the inner line of the branch so the edge line of the main road runs on into it.
	Real endIn = s1, endOut = s1;
	if (taper1) {
		endIn = alongGoreLine(w, dir, n, inner, s1);
		endOut = alongGoreLine(w, dir, n, edge, s1);
		if (endIn < s0 + 0.01f || endIn > s1 + w.halfWidth || endOut < s0 + 0.01f || endOut > s1 + w.halfWidth) {
			endIn = endOut = s1;
		}
	}
	const Real last = (endIn < endOut) ? endIn : endOut;
	Real s[MAX_STRIP];
	Int cols = 0;
	s[cols++] = s0;
	const Bool forward = (Vector2::Dot_Product(m.along, dir) >= 0.0f);
	for (Int i = 0; i < m.columns && cols < MAX_STRIP - 3; ++i) {
		const Int k = forward ? i : m.columns - 1 - i;
		const Vector2 mid = m.info.loc + m.along * (0.5f * (m.ub[k] + m.ut[k])) + m.across * (0.5f * (m.vb[k] + m.vt[k]));
		const Real sk = Vector2::Dot_Product(mid - w.corner, dir);
		if (sk > s[cols - 1] + 0.5f && sk < last - 0.5f) {
			s[cols++] = sk;
		}
	}
	s[cols++] = last;
	if (taper0) {
		cols = insertColumn(s, cols, MAX_STRIP, s0 + k_mergeTaper);
	}
	if (taper1) {
		cols = insertColumn(s, cols, MAX_STRIP, last - k_mergeTaper);
	}
	if (numVb + 2 * cols > MAX_SEG_VERTEX || numIb + 6 * (cols - 1) > MAX_SEG_INDEX) {
		return;
	}
	const Int base = numVb;
	Int k;
	for (k = 0; k < cols; ++k) {
		for (Int e = 0; e < 2; ++e) {
			const Bool isOuter = ((e == 1) == outerLeft);
			const Real sv = (taper1 && k == cols - 1) ? (isOuter ? endOut : endIn) : s[k];
			const Vector2 p = w.corner + dir * sv + n * (isOuter ? edge : inner);
			const Real u = Vector2::Dot_Product(p - m.info.loc, m.along);
			const Real v = Vector2::Dot_Product(p - m.info.loc, m.across);
			VertexFormatXYZDUV1 &out = vb[numVb++];
			out.x = p.X;
			out.y = p.Y;
			out.z = armHeight(m, u, v);
			out.diffuse = 0;
			out.u1 = m.info.uOffset + u * perUnit;
			// The read is seamless with the main road at the inner edge of the patch.
			out.v1 = m.info.vOffset - (side * inner * (1.0f + k_mergeRead) - k_mergeRead * v) * perUnit;
		}
	}
	for (k = 0; k + 1 < cols; ++k) {
		ib[numIb++] = (UnsignedShort)(base + 2 * k + 1);
		ib[numIb++] = (UnsignedShort)(base + 2 * k);
		ib[numIb++] = (UnsignedShort)(base + 2 * k + 2);
		ib[numIb++] = (UnsignedShort)(base + 2 * k + 1);
		ib[numIb++] = (UnsignedShort)(base + 2 * k + 2);
		ib[numIb++] = (UnsignedShort)(base + 2 * k + 3);
	}
}

static void loadMerge(RoadSegment *roads, RoadSegment *pRoad, const BuiltSwitch &w)
{
	static ArmMap from, to;
	static VertexFormatXYZDUV1 vb[MAX_SEG_VERTEX];
	static UnsignedShort ib[MAX_SEG_INDEX];
	Int numVb = 0, numIb = 0;
	if (w.merge && w.sMouth < 0.0f && armMap(&roads[w.armFrom], from)) {
		mergeStrip(from, w, w.dirFrom, w.nFrom, w.sMouth, (w.sGore < w.overlap) ? w.sGore : w.overlap, vb, numVb, ib, numIb);
	}
	if (w.merge && w.sGore > 0.0f && armMap(&roads[w.armTo], to)) {
		mergeStrip(to, w, w.dirTo, w.nTo, (w.sMouth > -w.overlap) ? w.sMouth : -w.overlap, w.sGore, vb, numVb, ib, numIb);
	}
	TRoadSegInfo info;
	roads[w.armFrom].GetRoadSegInfo(&info);
	pRoad->SetRoadSegInfo(&info);
	pRoad->SetVertexBuffer(vb, numVb);
	pRoad->SetIndexBuffer(ib, numIb);
}

void W3DRoadBuffer::loadSwitch(RoadSegment *pRoad, Real uOffset, Bool topLayer)
{
	const Int index = (Int)(pRoad - m_roads);
	const BuiltSwitch *w = nullptr;
	for (Int i = 0; i < s_switchCount && w == nullptr; ++i) {
		if (s_switches[i].under == index || s_switches[i].top == index) {
			w = &s_switches[i];
		}
	}
	if (w == nullptr) {
		return;
	}
	if (topLayer && !w->rails) {
		loadMerge(m_roads, pRoad, *w);
		return;
	}
	GenOnlineRoadPath path;
	const Int n = switchPath(pRoad, path);
	if (n < 2) {
		return;
	}
	const Bool rails = topLayer;
	const Real halfWidth = pRoad->m_widthInTexture * pRoad->m_scale / 2.0f;
	const Real perUnit = 1.0f / (4.0f * pRoad->m_scale);
	Vector2 top[GenOnlineRoadPath::MAX_COLUMNS];
	Vector2 bottom[GenOnlineRoadPath::MAX_COLUMNS];
	Real z[GenOnlineRoadPath::MAX_COLUMNS];
	Int k;
	for (k = 0; k < n; ++k) {
		top[k] = path.loc[k] + path.left[k] * halfWidth;
		bottom[k] = path.loc[k] - path.left[k] * halfWidth;
	}
	// The rails lie on the ground of the whole width as the gravel under them does.
	arcHeights(top, bottom, n - 1, halfWidth, z);

	// The branch draws the straight strip of the road texture, and the rails draw the whole height of the rails map.
	const Real drawHalf = rails ? k_railsHalfWidth * pRoad->m_scale : halfWidth;
	const Real vCentre = rails ? 0.5f : 85.0f / 512.0f;
	const Real vHalf = rails ? 0.5f : halfWidth * perUnit;
	const Real vSign = w->reversed ? -1.0f : 1.0f;
	const Real FLOAT_AMOUNT = MAP_HEIGHT_SCALE / 8;
	VertexFormatXYZDUV1 vb[2 * GenOnlineRoadPath::MAX_COLUMNS];
	UnsignedShort ib[6 * GenOnlineRoadPath::MAX_COLUMNS];
	for (k = 0; k < n; ++k) {
		const Real u = uOffset + (w->reversed ? 2.0f * path.length - path.along[k] : path.along[k]) * perUnit;
		const Vector2 lo = path.loc[k] - path.left[k] * drawHalf;
		const Vector2 hi = path.loc[k] + path.left[k] * drawHalf;
		VertexFormatXYZDUV1 &b = vb[2 * k];
		b.x = lo.X;
		b.y = lo.Y;
		b.z = z[k] + FLOAT_AMOUNT;
		b.diffuse = 0;
		b.u1 = u;
		b.v1 = vCentre + vSign * vHalf;
		VertexFormatXYZDUV1 &t = vb[2 * k + 1];
		t.x = hi.X;
		t.y = hi.Y;
		t.z = z[k] + FLOAT_AMOUNT;
		t.diffuse = 0;
		t.u1 = u;
		t.v1 = vCentre - vSign * vHalf;
	}
	for (k = 0; k < n - 1; ++k) {
		ib[6 * k + 0] = (UnsignedShort)(2 * k + 1);
		ib[6 * k + 1] = (UnsignedShort)(2 * k);
		ib[6 * k + 2] = (UnsignedShort)(2 * k + 2);
		ib[6 * k + 3] = (UnsignedShort)(2 * k + 1);
		ib[6 * k + 4] = (UnsignedShort)(2 * k + 2);
		ib[6 * k + 5] = (UnsignedShort)(2 * k + 3);
	}
	TRoadSegInfo info;
	info.loc = pRoad->m_pt1.loc;
	info.roadNormal = path.left[0] * halfWidth;
	info.roadVector = pRoad->m_pt2.loc - pRoad->m_pt1.loc;
	info.corners[bottomLeft] = bottom[0];
	info.corners[bottomRight] = bottom[n - 1];
	info.corners[topLeft] = top[0];
	info.corners[topRight] = top[n - 1];
	info.uOffset = uOffset;
	info.vOffset = vCentre;
	info.scale = pRoad->m_scale;
	pRoad->SetRoadSegInfo(&info);
	pRoad->SetVertexBuffer(vb, 2 * n);
	pRoad->SetIndexBuffer(ib, 6 * (n - 1));
}

void W3DRoadBuffer::drawSwitchTopLayer(RenderRoadDraw &road, Int roadType)
{
	RoadType &type = m_roadTypes[roadType];
	const Int start = type.getNumIndices();
	const Int count = type.getNumTopLayerIndices();
	// The backend takes 16 bit index ranges.
	if (count < 3 || start + count > 0xffff) {
		return;
	}
	if (type.getRailsTexture() != nullptr) {
		Renderer::Set_Texture(0, type.getRailsTexture());
		GenOnlineRoadRelief::describe(road.relief, type.getRailsReliefTexture(), k_railsVPerU);
	} else {
		Renderer::Set_Texture(0, W3DShaderManager::getShaderTexture(0));
	}
	Renderer::Draw_Road(road, start, count / 3, 0, type.getNumVertices());
}
