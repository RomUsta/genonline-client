// index.html and the tests share this logic, so it touches no page element.
(function (root) {
	// Only the named game ships this top level archive.
	const MARKERS = { zerohour: 'inizh.big', generals: 'ini.big' };
	const SHOWN = { zerohour: 'INIZH.big', generals: 'INI.big' };
	const NAMES = { zerohour: 'Zero Hour', generals: 'Generals' };
	const DATA_PACK = /^data\/genonline_zerohour@[^/]+\.gpk$/i;

	// An empty folder name is a backslash that Chrome reports as a slash, and a line break would split the list of lines that the game gets.
	function usableParts(parts) {
		return parts.every((part) => part !== '' && part !== '.' && part !== '..' && !/[\\\n]/.test(part));
	}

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

	// The extra files take the place of picked files with the same name and join the picked folders whatever their case.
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

	// The marker may sit one folder down when the tester picked the parent of the game folder.
	function nestedFolder(paths, marker) {
		const hit = paths.find((path) => path.toLowerCase().endsWith('/' + marker) && path.split('/').length === 2);
		return hit ? hit.split('/')[0] : null;
	}

	function checkFolders(zeroHour, generals) {
		const errors = [];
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
		// A swap shows up once per folder, so only one of the two messages stays.
		const unique = Array.from(new Set(errors));
		if (unique.length === 0 && !zeroHour.some((path) => DATA_PACK.test(path))) {
			unique.push('The Zero Hour folder has no data/genonline_zerohour@<version>.gpk. This Generals Online data pack holds the fonts, so the game shows no text without it.');
		}
		return { errors: unique };
	}

	// Play reads these files first to learn early that a picked file can no longer be read.
	function probeEntries(entries) {
		return entries.filter((entry) => /^game\/(zh_generals\/)?ini(zh)?\.big$/i.test(entry.path) || DATA_PACK.test(entry.path.replace(/^game\//i, '')));
	}

	const api = { usableParts, mapPicked, overlay, checkFolders, probeEntries };
	if (typeof module !== 'undefined' && module.exports) {
		module.exports = api;
	} else {
		root.PickedFolders = api;
	}
})(typeof self !== 'undefined' ? self : this);
