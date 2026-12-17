#pragma once

class TextureClass;
struct RenderRoadRelief;

// Relief maps for road textures, ported from Ronin's D3D9 road shader.
// A road texture "TRRoad.tga" takes its relief from "TRRoad_NRM.tga" beside it, with the normal in rgb and the height in alpha.
namespace GenOnlineRoadRelief
{
	// Returns a new reference to the relief map, or null when the road texture has none.
	TextureClass *load(const char *roadTextureName);

	// Fills the relief draw inputs from the terrain lighting of the map.
	void describe(RenderRoadRelief &relief, TextureClass *reliefTexture);
}
