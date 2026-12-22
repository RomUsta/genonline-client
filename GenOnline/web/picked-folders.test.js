const test = require('node:test');
const assert = require('node:assert');
const { usableParts, relativePath, mapPicked, overlay, hasGenerals, needsGenerals, checkFolders, probeEntries } = require('./picked-folders.js');

const list = (...paths) => paths.map((path) => ({ path, file: { name: path } }));
const names = (paths) => paths.map((entry) => entry.path);

test('usableParts refuses empty, dot, backslash and line break names', () => {
	assert.ok(usableParts(['game', 'Data', 'a.ini']));
	assert.ok(!usableParts(['game', '', 'a.ini']));
	assert.ok(!usableParts(['game', '..', 'a.ini']));
	assert.ok(!usableParts(['game', 'a\\b']));
	assert.ok(!usableParts(['game', 'a\nb']));
});

test('relativePath drops the picked folder and spells the nested Generals folder as the game does', () => {
	assert.strictEqual(relativePath('Zero Hour/zh_generals/INI.big'), 'ZH_Generals/INI.big');
	assert.strictEqual(relativePath('Zero Hour/Data/zh_generals/a.ini'), 'Data/zh_generals/a.ini');
	assert.strictEqual(relativePath('ZH_GENERALS/INI.big'), 'INI.big');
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

test('mapPicked takes the Generals inside the Zero Hour folder over a separate one', () => {
	const { entries } = mapPicked(list('INIZH.big', 'ZH_Generals/INI.big'), list('INI.big', 'other.big'));
	assert.deepStrictEqual(names(entries), ['game/INIZH.big', 'game/ZH_Generals/INI.big']);
});

test('mapPicked drops a ZH_Generals folder without the game for the separate Generals', () => {
	const { entries } = mapPicked(list('INIZH.big', 'zh_generals/readme.txt'), list('INI.big'));
	assert.deepStrictEqual(names(entries), ['game/INIZH.big', 'game/ZH_Generals/INI.big']);
});

test('needsGenerals asks only for a right Zero Hour folder without Generals', () => {
	assert.ok(needsGenerals(['INIZH.big'], []));
	assert.ok(!needsGenerals(['INIZH.big'], ['INI.big']));
	assert.ok(!needsGenerals(['INIZH.big', 'ZH_GENERALS/ini.BIG'], []));
	assert.ok(!needsGenerals(['readme.txt'], []));
	assert.ok(hasGenerals(['zh_generals/INI.big']));
});

test('checkFolders accepts a Zero Hour folder that holds Generals', () => {
	assert.deepStrictEqual(checkFolders(zh.concat('ZH_Generals/INI.big'), []), { errors: [] });
});

test('overlay puts the data pack into the picked Data folder', () => {
	const entries = list('game/Data/Scripts/SkirmishScripts.scb', 'game/INIZH.big');
	const result = names(overlay(entries, list('game/data/genonline_zerohour@1.gpk')));
	assert.deepStrictEqual(result, ['game/Data/Scripts/SkirmishScripts.scb', 'game/INIZH.big', 'game/Data/genonline_zerohour@1.gpk']);
});

test('overlay replaces a picked file and keeps a new folder as it is', () => {
	const result = overlay(list('game/Data/Pack.gpk'), [{ path: 'game/data/pack.gpk', file: 'new' }, { path: 'game/New/a', file: 'a' }]);
	assert.deepStrictEqual(result, [{ path: 'game/Data/pack.gpk', file: 'new' }, { path: 'game/New/a', file: 'a' }]);
});

const zh = ['INIZH.big', 'data/genonline_zerohour@1.2.3.gpk'];
const gen = ['INI.big'];

test('checkFolders accepts the right folders with the data pack', () => {
	assert.deepStrictEqual(checkFolders(zh, gen), { errors: [] });
});

test('checkFolders matches file names case-insensitively', () => {
	assert.deepStrictEqual(checkFolders(['inizh.BIG', 'Data/GenOnline_ZeroHour@1.gpk'], ['Ini.Big']), { errors: [] });
});

test('checkFolders refuses a folder without the data pack', () => {
	const { errors } = checkFolders(['INIZH.big'], gen);
	assert.strictEqual(errors.length, 1);
	assert.ok(errors[0].includes('holds the fonts'));
});

test('checkFolders accepts a folder without the data pack when the page serves it', () => {
	assert.deepStrictEqual(checkFolders(['INIZH.big'], gen, true), { errors: [] });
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
