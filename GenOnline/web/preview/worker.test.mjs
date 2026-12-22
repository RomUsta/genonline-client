import test from 'node:test';
import assert from 'node:assert';
import worker from './worker.js';

const FILES = {
	'pr/12/build.txt': 'pr/12/7-1',
	'pr/12/7-1/index.html': 'page',
	'latest/build.txt': 'v2026.12.4/8-1',
	'v2026.12.4/8-1/genonline_zerohour.js': 'script',
};

const env = {
	PREVIEWS: {
		get: async (key) => key in FILES ? { body: FILES[key], size: FILES[key].length, httpEtag: '"x"', text: async () => FILES[key] } : null,
	},
};

const get = (path) => worker.fetch(new Request('https://previews.test' + path), env);

test('a preview address redirects to its current build and keeps the query', async () => {
	const response = await get('/pr/12/?replay=a.rep');
	assert.strictEqual(response.status, 302);
	assert.strictEqual(response.headers.get('Location'), 'https://previews.test/pr/12/7-1/?replay=a.rep');
	assert.strictEqual(response.headers.get('Cache-Control'), 'no-store');
});

test('latest redirects to the build of the release', async () => {
	assert.strictEqual((await get('/latest/')).headers.get('Location'), 'https://previews.test/v2026.12.4/8-1/');
});

test('a build folder serves its page and files', async () => {
	assert.strictEqual(await (await get('/pr/12/7-1/')).text(), 'page');
	const script = await get('/v2026.12.4/8-1/genonline_zerohour.js');
	assert.strictEqual(script.headers.get('Cache-Control'), 'public, max-age=31536000, immutable');
});

test('a preview without a finished upload answers 404', async () => {
	assert.strictEqual((await get('/pr/13/')).status, 404);
});
