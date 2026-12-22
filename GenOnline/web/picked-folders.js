// index.html and the tests share this logic, so it touches no page element.
(function (root) {
	// Only the named game ships this top level archive.
	const MARKERS = { zerohour: 'inizh.big', generals: 'ini.big' };
	const SHOWN = { zerohour: 'INIZH.big', generals: 'INI.big' };
	const NAMES = { zerohour: 'Zero Hour', generals: 'Generals' };
	// A Steam install keeps Generals in this folder of Zero Hour, which is also where the game looks for it.
	const NESTED_GENERALS = 'zh_generals/';
	const DATA_PACK = /^data\/genonline_zerohour@[^/]+\.gpk$/i;

	// An empty folder name is a backslash that Chrome reports as a slash, and a line break would split the list of lines that the game gets.
	function usableParts(parts) {
		return parts.every((part) => part !== '' && part !== '.' && part !== '..' && !/[\\\n]/.test(part));
	}

	// The game opens the nested Generals folder only as ZH_Generals, so any other case of the name changes to it.
	function relativePath(path) {
		return path.split('/').slice(1).join('/').replace(/^zh_generals\//i, 'ZH_Generals/');
	}

	// The Generals inside the Zero Hour folder wins over a separate one, and a leftover folder without the game gives way to it.
	// Names that differ only in case keep the first file, because a Windows folder never holds both.
	function mapPicked(zeroHour, generals) {
		if (hasGenerals(zeroHour.map((entry) => entry.path))) {
			generals = [];
		} else if (generals.length > 0) {
			zeroHour = zeroHour.filter(({ path }) => !path.toLowerCase().startsWith(NESTED_GENERALS));
		}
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

	// The game looks into the folder that matches its spelling first, so a data folder next to Data hides Data/Scripts.
	function overlay(entries, extra) {
		const folders = new Map();
		for (const { path } of entries) {
			for (let at = path.indexOf('/'); at !== -1; at = path.indexOf('/', at + 1)) {
				const folder = path.slice(0, at);
				if (!folders.has(folder.toLowerCase())) {
					folders.set(folder.toLowerCase(), folder);
				}
			}
		}
		const placed = extra.map(({ path, file }) => {
			const parts = path.split('/');
			const name = parts.pop();
			let folder = '';
			for (const part of parts) {
				folder = folders.get((folder + part).toLowerCase()) || folder + part;
				folder += '/';
			}
			return { path: folder + name, file };
		});
		const names = new Set(placed.map((entry) => entry.path.toLowerCase()));
		return entries.filter((entry) => !names.has(entry.path.toLowerCase())).concat(placed);
	}

	function hasPath(paths, wanted) {
		return paths.some((path) => path.toLowerCase() === wanted);
	}

	function hasGenerals(zeroHour) {
		return hasPath(zeroHour, NESTED_GENERALS + MARKERS.generals);
	}

	// The result is true when the Zero Hour folder is right but the tester still has to choose a Generals folder.
	function needsGenerals(zeroHour, generals) {
		return generals.length === 0 && hasPath(zeroHour, MARKERS.zerohour) && !hasGenerals(zeroHour);
	}

	// The marker may sit one folder down when the tester picked the parent of the game folder.
	function nestedFolder(paths, marker) {
		const hit = paths.find((path) => path.toLowerCase().endsWith('/' + marker) && path.split('/').length === 2);
		return hit ? hit.split('/')[0] : null;
	}

	// The Generals folder counts only when it was picked and the Zero Hour folder does not hold the game already.
	function checkFolders(zeroHour, generals, packServed) {
		const errors = [];
		const picked = { zerohour: zeroHour, generals };
		const kinds = generals.length === 0 || hasGenerals(zeroHour) ? ['zerohour'] : ['zerohour', 'generals'];
		for (const kind of kinds) {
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
		// A swap shows up once per folder, so only one of the two messages stays.
		const unique = Array.from(new Set(errors));
		if (unique.length === 0 && !packServed && !zeroHour.some((path) => DATA_PACK.test(path))) {
			unique.push('The Zero Hour folder has no data/genonline_zerohour@<version>.gpk. This Generals Online data pack holds the fonts, so the game shows no text without it.');
		}
		return { errors: unique };
	}

	// Play reads these files first to learn early that a picked file can no longer be read.
	function probeEntries(entries) {
		return entries.filter((entry) => /^game\/(zh_generals\/)?ini(zh)?\.big$/i.test(entry.path) || DATA_PACK.test(entry.path.replace(/^game\//i, '')));
	}

	const api = { usableParts, relativePath, mapPicked, overlay, hasGenerals, needsGenerals, checkFolders, probeEntries };
	if (typeof module !== 'undefined' && module.exports) {
		module.exports = api;
	} else {
		root.PickedFolders = api;
	}
})(typeof self !== 'undefined' ? self : this);
