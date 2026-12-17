// Smooth road bends ported from Ronin's D3D9 renderer.
// Each bend between two straights of a road becomes one circular arc in steps of at most 5 degrees,
// and the road texture runs on along the road instead of starting again at every piece.

#include "W3DDevice/GameClient/W3DRoadBuffer.h"

#include "W3DDevice/GameClient/GenOnline/GenOnlineRoadArc.h"
#include "W3DDevice/GameClient/HeightMap.h"
#include "W3DDevice/GameClient/WorldHeightMap.h"
#include "WW3D2/Renderer.h"
#if defined(GGC_RENDER_BACKEND_BGFX)
#include "WWLib/GgcRuntimeFlags.h"
#endif
#include "WWMath/wwmath.h"

static const Real k_arcStep = PI / 36.0f;
// Joins and intersections are inserted after the bends and need this many free road slots.
static const Int k_reservedRoadSlots = 64;
// Bends marked angled in the map keep their sharp corner from this turn on, as the retail curve tiles start there.
static const Real k_angledMitreDegrees = 27.0f;

Bool W3DRoadBuffer::smoothBends()
{
#if defined(GGC_RENDER_BACKEND_BGFX)
	return Renderer::Has_Shader_Pipeline() && !GgcFlags::Enabled(GgcFlag_NoSmoothRoadBends);
#else
	// Only the bgfx build has the shader pipeline and the runtime flags.
	return false;
#endif
}

void W3DRoadBuffer::insertArcAt(Int ndx1, Int ndx2)
{
	RoadSegment &roadIn = m_roads[ndx2];
	RoadSegment &roadOut = m_roads[ndx1];
	const Vector2 corner = roadOut.m_pt1.loc;
	Vector2 dirIn = corner - roadIn.m_pt1.loc;
	Vector2 dirOut = roadOut.m_pt2.loc - corner;
	const Real lenIn = dirIn.Length();
	const Real lenOut = dirOut.Length();
	if (lenIn < MIN_ROAD_SEGMENT || lenOut < MIN_ROAD_SEGMENT) {
		miter(ndx1, ndx2);
		return;
	}
	dirIn = dirIn/lenIn;
	dirOut = dirOut/lenOut;
	Real cosTurn = Vector2::Dot_Product(dirIn, dirOut);
	cosTurn = (cosTurn > 1.0f) ? 1.0f : ((cosTurn < -1.0f) ? -1.0f : cosTurn);
	const Real turnDegrees = WWMath::Acos(cosTurn)*180.0f/PI;
	if (roadOut.m_pt1.isAngled && turnDegrees >= k_angledMitreDegrees) {
		miter(ndx1, ndx2);
		return;
	}

	const Real halfWidth = roadOut.m_scale*roadOut.m_widthInTexture/2.0f;
	GenOnlineRoadArc arc;
	const Int pieces = GenOnlineRoadArcBuild(arc, corner, dirIn, dirOut, lenIn, lenOut, roadOut.m_curveRadius*roadOut.m_scale,
		halfWidth, k_arcStep);
	if (pieces == 0 || m_numRoads + 1 + k_reservedRoadSlots >= m_maxRoadSegments) {
		miter(ndx1, ndx2);
		return;
	}

	// The straights end square where the arc starts, and each keeps the side its top edge is on.
	const Real inSide = (Vector2::Dot_Product(roadIn.m_pt2.top - roadIn.m_pt2.loc, arc.left[0]) >= 0.0f) ? halfWidth : -halfWidth;
	roadIn.m_pt2.loc = arc.loc[0];
	roadIn.m_pt2.top = arc.loc[0] + arc.left[0]*inSide;
	roadIn.m_pt2.bottom = arc.loc[0] - arc.left[0]*inSide;
	const Real outSide = (Vector2::Dot_Product(roadOut.m_pt1.top - roadOut.m_pt1.loc, arc.left[pieces]) >= 0.0f) ? halfWidth : -halfWidth;
	roadOut.m_pt1.loc = arc.loc[pieces];
	roadOut.m_pt1.top = arc.loc[pieces] + arc.left[pieces]*outSide;
	roadOut.m_pt1.bottom = arc.loc[pieces] - arc.left[pieces]*outSide;

	// The arc is one CURVE segment inside the road with its top on the left of travel.
	RoadSegment &bend = m_roads[m_numRoads];
	TRoadPt pt;
	pt.count = 1;
	pt.last = true;
	pt.multi = false;
	pt.isAngled = false;
	pt.isJoin = false;
	pt.loc = arc.loc[0];
	pt.top = arc.loc[0] + arc.left[0]*halfWidth;
	pt.bottom = arc.loc[0] - arc.left[0]*halfWidth;
	bend.m_pt1 = pt;
	pt.loc = arc.loc[pieces];
	pt.top = arc.loc[pieces] + arc.left[pieces]*halfWidth;
	pt.bottom = arc.loc[pieces] - arc.left[pieces]*halfWidth;
	bend.m_pt2 = pt;
	bend.m_type = CURVE;
	// A smooth bend stores its radius in world units, unlike a retail curve tile.
	bend.m_curveRadius = arc.radius;
	bend.m_scale = roadOut.m_scale;
	bend.m_widthInTexture = roadOut.m_widthInTexture;
	bend.m_uniqueID = roadOut.m_uniqueID;
	m_numRoads++;
}

