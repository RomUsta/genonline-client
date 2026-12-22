// The releases of the community patch that the tester can play with, shared by index.html and its tests.
(function (root) {
	const RELEASES = 'https://api.github.com/repos/TheSuperHackers/GeneralsGamePatch2/releases';
	const NAME = /^\w[\w.-]*$/;
	// The archive of a patch that the player installed at the top of the game folder.
	const INSTALLED = /^game\/[^/]*CommunityPatch[^/]*\.big$/i;

	// The releases keep the order of GitHub with the newest first, and one without a digest is left out because its download cannot be checked.
	function releasesFrom(list) {
		const releases = [];
		for (const release of list) {
			const asset = release.assets.find((entry) => NAME.test(entry.name) && entry.name.endsWith('.zip') && /^sha256:[0-9a-f]{64}$/.test(entry.digest));
			if (!release.draft && NAME.test(release.tag_name) && asset) {
				releases.push({ tag: release.tag_name, prerelease: release.prerelease, name: asset.name, sha256: asset.digest.slice(7) });
			}
		}
		return releases;
	}

	async function inflate(bytes) {
		const stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream('deflate-raw'));
		return new Uint8Array(await new Response(stream).arrayBuffer());
	}

	// A release zip holds one BIG archive.
	async function readBig(zip) {
		const view = new DataView(zip);
		let end = zip.byteLength - 22;
		while (end >= 0 && view.getUint32(end, true) !== 0x06054b50) {
			--end;
		}
		if (end < 0) {
			throw new Error('the release is not a zip file');
		}
		const found = [];
		let at = view.getUint32(end + 16, true);
		for (let left = view.getUint16(end + 10, true); left > 0; --left) {
			const nameLength = view.getUint16(at + 28, true);
			const name = new TextDecoder().decode(new Uint8Array(zip, at + 46, nameLength));
			if (name.toLowerCase().endsWith('.big')) {
				found.push({
					method: view.getUint16(at + 10, true),
					packed: view.getUint32(at + 20, true),
					size: view.getUint32(at + 24, true),
					header: view.getUint32(at + 42, true),
				});
			}
			at += 46 + nameLength + view.getUint16(at + 30, true) + view.getUint16(at + 32, true);
		}
		if (found.length !== 1 || (found[0].method !== 0 && found[0].method !== 8)) {
			throw new Error('the release does not hold one BIG archive');
		}
		const { method, packed, size, header } = found[0];
		const start = header + 30 + view.getUint16(header + 26, true) + view.getUint16(header + 28, true);
		const bytes = new Uint8Array(zip, start, packed);
		const big = method === 8 ? await inflate(bytes) : bytes;
		if (big.length !== size) {
			throw new Error('the archive in the release is incomplete');
		}
		return big;
	}

	async function checkDigest(data, sha256) {
		const digest = new Uint8Array(await crypto.subtle.digest('SHA-256', data));
		if (Array.from(digest, (byte) => byte.toString(16).padStart(2, '0')).join('') !== sha256) {
			throw new Error('the download does not match the digest of the release');
		}
	}

	async function list() {
		const response = await fetch(RELEASES);
		if (!response.ok) {
			throw new Error('GitHub answered ' + response.status);
		}
		return releasesFrom(await response.json());
	}

	// GitHub sends the release files without cross-origin headers, so the server of the page fetches them.
	// The browser storage keeps the archive, and the name with the digest makes a replaced release download again.
	async function install(release) {
		const folder = await (await navigator.storage.getDirectory()).getDirectoryHandle('community-patch', { create: true });
		const name = release.tag + '-' + release.sha256.slice(0, 12) + '.big';
		const path = '/opfs/community-patch/' + name;
		const handle = await folder.getFileHandle(name, { create: true });
		// The storage takes over the data only when the write completes, so an interrupted one leaves an empty file.
		if ((await handle.getFile()).size > 0) {
			return path;
		}
		const response = await fetch('patch?tag=' + encodeURIComponent(release.tag) + '&name=' + encodeURIComponent(release.name));
		if (!response.ok) {
			throw new Error(response.statusText || 'the server answered ' + response.status);
		}
		const zip = await response.arrayBuffer();
		await checkDigest(zip, release.sha256);
		const big = await readBig(zip);
		const writable = await handle.createWritable();
		await writable.write(big);
		await writable.close();
		return path;
	}

	const api = { INSTALLED, releasesFrom, readBig, checkDigest, list, install };
	if (typeof module !== 'undefined' && module.exports) {
		module.exports = api;
	} else {
		root.CommunityPatch = api;
	}
})(typeof self !== 'undefined' ? self : this);
