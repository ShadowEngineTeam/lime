self.addEventListener ("install", function () { self.skipWaiting (); });
self.addEventListener ("message", function () {}); // The page keeps this alive with these
self.addEventListener ("activate", function (event) { event.waitUntil (self.clients.claim ()); });

// Downloaded files are kept here between visits. They are checked with the server each time (If-None-Match),
// which answers 304 without sending the file again unless it changed, and they are used as they are when offline.
var CACHE = "lime-files";

function isolate (response)
{
	if (response.status === 0) return response;

	var headers = new Headers (response.headers);
	headers.set ("Cross-Origin-Embedder-Policy", "require-corp");
	headers.set ("Cross-Origin-Opener-Policy", "same-origin");
	headers.set ("Cross-Origin-Resource-Policy", "cross-origin");

	return new Response (response.body, { status: response.status, statusText: response.statusText, headers: headers });
}

// Same-origin files other than the page, this worker, range requests, and explicit network retries.
function keeps (request)
{
	if (request.method !== "GET" || request.mode === "navigate" || request.cache === "reload" || request.headers.has ("Range")) return false;

	var url = new URL (request.url);
	return url.origin === self.location.origin && url.pathname !== new URL (self.location.href).pathname;
}

function fromCache (request)
{
	// Lime adds a version to some paths, so files are kept under the path without it
	var url = new URL (request.url);
	url.search = "";
	var key = url.href;

	return caches.open (CACHE).then (function (cache)
	{
		return cache.match (key).then (function (kept)
		{
			var headers = new Headers (request.headers);
			var tag = kept && kept.headers.get ("ETag");
			var modified = kept && kept.headers.get ("Last-Modified");

			if (tag) headers.set ("If-None-Match", tag);
			else if (modified) headers.set ("If-Modified-Since", modified);

			return fetch (request.url, { headers: headers, cache: "no-store", credentials: request.credentials }).then (function (response)
			{
				if (response.status === 304 && kept) return kept;
				if (!response.ok) return isolate (response);

				var isolated = isolate (response);
				cache.put (key, isolated.clone ()).catch (function (error) { console.warn (error); });
				return isolated;
			}, function (error)
			{
				if (kept) return kept;
				throw error;
			});
		});
	});
}

self.addEventListener ("fetch", function (event)
{
	if (event.request.cache === "only-if-cached" && event.request.mode !== "same-origin") return;

	event.respondWith (keeps (event.request) ? fromCache (event.request) : fetch (event.request).then (isolate));
});