// Returns the highest ground along the line from bottom to top.
// The cell maxima are sampled every map cell as the straights are, and the drawn surface every half cell.
static Real lineHeight(const Vector2 &bottom, const Vector2 &top, Real halfWidth, Bool surface)
{
	Int n = (Int)(2.0f * halfWidth / (surface ? 0.5f * MAP_XY_FACTOR : MAP_XY_FACTOR)) + 1;
	if (n < 2) {
		n = 2;
	}
	Real best = -1.0e30f;
	for (Int j = 0; j < n; ++j) {
		const Vector2 p = bottom + (top - bottom) * ((Real)j / (n - 1));
		const Real h = surface ? TheTerrainRenderObject->getHeightMapHeight(p.X, p.Y, nullptr)
			: TheTerrainRenderObject->getMaxCellHeight(p.X, p.Y);
		if (h > best) {
			best = h;
		}
	}
	return best;
}

// The ends match the end columns of the straights. Between them the arc follows the drawn surface,
// lifted as far as the straights float above it at each end, so no step shows at the joins.
void W3DRoadBuffer::arcHeights(const Vector2 *top, const Vector2 *bottom, Int pieces, Real halfWidth, Real *z)
{
	Real cellMax[GenOnlineRoadArc::MAX_PIECES + 1];
	Real surface[GenOnlineRoadArc::MAX_PIECES + 1];
	for (Int k = 0; k <= pieces; ++k) {
		const Bool end = (k == 0 || k == pieces);
		cellMax[k] = -1.0e30f;
		surface[k] = -1.0e30f;
		// Inner columns also cover the lines halfway to their neighbours.
		for (Int line = (end ? 0 : -1); line <= (end ? 0 : 1); ++line) {
			const Vector2 lineTop = (line == 0) ? top[k] : (top[k] + top[k + line]) * 0.5f;
			const Vector2 lineBottom = (line == 0) ? bottom[k] : (bottom[k] + bottom[k + line]) * 0.5f;
			const Real c = lineHeight(lineBottom, lineTop, halfWidth, false);
			const Real s = lineHeight(lineBottom, lineTop, halfWidth, true);
			cellMax[k] = (c > cellMax[k]) ? c : cellMax[k];
			surface[k] = (s > surface[k]) ? s : surface[k];
		}
	}
	z[0] = cellMax[0];
	z[pieces] = cellMax[pieces];
	const Real lift0 = (cellMax[0] > surface[0]) ? cellMax[0] - surface[0] : 0.0f;
	const Real lift1 = (cellMax[pieces] > surface[pieces]) ? cellMax[pieces] - surface[pieces] : 0.0f;
	for (Int k = 1; k < pieces; ++k) {
		z[k] = surface[k] + lift0 + (lift1 - lift0) * (Real)k / (Real)pieces;
	}
	// The tolerance matches the one loadFloat4PtSection irons the straights with.
	GenOnlineRoadArcIronHeights(z, pieces + 1, MAP_HEIGHT_SCALE * 1.1f);
}

void W3DRoadBuffer::preloadRoadSegmentAt(RoadSegment *pRoad, Real uOffset)
{
	Vector2 roadVector = pRoad->m_pt2.loc-pRoad->m_pt1.loc;
	Vector2 roadNormal(-roadVector.Y, roadVector.X);
	const Real vOffset = (85.0f/512.0f);
	roadNormal.Normalize();
	roadNormal *= pRoad->m_widthInTexture*pRoad->m_scale/2.0f;

	Vector2 corners[NUM_CORNERS];
	corners[bottomLeft] = pRoad->m_pt1.bottom;
	corners[topLeft] = pRoad->m_pt1.top;
	corners[bottomRight] = pRoad->m_pt2.bottom;
	corners[topRight] = pRoad->m_pt2.top;
	loadFloat4PtSection(pRoad, pRoad->m_pt1.loc, roadNormal, roadVector, corners, uOffset, vOffset,
		pRoad->m_scale, pRoad->m_scale);
}

