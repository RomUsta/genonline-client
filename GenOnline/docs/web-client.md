# Web client

The web client is Zero Hour built for WebAssembly. It runs in a desktop browser for testing and for watching replays on
any operating system with one build. It is not published for players. The page ships no game data: it reads the Zero
Hour and Generals folders of a copy the tester owns, in place or from a copy in the browser storage.

## Get a build

- Open the preview of a pull request or release, see [web-previews.md](web-previews.md),
- download the `GeneralsMD-web` artifact of a Generals Online CI run, or
- build it with emsdk 7.0.5:

```sh
source <emsdk>/emsdk_env.sh
cmake --preset web
cmake --build --preset web
```

The page is in `build/web/GeneralsMD`: `index.html`, `genonline_zerohour.js`, `genonline_zerohour.wasm`, the three worker
scripts and `serve.py`.
The page also loads `picked-folders.js` and `picked-reader.js`.

## Run it

```sh
python3 serve.py
```

Run it in the page folder, or pass the folder: `python3 GenOnline/web/serve.py build/web/GeneralsMD`. Then open
<http://localhost:8000/> in Chrome or Edge. Firefox and Safari are not tested.

The game needs shared memory for its threads and audio. A browser allows it only when the page is served with the
`Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp` headers. `serve.py` sends
them and listens on `127.0.0.1` only. A plain file server or opening `index.html` from disk does not work.

## Use it

The Zero Hour folder needs the Generals Online data pack of the build, `data/genonline_zerohour@<version>.gpk`. The
pack holds the fonts, so without it the game shows no text, and a release-tagged build exits.

1. Choose the Zero Hour folder of the installed game. Chrome asks to upload the files, but nothing leaves the computer.
   The game reads the folder in place, so it can stay under Program Files. A Steam install holds Generals in the
   `ZH_Generals` folder. The page asks for the Generals folder only when that one is missing. It checks that the Zero
   Hour folder holds `INIZH.big` and the Generals folder holds `INI.big`, and it names a swapped pair, an empty folder
   or a parent folder. Play and Import stay off until the check passes. The Zero Hour folder also
   needs the data pack, unless `data/packs.txt` next to the page names one that the page serves. File names are
   matched without regard to case.
2. Press Play to start the game. It draws at the size that the browser window has at that moment, and a later resize
   scales the picture. Chosen folders are read again on each visit, so choose them again after a reload.
   Import instead copies the folders into the browser storage, about 2.6 GB, and later visits can press Play without
   choosing them. Import again after the game files change. Folders chosen on a visit take the place of the copy.
   Play and the replay picker stay off until the game is chosen or an import finishes.
3. To watch a replay, pick a `.rep` file with "Watch a Zero Hour replay". The page saves it in the replays folder of the
   game and starts it.
4. To play with the [community patch](https://github.com/TheSuperHackers/GeneralsGamePatch2/releases), choose a release
   under "Community patch". Play downloads it once, checks its digest and keeps it in the browser storage. The Generals
   Online data pack wins over it. The page leaves out a patch archive of the picked folder when a release is chosen. An
   imported copy keeps its own patch archive, which wins over the chosen release.
5. The game runs once per page. Reload the page to start it again.

A replay address in the page address starts that replay directly, for example
`http://localhost:8000/?replay=https://genonline-matchdata-live.s3.de.io.cloud.ovh.net/replays/<date>/<match>/<player>/<file>.rep`.
The page saves it in the replays folder like a picked file. Without an imported copy the page waits for the folders and
Play. `serve.py` fetches replays from the Generals Online match
data storage for the page, because that storage sends no cross-origin headers. A replay address on the page's own server
also works. Other sites are refused. `serve.py` fetches the community patch from GitHub for the same reason.

Command line arguments go in the address as `arg` entries, for example
`http://localhost:8000/?arg=-quickstart` or `?arg=-headless&arg=-replay&arg=match.rep`.

## Check replays without a browser

The `web-node` preset builds the same game for Node. It reads the game files from disk and checks replays headlessly:

```sh
cmake --preset web-node
cmake --build --preset web-node
cd <game folder>
GGC_NO_AUDIO=1 node <repo>/build/web-node/GeneralsMD/genonline_zerohour.js -headless -replay /path/to/match.rep
```

The game folder holds the retail archives and the `data` folder with the Generals Online data pack the replay was
recorded with. A replay name without a folder is read from the Replays folder in the user data folder of the game.

## Limits

- Chrome refuses to read a chosen file that changed on disk after it was chosen. Play reads the first byte of the key
  files and names the file that fails. A file that fails during the game ends the game with that file name in the
  message. Choose the folders again after the game files change.
- Files whose names differ only in case keep the first one. Files with an empty, `.`, `..` or backslash name part are
  left out.
- Files the game writes into a chosen folder stay in memory and are gone after a reload. Options and replays live in
  the browser storage in both cases.
- The intro and briefing videos do not play. The screen stays black for their length.
- Online play is off.
- The browser starts audio after the first click or key press on the page.
