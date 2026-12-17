#include "W3DDevice/GameClient/GenOnline/GenOnlineRoadRelief.h"

#include "Common/GlobalData.h"
#include "WW3D2/assetmgr.h"
#include "WW3D2/RenderTypes.h"
#include "WW3D2/texture.h"

#include <cmath>
#include <cstdio>
#include <cstring>

// The relief height at full alpha as a share of the road texture width.
static const float k_reliefDepth = 1.0f / 56.0f;
// Parallax fades out with the camera distance in world units, as Ronin's terrain parallax does.
static const float k_parallaxFadeStart = 0.0f;
static const float k_parallaxFadeEnd = 1300.0f;

static float luminance(const RGBColor &color)
{
	return color.red * 0.299f + color.green * 0.587f + color.blue * 0.114f;
}

TextureClass *GenOnlineRoadRelief::load(const char *roadTextureName, const char *suffix)
{
	if (roadTextureName == nullptr || roadTextureName[0] == '\0' || suffix == nullptr)
	{
		return nullptr;
	}

	char name[260];
	std::snprintf(name, sizeof(name), "%s", roadTextureName);
	char *dot = std::strrchr(name, '.');
	if (dot != nullptr)
	{
		*dot = '\0';
	}
	const size_t length = std::strlen(name);
	std::snprintf(name + length, sizeof(name) - length, "%s.tga", suffix);

	WW3DAssetManager *assets = WW3DAssetManager::Get_Instance();
	TextureClass *texture = (assets != nullptr) ? assets->Get_Texture(name) : nullptr;
	if (texture == nullptr)
	{
		return nullptr;
	}
	texture->Init();
	if (texture->Is_Missing_Texture())
	{
		REF_PTR_RELEASE(texture);
		return nullptr;
	}
	texture->Get_Filter().Set_Mip_Mapping(TextureFilterClass::FILTER_TYPE_BEST);
	texture->Get_Filter().Set_U_Addr_Mode(TextureFilterClass::TEXTURE_ADDRESS_REPEAT);
	texture->Get_Filter().Set_V_Addr_Mode(TextureFilterClass::TEXTURE_ADDRESS_REPEAT);
	return texture;
}

void GenOnlineRoadRelief::describe(RenderRoadRelief &relief, TextureClass *reliefTexture, float vPerU)
{
	relief = RenderRoadRelief();
	if (reliefTexture == nullptr || TheGlobalData == nullptr)
	{
		return;
	}

	// The terrain light position is the direction the light travels, so the sun lies the other way.
	const Coord3D &travel = TheGlobalData->m_terrainLightPos[0];
	float sun[3] = { -travel.x, -travel.y, -travel.z };
	const float sunLength = std::sqrt(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]);
	if (sunLength <= 1.0e-6f)
	{
		return;
	}

	// Without sun light the relief has nothing to shade, and the light ratio would turn the road black.
	const float sunIntensity = luminance(TheGlobalData->m_terrainDiffuse[0]);
	if (sunIntensity <= 0.0f)
	{
		return;
	}

	relief.texture = reliefTexture;
	for (int i = 0; i < 3; ++i)
	{
		relief.sun_direction[i] = sun[i] / sunLength;
	}
	relief.sun_intensity = sunIntensity;
	relief.ambient_intensity = luminance(TheGlobalData->m_terrainAmbient[0]);
	relief.parallax_depth = k_reliefDepth;
	relief.parallax_fade_start = k_parallaxFadeStart;
	relief.parallax_fade_end = k_parallaxFadeEnd;
	relief.v_per_u = (vPerU > 1.0f) ? vPerU : 1.0f;
}
