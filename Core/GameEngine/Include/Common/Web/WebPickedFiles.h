#pragma once

// Mounts the game folders the player picked on the page at mountPoint and reads them in place.
// Returns false when the page picked no folders.
bool WebMountPickedFiles(const char *mountPoint);
