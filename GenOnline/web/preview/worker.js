// publish.sh uploads each build to its own folder, and build.txt in pr/<number>/, <tag>/ and latest/ names the current one.

// The game needs shared memory, which a browser allows only on a page served with these cross-origin headers.
const ISOLATION = {
	'Cross-Origin-Opener-Policy': 'same-origin',
	'Cross-Origin-Embedder-Policy': 'require-corp',
	'Cross-Origin-Resource-Policy': 'same-origin',
	'X-Content-Type-Options': 'nosniff',
};

const TYPES = {
	html: 'text/html; charset=utf-8',
	js: 'text/javascript; charset=utf-8',
	wasm: 'application/wasm',
	json: 'application/json',
	txt: 'text/plain; charset=utf-8',
	gpk: 'application/octet-stream',
	rep: 'application/octet-stream',
};

// serve.py relays the same replay storage, which sends no cross-origin headers of its own.
const REPLAY_HOSTS = new Set(['genonline-matchdata-live.s3.de.io.cloud.ovh.net']);

// The files of a release never change once uploaded, so a browser can keep them.
const RELEASE = /^v\d{4}\.\d+\.\d+(-[0-9A-Za-z.-]+)?\//;

function answer(status, text) {
	return new Response(text, { status, headers: { ...ISOLATION, 'Content-Type': 'text/plain; charset=utf-8' } });
}

async function relayReplay(address) {
	let source;
	try {
		source = new URL(address);
	} catch {
		return answer(400, 'The replay address is not a valid address.');
	}
	if (source.protocol !== 'https:' || !REPLAY_HOSTS.has(source.hostname) || source.port !== '') {
		return answer(403, 'Replays are relayed only from the Generals Online match data storage.');
	}
	const response = await fetch(source, { redirect: 'manual' });
	if (!response.ok) {
		return answer(response.status === 404 ? 404 : 502, 'The match data storage answered ' + response.status + '.');
	}
	return new Response(response.body, {
		headers: { ...ISOLATION, 'Content-Type': 'application/octet-stream', 'Cache-Control': 'public, max-age=3600' },
	});
}

export default {
	async fetch(request, env) {
		if (request.method !== 'GET' && request.method !== 'HEAD') {
			return answer(405, 'Only GET and HEAD are served.');
		}
		const url = new URL(request.url);
		let key = decodeURIComponent(url.pathname).replace(/^\/+/, '');
		if (key === '' || key.split('/').some((part) => part === '..' || part === '.')) {
			return answer(404, 'Open a preview at pr/<number>/, a release tag or latest/.');
		}
		// The page asks for replay?url= next to itself, as it does from serve.py.
		if (key.endsWith('/replay') || key === 'replay') {
			return relayReplay(url.searchParams.get('url') || '');
		}
		// A folder address without its slash would load the page scripts from the folder above.
		const last = key.split('/').pop();
		if ((!last.includes('.') || RELEASE.test(last + '/')) && !url.pathname.endsWith('/')) {
			return Response.redirect(url.origin + url.pathname + '/' + url.search, 301);
		}
		if (key.endsWith('/')) {
			const build = await env.PREVIEWS.get(key + 'build.txt');
			if (build !== null) {
				const location = url.origin + '/' + (await build.text()) + '/' + url.search;
				return new Response(null, { status: 302, headers: { Location: location, 'Cache-Control': 'no-store' } });
			}
			key += 'index.html';
		}
		const object = await env.PREVIEWS.get(key);
		if (object === null) {
			return answer(404, 'No preview file at ' + key + '.');
		}
		const extension = key.split('.').pop().toLowerCase();
		const headers = {
			...ISOLATION,
			'Content-Type': TYPES[extension] || 'application/octet-stream',
			'Cache-Control': RELEASE.test(key) ? 'public, max-age=31536000, immutable' : 'no-cache',
			ETag: object.httpEtag,
			'Content-Length': String(object.size),
		};
		if (request.headers.get('If-None-Match') === object.httpEtag) {
			return new Response(null, { status: 304, headers });
		}
		return new Response(request.method === 'HEAD' ? null : object.body, { headers });
	},
};
