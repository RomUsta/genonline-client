#pragma once

class TextureClass;
struct RenderRoadRelief;

// Relief maps for road textures, ported from Ronin's D3D9 road shader.
// A road texture "TRRoad.tga" takes its relief from "TRRoad_NRM.tga" beside it, with the normal in rgb and the height in alpha.
namespace GenOnlineRoadRelief
{
	// Returns a new reference to the map beside the road texture with the suffix, or null when there is none.
	// A track also has its rails overlay in "_RAILS" and the relief of that overlay in "_RAILS_NRM".
	TextureClass *load(const char *roadTextureName, const char *suffix = "_NRM");

	// Fills the relief draw inputs from the terrain lighting of the map.
	// The rails overlay packs its texture vPerU times denser across the road than along it.
	void describe(RenderRoadRelief &relief, TextureClass *reliefTexture, float vPerU = 1.0f);
}
