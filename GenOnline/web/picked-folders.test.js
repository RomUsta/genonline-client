const test = require('node:test');
const assert = require('node:assert');
const { usableParts, mapPicked, checkFolders, probeEntries } = require('./picked-folders.js');

const list = (...paths) => paths.map((path) => ({ path, file: { name: path } }));
const names = (paths) => paths.map((entry) => entry.path);

test('usableParts refuses empty, dot, backslash and line break names', () => {
	assert.ok(usableParts(['game', 'Data', 'a.ini']));
	assert.ok(!usableParts(['game', '', 'a.ini']));
	assert.ok(!usableParts(['game', '..', 'a.ini']));
	assert.ok(!usableParts(['game', 'a\\b']));
	assert.ok(!usableParts(['game', 'a\nb']));
});

test('mapPicked places Zero Hour at game and Generals below it', () => {
	const { entries } = mapPicked(list('INIZH.big', 'Data/a.ini'), list('INI.big'));
	assert.deepStrictEqual(names(entries), ['game/INIZH.big', 'game/Data/a.ini', 'game/ZH_Generals/INI.big']);
});

test('mapPicked skips unusable names and reports them', () => {
	const { entries, skipped } = mapPicked(list('ok.big', '/bad.big', 'a/../b'), []);
	assert.deepStrictEqual(names(entries), ['game/ok.big']);
	assert.deepStrictEqual(skipped, ['/bad.big', 'a/../b']);
});

test('mapPicked keeps the first of names that differ only in case', () => {
	const { entries, duplicates } = mapPicked(list('Data/A.ini', 'data/a.INI'), list('x.big'));
	assert.deepStrictEqual(names(entries), ['game/Data/A.ini', 'game/ZH_Generals/x.big']);
	assert.deepStrictEqual(duplicates, ['game/data/a.INI']);
});

test('mapPicked takes the separate Generals over a ZH_Generals folder in Zero Hour', () => {
	const { entries } = mapPicked(list('INIZH.big', 'zh_generals/INI.big', 'zh_generals/old.big'), list('INI.big'));
	assert.deepStrictEqual(names(entries), ['game/INIZH.big', 'game/ZH_Generals/INI.big']);
});

const zh = ['INIZH.big', 'data/genonline_zerohour@1.2.3.gpk'];
const gen = ['INI.big'];

test('checkFolders accepts the right folders with the data pack', () => {
	assert.deepStrictEqual(checkFolders(zh, gen), { errors: [], warnings: [] });
});

test('checkFolders matches file names case-insensitively', () => {
	assert.deepStrictEqual(checkFolders(['inizh.BIG', 'Data/GenOnline_ZeroHour@1.gpk'], ['Ini.Big']), { errors: [], warnings: [] });
});

test('checkFolders warns without the data pack', () => {
	const result = checkFolders(['INIZH.big'], gen);
	assert.deepStrictEqual(result.errors, []);
	assert.strictEqual(result.warnings.length, 1);
});

test('checkFolders reports swapped folders once', () => {
	assert.deepStrictEqual(checkFolders(gen, zh).errors, ['The Zero Hour and Generals folders are swapped.']);
});

test('checkFolders names a Generals folder picked for Zero Hour', () => {
	const result = checkFolders(gen, gen);
	assert.ok(result.errors[0].includes('Zero Hour folder holds Generals'));
});

test('checkFolders points at the game folder one level down', () => {
	const result = checkFolders(['Zero Hour/INIZH.big'], gen);
	assert.ok(result.errors[0].includes('in the folder Zero Hour'));
});

test('checkFolders reports an empty and an unknown folder', () => {
	assert.ok(checkFolders([], gen).errors[0].includes('is empty'));
	assert.ok(checkFolders(['readme.txt'], gen).errors[0].includes('no INIZH.big'));
});

test('probeEntries selects the archives and the data pack only', () => {
	const { entries } = mapPicked(list('INIZH.big', 'Data/INI.big', 'data/genonline_zerohour@1.gpk'), list('ini.big', 'Textures.big'));
	assert.deepStrictEqual(names(probeEntries(entries)), ['game/INIZH.big', 'game/data/genonline_zerohour@1.gpk', 'game/ZH_Generals/ini.big']);
});
