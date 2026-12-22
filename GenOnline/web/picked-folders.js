// Pure logic of the picked game folders, shared by index.html and its tests.
(function (root) {
	// A top level archive that only the named game ships.
	const MARKERS = { zerohour: 'inizh.big', generals: 'ini.big' };
	const SHOWN = { zerohour: 'INIZH.big', generals: 'INI.big' };
	const NAMES = { zerohour: 'Zero Hour', generals: 'Generals' };
	const DATA_PACK = /^data\/genonline_zerohour@[^/]+\.gpk$/i;

	// Chrome reports a backslash in a file name as a slash, so such a name arrives with an empty folder name.
	// The game gets the files as a list of lines, so a name with a line break would shift every file after it.
	function usableParts(parts) {
		return parts.every((part) => part !== '' && part !== '.' && part !== '..' && !/[\\\n]/.test(part));
	}

	// The folders take the layout of the import, Zero Hour at game and Generals at game/ZH_Generals.
	// Names that differ only in case keep the first file, because a Windows folder never holds both.
	function mapPicked(zeroHour, generals) {
		zeroHour = zeroHour.filter(({ path }) => !path.toLowerCase().startsWith('zh_generals/'));
		const seen = new Map();
		const skipped = [];
		const duplicates = [];
		for (const [list, target] of [[zeroHour, ['game']], [generals, ['game', 'ZH_Generals']]]) {
			for (const { path, file } of list) {
				const parts = target.concat(path.split('/'));
				if (!usableParts(parts)) {
					skipped.push(path);
					continue;
				}
				const full = parts.join('/');
				const key = full.toLowerCase();
				if (seen.has(key)) {
					duplicates.push(full);
				} else {
					seen.set(key, { path: full, file });
				}
			}
		}
		return { entries: Array.from(seen.values()), skipped, duplicates };
	}

	function hasPath(paths, wanted) {
		return paths.some((path) => path.toLowerCase() === wanted);
	}

	// The marker may sit one folder down when the tester picked the parent of the game folder.
	function nestedFolder(paths, marker) {
		const hit = paths.find((path) => path.toLowerCase().endsWith('/' + marker) && path.split('/').length === 2);
		return hit ? hit.split('/')[0] : null;
	}

	// The paths are relative to each picked folder. An error blocks Play, a warning does not.
	function checkFolders(zeroHour, generals) {
		const errors = [];
		const warnings = [];
		const picked = { zerohour: zeroHour, generals };
		for (const kind of ['zerohour', 'generals']) {
			const paths = picked[kind];
			const other = kind === 'zerohour' ? 'generals' : 'zerohour';
			if (paths.length === 0) {
				errors.push('The ' + NAMES[kind] + ' folder is empty.');
			} else if (!hasPath(paths, MARKERS[kind])) {
				const nested = nestedFolder(paths, MARKERS[kind]);
				if (hasPath(picked[other], MARKERS[kind]) && hasPath(paths, MARKERS[other])) {
					errors.push('The Zero Hour and Generals folders are swapped.');
				} else if (hasPath(paths, MARKERS[other])) {
					errors.push('The ' + NAMES[kind] + ' folder holds ' + NAMES[other] + '. Choose the ' + NAMES[kind] + ' folder.');
				} else if (nested) {
					errors.push('The ' + NAMES[kind] + ' game is in the folder ' + nested + '. Choose that folder.');
				} else {
					errors.push('The ' + NAMES[kind] + ' folder has no ' + SHOWN[kind] + '. Choose the installed ' + NAMES[kind] + ' game folder.');
				}
			}
		}
		// A swap shows up twice, once per folder, so keep one message.
		const unique = Array.from(new Set(errors));
		if (unique.length === 0 && !zeroHour.some((path) => DATA_PACK.test(path))) {
			warnings.push('The Zero Hour folder has no data/genonline_zerohour@<version>.gpk, so the game shows the retail menus.');
		}
		return { errors: unique, warnings };
	}

	// The files that Play reads first to learn early that a picked file can no longer be read.
	function probeEntries(entries) {
		return entries.filter((entry) => /^game\/(zh_generals\/)?ini(zh)?\.big$/i.test(entry.path) || DATA_PACK.test(entry.path.replace(/^game\//i, '')));
	}

	const api = { usableParts, mapPicked, checkFolders, probeEntries };
	if (typeof module !== 'undefined' && module.exports) {
		module.exports = api;
	} else {
		root.PickedFolders = api;
	}
})(typeof self !== 'undefined' ? self : this);