void W3DRoadBuffer::loadArc(RoadSegment *pRoad, Real uOffset)
{
	if (m_map==nullptr) {
		return;
	}
	const Real FLOAT_AMOUNT = MAP_HEIGHT_SCALE/8;
	const Real vOffset = (85.0f/512.0f);
	const Real halfWidth = pRoad->m_widthInTexture*pRoad->m_scale/2.0f;
	// The texture repeat per world unit, along and across, as loadFloat4PtSection lays it.
	const Real perUnit = 1.0f/(4.0f*pRoad->m_scale);
	Vector2 leftStart = pRoad->m_pt1.top - pRoad->m_pt1.loc;
	leftStart.Normalize();
	GenOnlineRoadArc arc;
	const Int pieces = GenOnlineRoadArcFromEnds(arc, pRoad->m_pt1.loc, leftStart, pRoad->m_pt2.loc, pRoad->m_curveRadius, k_arcStep);
	if (pieces == 0) {
		preloadRoadSegmentAt(pRoad, uOffset);
		return;
	}

	Vector2 top[GenOnlineRoadArc::MAX_PIECES+1];
	Vector2 bottom[GenOnlineRoadArc::MAX_PIECES+1];
	Int k;
	for (k=0; k<=pieces; k++) {
		top[k] = arc.loc[k] + arc.left[k]*halfWidth;
		bottom[k] = arc.loc[k] - arc.left[k]*halfWidth;
	}
	// The first and last edges are exactly the ends of the straights so no crack opens at the joins.
	top[0] = pRoad->m_pt1.top;
	bottom[0] = pRoad->m_pt1.bottom;
	top[pieces] = pRoad->m_pt2.top;
	bottom[pieces] = pRoad->m_pt2.bottom;

	Real z[GenOnlineRoadArc::MAX_PIECES+1];
	arcHeights(top, bottom, pieces, halfWidth, z);

	VertexFormatXYZDUV1 vb[2*(GenOnlineRoadArc::MAX_PIECES+1)];
	UnsignedShort ib[6*GenOnlineRoadArc::MAX_PIECES];
	const Real arcLength = arc.radius*arc.turn;
	for (k=0; k<=pieces; k++) {
		const Real u = uOffset + arcLength*k/pieces*perUnit;
		VertexFormatXYZDUV1 &b = vb[2*k];
		b.x = bottom[k].X;
		b.y = bottom[k].Y;
		b.z = z[k]+FLOAT_AMOUNT;
		b.diffuse = 0;
		b.u1 = u;
		b.v1 = vOffset + halfWidth*perUnit;
		VertexFormatXYZDUV1 &t = vb[2*k+1];
		t.x = top[k].X;
		t.y = top[k].Y;
		t.z = z[k]+FLOAT_AMOUNT;
		t.diffuse = 0;
		t.u1 = u;
		t.v1 = vOffset - halfWidth*perUnit;
	}
	// Two triangles a step, wound as the columns of loadFloat4PtSection.
	for (k=0; k<pieces; k++) {
		ib[6*k+0] = (UnsignedShort)(2*k+1);
		ib[6*k+1] = (UnsignedShort)(2*k);
		ib[6*k+2] = (UnsignedShort)(2*k+2);
		ib[6*k+3] = (UnsignedShort)(2*k+1);
		ib[6*k+4] = (UnsignedShort)(2*k+2);
		ib[6*k+5] = (UnsignedShort)(2*k+3);
	}
	TRoadSegInfo info;
	info.loc = pRoad->m_pt1.loc;
	info.roadNormal = leftStart*halfWidth;
	info.roadVector = pRoad->m_pt2.loc - pRoad->m_pt1.loc;
	info.corners[bottomLeft] = bottom[0];
	info.corners[bottomRight] = bottom[pieces];
	info.corners[topLeft] = top[0];
	info.corners[topRight] = top[pieces];
	info.uOffset = uOffset;
	info.vOffset = vOffset;
	info.scale = pRoad->m_scale;
	pRoad->SetRoadSegInfo(&info);
	pRoad->SetVertexBuffer(vb, 2*(pieces+1));
	pRoad->SetIndexBuffer(ib, 6*pieces);
}

