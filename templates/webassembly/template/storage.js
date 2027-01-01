// Used by index.html, and by pages next to it that need the same files. Has to be called before the program is loaded.
function limeStorage (Module, paths)
{
	// SDL's save folder and the folders in -D lime-web-persist (comma separated) are the paths kept between visits.
	// With threads they are in the browser's private storage (OPFS), read from disk as they are used, where the browser
	// can open a file's sync access handle more than once. Where it cannot (Firefox, Safari) they are in IndexedDB,
	// read into memory before main runs, and the changes are written back every few seconds and when the page is left.
	// Without threads they are in IndexedDB too, read into memory before main runs, and every change is written back on its own.
	Module.preRun = [function ()
	{
		Module.limePersistPaths = paths;

		if (navigator.storage && navigator.storage.persist) navigator.storage.persist ();

		if (Module.IDBFS)
		{
			var FS = Module.FS, IDBFS = Module.IDBFS;
			Module.limeStorageMode = "IndexedDB";
			Module.limeStorageReason = "Emscripten IDBFS is available";
			console.info ("Storage mode: " + Module.limeStorageMode + " (" + Module.limeStorageReason + ")");

			paths.forEach (function (path)
			{
				FS.mkdirTree (path);
				FS.mount (IDBFS, { autoPersist: true }, path);
			});

			Module.addRunDependency ("lime-persist");
			FS.syncfs (true, function (error)
			{
				if (error)
				{
					console.warn ("Could not read saved files", error);
					Module.limeStorageReason += "; saved files could not be read: " + String (error);
				}
				Module.removeRunDependency ("lime-persist");
			});

			return;
		}

		Module.addRunDependency ("lime-persist");
		prepareStorage (paths).then (function (opfs)
		{
			Module.limeOPFS = opfs;
			if (opfs)
			{
				Module.limeStorageMode = "OPFS";
				Module.limeStorageReason = "shared synchronous OPFS access is supported";

				// The files are the same ones, only the other pages have to know of it
				Module.limeSaveFiles = function (changed) { if (channel && changed) channel.postMessage ({ writes: changed }); };
				if (channel) channel.onmessage = function (event) { event.data.writes.forEach (function (path) { touch (Module.FS, path); }); };
				return;
			}

			if (!window.indexedDB)
			{
				Module.limeStorageMode = "memory only";
				Module.limeStorageReason = Module.limeStorageReason || "IndexedDB is unavailable";
				return;
			}

			return readFiles (paths).then (function (files)
			{
				Module.limeSavedFiles = files;
				Module.limeIDB = true;
				Module.limeStorageMode = "IndexedDB";
				Module.limeStorageReason = "shared synchronous OPFS access is unavailable" + (Module.limeStorageReason ? ": " + Module.limeStorageReason : "");
			});
		}).catch (function (error)
		{
			console.warn ("Could not read saved files", error);
			Module.limeStorageMode = "memory only";
			Module.limeStorageReason = "saved files could not be loaded: " + String (error);
		}).then (function ()
		{
			Module.limeStorageMode = Module.limeStorageMode || "memory only";
			Module.limeStorageReason = Module.limeStorageReason || "storage initialization did not complete";
			console.info ("Storage mode: " + Module.limeStorageMode + " (" + Module.limeStorageReason + ")");
			Module.removeRunDependency ("lime-persist");
		});
	}];

	// The files are put back before main runs, and kept in IndexedDB from then on
	(function ()
	{
		var onRuntimeInitialized = Module.onRuntimeInitialized;

		Module.onRuntimeInitialized = function ()
		{
			if (typeof onRuntimeInitialized === "function") onRuntimeInitialized.apply (this, arguments);
			if (Module.limeIDB) keepFiles (Module.FS, Module.limeSavedFiles, Module.limePersistPaths);
			Module.limeSavedFiles = null;
		};
	}) ();

	// IndexedDB keeps one database per kept folder, with a FILE_DATA store holding a record for each file and folder
	// under its path. It is the format emscripten's IDBFS used, so the files earlier builds kept are read back as they are.
	var DB_VERSION = 21, STORE = "FILE_DATA";
	var databases = {};
	// Other pages of this site can have the same folders open, such as an editor next to the game. They tell each other what they changed.
	var channel = window.BroadcastChannel ? new BroadcastChannel ("lime-files") : null, missed = [];
	if (channel) channel.onmessage = function (event) { missed.push (event.data); };

	function openDatabase (name)
	{
		return new Promise (function (resolve, reject)
		{
			function open (version)
			{
				var opening = version ? indexedDB.open (name, version) : indexedDB.open (name);

				opening.onupgradeneeded = function ()
				{
					var database = opening.result;
					var store = database.objectStoreNames.contains (STORE) ? opening.transaction.objectStore (STORE) : database.createObjectStore (STORE);
					if (!store.indexNames.contains ("timestamp")) store.createIndex ("timestamp", "timestamp", { unique: false });
				};

				opening.onsuccess = function () { resolve (opening.result); };
				opening.onblocked = function () { console.warn ("Saved files are waiting for another tab of this page to let go of them"); };

				opening.onerror = function (event)
				{
					// A database a newer version made is used as it is
					if (version && opening.error && opening.error.name === "VersionError")
					{
						event.preventDefault ();
						open (0);
						return;
					}

					reject (opening.error);
				};
			}

			open (DB_VERSION);
		});
	}

	// WasmFS keeps the old time of a file that another page changed, and programs look at it to notice that.
	// It has no room for a time after January 1970, so this is only a different one.
	function touch (FS, path)
	{
		var time = Date.now () % 2147483648;
		try { FS.utime (path, time, time); } catch (error) {}
	}

	// Every file and folder kept under the folders, as { path, entry }
	function readFiles (paths)
	{
		var files = [];

		return Promise.all (paths.map (function (root)
		{
			return openDatabase (root).then (function (database)
			{
				databases[root] = database;

				return new Promise (function (resolve, reject)
				{
					var cursor = database.transaction (STORE).objectStore (STORE).openCursor ();

					cursor.onsuccess = function ()
					{
						var item = cursor.result;

						if (!item)
						{
							resolve ();
							return;
						}

						files.push ({ path: String (item.key), entry: item.value });
						item.continue ();
					};

					cursor.onerror = function () { reject (cursor.error); };
				});
			});
		})).then (function () { return files; });
	}

	// Puts the files back into the folders, then writes what changes in them back to IndexedDB.
	// WasmFS has no way to tell a file was written, so the folders are looked at every few seconds, and when the page is left.
	function keepFiles (FS, files, paths)
	{
		var S_IFMT = 61440, S_IFDIR = 16384, S_IFREG = 32768;
		var known = {}; // path -> null for a folder, { mtime, size, hash } for a file, as last written to IndexedDB
		var lastScan = Date.now (), saving = false, warned = false;

		function hash (bytes)
		{
			var value = 2166136261;
			for (var i = 0; i < bytes.length; i++) value = Math.imul (value ^ bytes[i], 16777619);
			return value >>> 0;
		}

		function restore (file, isNew)
		{
			var path = file.path, entry = file.entry;
			file.entry = null;
			if (!entry) return;

			try
			{
				if (!entry.contents)
				{
					FS.mkdirTree (path);
					known[path] = null;
					return;
				}

				var data = entry.contents instanceof Uint8Array ? entry.contents : new Uint8Array (entry.contents);
				var time = entry.timestamp ? new Date (entry.timestamp).getTime () : Date.now ();

				FS.mkdirTree (path.substring (0, path.lastIndexOf ("/")) || "/");
				// WasmFS adds to a file that is already there, and keeps its old time
				if (isNew) try { FS.unlink (path); } catch (error) {}
				FS.writeFile (path, data);

				// Back to the time it was kept at, so it is not looked at again as a change
				if (!isNew) try { FS.utime (path, time, time); } catch (error) {}

				var stat = FS.lstat (path);
				known[path] = { mtime: stat.mtime, size: stat.size, hash: hash (data) };
			}
			catch (error)
			{
				console.warn ("Could not restore " + path, error);
			}
		}

		files.forEach (function (file) { restore (file); });

		function remove (path)
		{
			var folder = known[path] === null;
			delete known[path];
			try { folder ? FS.rmdir (path) : FS.unlink (path); } catch (error) {}
		}

		// What another page of this site kept. Folders come after what is in them
		function follow (change)
		{
			change.removals.sort ().reverse ().forEach (remove);

			var store = databases[change.root].transaction (STORE).objectStore (STORE);
			change.writes.forEach (function (path)
			{
				var reading = store.get (path);
				reading.onsuccess = function () { restore ({ path: path, entry: reading.result }, true); };
			});
		}

		if (channel)
		{
			missed.forEach (follow);
			channel.onmessage = function (event) { if (databases[event.data.root]) follow (event.data); };
		}

		function rootOf (path)
		{
			for (var i = 0; i < paths.length; i++)
				if (path === paths[i] || path.indexOf (paths[i] + "/") === 0) return paths[i];
			return null;
		}

		// Looks through the folders for what is not in IndexedDB yet or is not there any more
		function scan ()
		{
			var seen = {}, changes = [], walked = {};
			// A file written in the same second as the last look has the same time and, if it is the same size, shows no change
			var recent = Math.floor (lastScan / 1000) - 1;

			function walk (directory)
			{
				var names = FS.readdir (directory);

				for (var i = 0; i < names.length; i++)
				{
					if (names[i] === "." || names[i] === "..") continue;

					var path = directory + "/" + names[i], stat;

					try { stat = FS.lstat (path); } catch (error) { continue; }

					var type = stat.mode & S_IFMT, old = known[path];

					if (type === S_IFDIR)
					{
						seen[path] = true;
						if (old !== null) changes.push ({ path: path, stat: stat, folder: true });
						walk (path);
					}
					else if (type === S_IFREG)
					{
						seen[path] = true;

						if (!old || old.mtime !== stat.mtime || old.size !== stat.size) changes.push ({ path: path, stat: stat });
						else if (stat.mtime >= recent) changes.push ({ path: path, stat: stat, same: old.hash });
					}
				}
			}

			paths.forEach (function (root)
			{
				try
				{
					FS.lstat (root);
					seen[root] = true;
					walk (root);
					walked[root] = true;
				}
				catch (error) {}
			});

			var writes = [], removals = [];

			changes.forEach (function (change)
			{
				var record = { timestamp: new Date (change.stat.mtime * 1000), mode: change.stat.mode };
				var bytes = null, value = null;

				if (!change.folder)
				{
					try { bytes = FS.readFile (change.path); } catch (error) { return; }

					value = hash (bytes);
					if (value === change.same) return;
					record.contents = bytes;
				}

				writes.push ({ path: change.path, record: record, known: change.folder ? null : { mtime: change.stat.mtime, size: change.stat.size, hash: value } });
			});

			for (var path in known)
				if (!seen[path] && walked[rootOf (path)]) removals.push (path);

			return { writes: writes, removals: removals };
		}

		function save ()
		{
			if (saving) return;

			var started = Date.now (), work;

			try { work = scan (); }
			catch (error)
			{
				if (!warned) console.warn ("Could not look for changed files", error);
				warned = true;
				return;
			}

			lastScan = started;
			if (work.writes.length == 0 && work.removals.length == 0) return;

			saving = true;

			var byRoot = {};
			work.writes.forEach (function (item) { var root = rootOf (item.path); if (root) (byRoot[root] = byRoot[root] || { writes: [], removals: [] }).writes.push (item); });
			work.removals.forEach (function (path) { var root = rootOf (path); if (root) (byRoot[root] = byRoot[root] || { writes: [], removals: [] }).removals.push (path); });

			Promise.all (Object.keys (byRoot).map (function (root)
			{
				return new Promise (function (resolve, reject)
				{
					var group = byRoot[root], transaction = databases[root].transaction (STORE, "readwrite"), store = transaction.objectStore (STORE);

					group.writes.forEach (function (item)
					{
						store.put (item.record, item.path);
						item.record = null;
					});
					group.removals.forEach (function (path) { store.delete (path); });

					transaction.oncomplete = function ()
					{
						// Only what is in IndexedDB is taken as kept, so a failed write is tried again
						group.writes.forEach (function (item) { known[item.path] = item.known; });
						group.removals.forEach (function (path) { delete known[path]; });
						if (channel) channel.postMessage ({ root: root, writes: group.writes.map (function (item) { return item.path; }), removals: group.removals });
						resolve ();
					};

					transaction.onerror = transaction.onabort = function () { reject (transaction.error); };
				});
			})).catch (function (error)
			{
				if (!warned) console.warn ("Could not keep saved files", error);
				warned = true;
			}).then (function ()
			{
				saving = false;
			});
		}

		setInterval (save, 4000);
		window.addEventListener ("pagehide", save);
		document.addEventListener ("visibilitychange", function () { if (document.visibilityState === "hidden") save (); });

		// For the game to keep what it has just written, such as a mod it has installed, without waiting.
		// With a list of files that other pages should notice, where they can not do that on their own.
		Module.limeSaveFiles = save;
	}

	// Checks OPFS can be used, and moves the files earlier builds kept in IndexedDB into it, a file at a time.
	// It runs in a worker, as only workers can write OPFS files without a copy of them in memory.
	function prepareStorage (paths)
	{
		var source = "(" + function ()
		{
			function request (value)
			{
				return new Promise (function (resolve, reject)
				{
					value.onsuccess = function () { resolve (value.result); };
					value.onerror = function () { reject (value.error); };
				});
			}

			async function directory (root, parts)
			{
				for (var i = 0; i < parts.length; i++) root = await root.getDirectoryHandle (parts[i], { create: true });
				return root;
			}

			async function move (root, name)
			{
				if (indexedDB.databases && !(await indexedDB.databases ()).some (function (database) { return database.name === name; })) return;

				var created = false;
				var opening = indexedDB.open (name);
				opening.onupgradeneeded = function () { created = true; };
				var database = await request (opening);

				if (!created && database.objectStoreNames.contains ("FILE_DATA"))
				{
					var keys = await request (database.transaction ("FILE_DATA").objectStore ("FILE_DATA").getAllKeys ());

					for (var i = 0; i < keys.length; i++)
					{
						var entry = await request (database.transaction ("FILE_DATA").objectStore ("FILE_DATA").get (keys[i]));
						var parts = String (keys[i]).split ("/").filter (Boolean);
						if (!entry || parts.length == 0) continue;

						if (!entry.contents)
						{
							await directory (root, parts);
							continue;
						}

						var folder = await directory (root, parts.slice (0, -1));
						var file = await folder.getFileHandle (parts[parts.length - 1], { create: true });
						var access = await file.createSyncAccessHandle ();
						access.truncate (0);
						access.write (entry.contents, { at: 0 });
						access.flush ();
						access.close ();
					}
				}

				database.close ();
				await request (indexedDB.deleteDatabase (name));
			}

			async function openSavedFiles (name)
			{
				var opening = indexedDB.open (name, 21);
				opening.onupgradeneeded = function ()
				{
					var database = opening.result;
					var store = database.objectStoreNames.contains ("FILE_DATA") ? opening.transaction.objectStore ("FILE_DATA") : database.createObjectStore ("FILE_DATA");
					if (!store.indexNames.contains ("timestamp")) store.createIndex ("timestamp", "timestamp", { unique: false });
				};

				try { return await request (opening); }
				catch (error)
				{
					if (!opening.error || opening.error.name !== "VersionError") throw error;
					return request (indexedDB.open (name));
				}
			}

			async function saveRecoveredRecord (database, path, record, rootPath)
			{
				await new Promise (function (resolve, reject)
				{
					var transaction = database.transaction ("FILE_DATA", "readwrite");
					var store = transaction.objectStore ("FILE_DATA");
					var rootRecord = store.get (rootPath);
					rootRecord.onsuccess = function ()
					{
						// Another tab may have already finished migrating this directory.
						if (rootRecord.result && rootRecord.result.limeOpfsRecovered) return;
						if (path === rootPath)
						{
							store.put (record, path);
							return;
						}

						var existing = store.get (path);
						existing.onsuccess = function ()
						{
							// The browser may already have a more recent save from an earlier session.
							if (!existing.result || (record.contents && existing.result.timestamp < record.timestamp))
								store.put (record, path);
						};
					};
					transaction.oncomplete = resolve;
					transaction.onerror = transaction.onabort = function () { reject (transaction.error); };
				});
			}

			async function recoverDirectory (directory, path, database, rootPath)
			{
				for await (var entry of directory.entries ())
				{
					var name = entry[0], handle = entry[1], entryPath = path + "/" + name;

					if (handle.kind === "directory")
					{
						await saveRecoveredRecord (database, entryPath, { timestamp: new Date (), mode: 16877 }, rootPath);
						await recoverDirectory (handle, entryPath, database, rootPath);
					}
					else
					{
						var file = await handle.getFile ();
						await saveRecoveredRecord (database, entryPath, { contents: new Uint8Array (await file.arrayBuffer ()), timestamp: new Date (file.lastModified), mode: 33188 }, rootPath);
					}
				}
			}

			async function recoverOpfs (root, paths)
			{
				if (!root) return false;
				var recovered = false;
				for (var i = 0; i < paths.length; i++)
				{
					var parts = String (paths[i]).split ("/").filter (Boolean), directoryHandle = root;
					if (parts.length === 0) continue;

					try
					{
						for (var j = 0; j < parts.length; j++) directoryHandle = await directoryHandle.getDirectoryHandle (parts[j]);
					}
					catch (error)
					{
						if (error && error.name === "NotFoundError") continue;
						throw error;
					}

					var database = await openSavedFiles (paths[i]);
					try
					{
						var existing = await request (database.transaction ("FILE_DATA").objectStore ("FILE_DATA").get (paths[i]));
						if (existing && existing.limeOpfsRecovered) continue;

						await recoverDirectory (directoryHandle, paths[i], database, paths[i]);
						await saveRecoveredRecord (database, paths[i], { timestamp: new Date (), mode: 16877, limeOpfsRecovered: true }, paths[i]);
						recovered = true;
					}
					finally { database.close (); }
				}
				return recovered;
			}

			onmessage = async function (event)
			{
				var root;

				try
				{
					root = await navigator.storage.getDirectory ();
					if (typeof FileSystemSyncAccessHandle === "undefined") throw new Error ("No OPFS sync access");

					// WasmFS keeps a sync access handle open per file. Without the "readwrite-unsafe" mode (Firefox, Safari) a file
					// has one handle at a time, and the main thread then waits on the OPFS worker for good when one is still held.
					var shared = false;
					var probe = await root.getFileHandle (".lime-probe", { create: true });

					try { (await probe.createSyncAccessHandle ({ get mode () { shared = true; return "readwrite-unsafe"; } })).close (); }
					catch (error) { shared = false; }
					try { await root.removeEntry (".lime-probe"); } catch (error) {}

					if (!shared) throw new Error ("No shared OPFS sync access");
				}
				catch (error)
				{
					var reason = String (error);
					var recovered = false;
					try
					{
						recovered = await recoverOpfs (root, event.data);
						if (recovered) reason += "; existing OPFS files were recovered into IndexedDB";
					}
					catch (recoveryError) { reason += "; OPFS recovery failed: " + String (recoveryError); }
					postMessage ({ opfs: false, error: reason, recovered: recovered });
					return;
				}

				for (var i = 0; i < event.data.length; i++)
				{
					try
					{
						await move (root, event.data[i]);
					}
					catch (error)
					{
						postMessage ({ warning: "Could not move the saved files in " + event.data[i] + ": " + error });
					}
				}

				postMessage ({ opfs: true });
			};
		} + ") ();";

		return new Promise (function (resolve)
		{
			var worker;

			try
			{
				worker = new Worker (URL.createObjectURL (new Blob ([source], { type: "text/javascript" })));
			}
			catch (error)
			{
				Module.limeStorageReason = "OPFS worker could not start: " + String (error);
				console.warn ("OPFS can not be used", error);
				resolve (false);
				return;
			}

			worker.onmessage = function (event)
			{
				if (event.data.warning)
				{
					console.warn (event.data.warning);
					return;
				}

				if (event.data.error)
				{
					Module.limeStorageReason = event.data.error;
					if (event.data.recovered) console.info ("Recovered saved files from OPFS into IndexedDB");
				}
				worker.terminate ();
				resolve (event.data.opfs);
			};

			worker.onerror = function (event)
			{
				Module.limeStorageReason = "OPFS worker failed: " + event.message;
				console.warn ("OPFS can not be used", event.message);
				worker.terminate ();
				resolve (false);
			};

			worker.postMessage (paths);
		});
	}
}
