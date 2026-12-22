#include "Common/Web/WebFileSystem.h"
#include "Common/Web/WebPickedFiles.h"

#include <emscripten/wasmfs.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

// The page puts the Zero Hour folder at game and the Generals folder at game/ZH_Generals, picked or imported.
bool WebMountGameFiles()
{
	backend_t opfs = wasmfs_create_opfs_backend();
	if (opfs == nullptr || wasmfs_create_directory("/opfs", 0777, opfs) != 0)
	{
		fprintf(stderr, "The browser storage cannot be mounted\n");
		return false;
	}
	mkdir("/opfs/home", 0777);
	setenv("HOME", "/opfs/home", 1);
	// Folders picked on this visit are read in place and take the place of an imported copy.
	const WebPickedMount picked = WebMountPickedFiles("/picked");
	if (picked == WebPickedMount::Failed)
	{
		return false;
	}
	const char *game = picked == WebPickedMount::Mounted ? "/picked/game" : "/opfs/game";
	// WasmFS leaves out the name of a folder mounted at the root, so the working folder reads back as //game and needs /game to exist.
	symlink(game, "/game");
	if (chdir("/game") != 0)
	{
		fprintf(stderr, "No game folder was picked or imported\n");
		return false;
	}
	return true;
}