static Bool isChainPiece(const RoadSegment &road)
{
	return road.m_type == SEGMENT || road.m_type == CURVE || road.m_type == SWITCH_UNDER;
}

// Each straight and arc starts its texture where the piece before it on the same road ended.
// The value wraps into the range from 0 to 1 because the texture repeats along the road.
void W3DRoadBuffer::chainTextureStarts(Real *uStart)
{
	Bool *done = NEW Bool[m_numRoads];
	Int i, j;
	for (i=0; i<m_numRoads; i++) {
		uStart[i] = 0.0f;
		done[i] = !isChainPiece(m_roads[i]);
	}
	// The first pass starts at the first piece of each road, and the second pass takes the closed loops left over.
	for (Int pass=0; pass<2; pass++) {
		for (i=0; i<m_numRoads; i++) {
			if (done[i]) continue;
			Bool hasBefore = false;
			for (j=0; pass==0 && j<m_numRoads && !hasBefore; j++) {
				hasBefore = j != i && isChainPiece(m_roads[j]) &&
					m_roads[j].m_uniqueID == m_roads[i].m_uniqueID && m_roads[j].m_pt2.loc == m_roads[i].m_pt1.loc;
			}
			if (hasBefore) continue;
			Real u = 0.0f;
			Int cur = i;
			Bool backwards = false;
			while (cur >= 0) {
				done[cur] = true;
				Vector2 along = m_roads[cur].m_pt2.loc - m_roads[cur].m_pt1.loc;
				Real length = along.Length();
				// An arc runs longer than its chord.
				if (m_roads[cur].m_type == CURVE && m_roads[cur].m_curveRadius > 0.0f) {
					const Real half = length/(2.0f*m_roads[cur].m_curveRadius);
					length = 2.0f*m_roads[cur].m_curveRadius*WWMath::Asin(half < 1.0f ? half : 1.0f);
				}
				if (m_roads[cur].m_type == SWITCH_UNDER) {
					length = switchLength(&m_roads[cur]);
				}
				// A piece walked backwards ends its texture here, so it starts one length earlier.
				const Real du = length/(4.0f*m_roads[cur].m_scale);
				if (backwards) {
					u -= du;
					u -= WWMath::Floorf(u);
					uStart[cur] = u;
				} else {
					uStart[cur] = u;
					u += du;
					u -= WWMath::Floorf(u);
				}
				const Vector2 end = backwards ? m_roads[cur].m_pt1.loc : m_roads[cur].m_pt2.loc;
				Int next = -1;
				backwards = false;
				for (j=0; j<m_numRoads && next<0; j++) {
					if (!done[j] && m_roads[j].m_uniqueID == m_roads[cur].m_uniqueID && m_roads[j].m_pt1.loc == end) {
						next = j;
					}
				}
				for (j=0; j<m_numRoads && next<0; j++) {
					if (!done[j] && m_roads[j].m_uniqueID == m_roads[cur].m_uniqueID && m_roads[j].m_pt2.loc == end) {
						next = j;
						backwards = true;
					}
				}
				cur = next;
			}
		}
	}
	delete[] done;
}

void W3DRoadBuffer::preloadSmoothSegmentsAndArcs()
{
	if (m_numRoads <= 0) {
		return;
	}
	Real *uStart = NEW Real[m_numRoads];
	chainTextureStarts(uStart);
	for (Int curRoad=0; curRoad<m_numRoads; curRoad++) {
		if (m_roads[curRoad].m_type == SEGMENT) {
			preloadRoadSegmentAt(&m_roads[curRoad], uStart[curRoad]);
		} else if (m_roads[curRoad].m_type == CURVE) {
			loadArc(&m_roads[curRoad], uStart[curRoad]);
		}
	}
	// Switches load after the straights because a merge reads the main road as laid.
	for (Int curRoad=0; curRoad<m_numRoads; curRoad++) {
		const Bool topLayer = (m_roads[curRoad].m_type == SWITCH_RAILS);
		if (topLayer || m_roads[curRoad].m_type == SWITCH_UNDER) {
			const Int branch = (topLayer && curRoad > 0) ? curRoad-1 : curRoad;
			loadSwitch(&m_roads[curRoad], uStart[branch], topLayer);
		}
	}
	delete[] uStart;
}
