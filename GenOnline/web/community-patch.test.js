const test = require('node:test');
const assert = require('node:assert');
const zlib = require('node:zlib');
const { INSTALLED, releasesFrom, readBig, checkDigest } = require('./community-patch.js');

const digest = 'sha256:' + 'a'.repeat(64);
const release = (tag, asset) => ({ tag_name: tag, draft: false, prerelease: false, assets: [asset] });

function zipOf(files, method) {
	const locals = [];
	const central = [];
	let offset = 0;
	for (const [name, text] of files) {
		const raw = Buffer.from(text);
		const data = method === 8 ? zlib.deflateRawSync(raw) : raw;
		const local = Buffer.alloc(30 + 4);
		local.writeUInt32LE(0x04034b50, 0);
		local.writeUInt16LE(name.length, 26);
		local.writeUInt16LE(4, 28);
		const entry = Buffer.alloc(46);
		entry.writeUInt32LE(0x02014b50, 0);
		entry.writeUInt16LE(method, 10);
		entry.writeUInt32LE(data.length, 20);
		entry.writeUInt32LE(raw.length, 24);
		entry.writeUInt16LE(name.length, 28);
		entry.writeUInt32LE(offset, 42);
		locals.push(local.subarray(0, 30), Buffer.from(name), local.subarray(30), data);
		central.push(entry, Buffer.from(name));
		offset += 34 + name.length + data.length;
	}
	const directory = Buffer.concat(central);
	const end = Buffer.alloc(22);
	end.writeUInt32LE(0x06054b50, 0);
	end.writeUInt16LE(files.length, 10);
	end.writeUInt32LE(directory.length, 12);
	end.writeUInt32LE(offset, 16);
	return new Uint8Array(Buffer.concat([...locals, directory, end])).buffer;
}

test('releasesFrom keeps the order and leaves out releases it cannot check', () => {
	const list = releasesFrom([
		release('1.1.0', { name: 'patch.zip', digest }),
		release('1.0.1', { name: 'patch.zip', digest: null }),
		release('../x', { name: 'patch.zip', digest }),
		{ ...release('1.0.0', { name: 'patch.zip', digest }), draft: true },
		release('0.9', { name: 'patch.zip', digest }),
	]);
	assert.deepStrictEqual(list.map((entry) => entry.tag), ['1.1.0', '0.9']);
});

test('readBig unpacks the archive of a deflated and a stored zip', async () => {
	for (const method of [8, 0]) {
		const big = await readBig(zipOf([['readme.txt', 'x'], ['Patch.BIG', 'BIGF data']], method));
		assert.strictEqual(Buffer.from(big).toString(), 'BIGF data');
	}
});

test('readBig refuses other files and a zip without one archive', async () => {
	await assert.rejects(readBig(new ArrayBuffer(100)), /not a zip/);
	await assert.rejects(readBig(zipOf([['readme.txt', 'x']], 8)), /one BIG/);
	await assert.rejects(readBig(zipOf([['a.big', 'x'], ['b.big', 'x']], 8)), /one BIG/);
});

test('checkDigest refuses changed data', async () => {
	const data = new TextEncoder().encode('abc');
	await checkDigest(data, 'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad');
	await assert.rejects(checkDigest(data, digest.slice(7)), /does not match/);
});

test('INSTALLED matches only a patch at the top of the game folder', () => {
	assert.ok(INSTALLED.test('game/500_900_CommunityPatch_CoreINI.big'));
	assert.ok(!INSTALLED.test('game/backup/500_900_CommunityPatch_CoreINI.big'));
	assert.ok(!INSTALLED.test('game/INIZH.big'));
});
