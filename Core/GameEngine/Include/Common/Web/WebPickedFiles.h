#pragma once

// This mounts the game folders the player picked on the page at mountPoint and reads them in place.
// A failed mount does not fall back to an imported copy, because the tester chose the folders.
enum class WebPickedMount
{
	NotPicked,
	Mounted,
	Failed
};
WebPickedMount WebMountPickedFiles(const char *mountPoint);
