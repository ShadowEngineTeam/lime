#include <stdio.h>

extern "C" const char *hxRunLibrary ();
extern "C" void hxcpp_set_top_of_stack ();

static void runLibrary () {

	hxcpp_set_top_of_stack ();

	const char *err = hxRunLibrary ();

	if (err) {

		printf ("Error: %s\n", err);

	}

}

#ifdef LIME_WASMFS

#include <emscripten.h>
#include <emscripten/threading.h>
#include <emscripten/wasmfs.h>
#include <pthread.h>
#include <stdlib.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

// The kept folders are in the browser's private storage (OPFS), mounted at /persist,
// and each kept folder is a link into it. Files there are read from disk when they are used, not kept in memory.
static const char *PERSIST_ROOT = "/persist";

struct Storage {

	char *paths;
	bool opfs;
	bool idb;

};

static void makeDirectories (const std::string &path) {

	for (size_t i = 1; i <= path.size (); i++) {

		if (i == path.size () || path[i] == '/') {

			mkdir (path.substr (0, i).c_str (), 0777);

		}

	}

}

static void *mountStorage (void *data) {

	Storage *storage = (Storage *)data;
	bool mounted = storage->opfs && wasmfs_create_directory (PERSIST_ROOT, 0777, wasmfs_create_opfs_backend ()) == 0;

	// Without OPFS the page keeps the folders in IndexedDB, and puts them back before main runs
	if (!mounted && !storage->idb) {

		printf ("Saved files are not kept between visits: this browser has no private file storage.\n");

	}

	std::string paths = storage->paths;
	size_t start = 0;

	while (start < paths.size ()) {

		size_t end = paths.find ('\n', start);
		if (end == paths.npos) end = paths.size ();
		std::string path = paths.substr (start, end - start);
		start = end + 1;

		if (path.empty () || path[0] != '/') continue;

		if (mounted) {

			std::string target = PERSIST_ROOT + path;
			makeDirectories (target);

			size_t parent = path.find_last_of ('/');
			if (parent > 0) makeDirectories (path.substr (0, parent));

			rmdir (path.c_str ());
			if (symlink (target.c_str (), path.c_str ()) != 0) makeDirectories (path);

		} else {

			makeDirectories (path);

		}

	}

	free (storage->paths);
	delete storage;

	emscripten_async_run_in_main_runtime_thread (EM_FUNC_SIG_V, (void *)runLibrary);
	return NULL;

}

int main (int argc, char *argv[]) {

	// The page lists the folders to keep, and checks OPFS can be used, before main runs
	Storage *storage = new Storage ();
	storage->paths = (char *)EM_ASM_PTR ({ return stringToNewUTF8 ((Module["limePersistPaths"] || []).join ("\n")); });
	storage->opfs = EM_ASM_INT ({ return Module["limeOPFS"] ? 1 : 0; });
	storage->idb = EM_ASM_INT ({ return Module["limeIDB"] ? 1 : 0; });

	// The OPFS backend can only be made off the main thread, which has to get back to the browser for it to start
	pthread_t thread;

	if (pthread_create (&thread, NULL, mountStorage, storage) != 0) {

		free (storage->paths);
		delete storage;
		runLibrary ();
		return 0;

	}

	pthread_detach (thread);
	return 0;

}

#else

int main (int argc, char *argv[]) {

	runLibrary ();
	return 0;

}

#endif
