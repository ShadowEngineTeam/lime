#include "SDL_internal.h"
#include "../SDL_dialog.h"

#include <emscripten/emscripten.h>

EMSCRIPTEN_KEEPALIVE void SDL_Emscripten_OnFileDialogComplete(SDL_DialogFileCallback callback, void *userdata, const char *const *filelist, int filter)
{
    callback(userdata, filelist, filter);
}

EMSCRIPTEN_KEEPALIVE void SDL_Emscripten_OnFileDialogCancel(SDL_DialogFileCallback callback, void *userdata, int filter)
{
    const char *const filelist[] = { NULL };
    callback(userdata, filelist, filter);
}

EMSCRIPTEN_KEEPALIVE void SDL_Emscripten_OnFileDialogError(SDL_DialogFileCallback callback, void *userdata, int filter)
{
    callback(userdata, NULL, filter);
}

void SDL_SYS_ShowFileDialogWithProperties(SDL_FileDialogType type, SDL_DialogFileCallback callback, void *userdata, SDL_PropertiesID props)
{
    SDL_DialogFileFilter *filters = SDL_GetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, NULL);
    int nfilters = (int)SDL_GetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, 0);
    bool allow_many = SDL_GetBooleanProperty(props, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, false);
    const char *default_location = SDL_GetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, NULL);

    /* *INDENT-OFF* */ // clang-format off
    MAIN_THREAD_EM_ASM({
        var SDL3 = Module['SDL3'];
        var callback = $0;
        var userdata = $1;
        var c_filters = $2;
        var nfilters = $3;
        var allow_many = $4;
        var is_save = $5;
        var default_location = $6 ? UTF8ToString($6) : "";
        var is_folder = $7;

        if (is_save) {
            if (SDL3.dialogSaving) {
                _SDL_Emscripten_OnFileDialogCancel(callback, userdata, -1);
                return;
            }
            SDL3.dialogSaving = true;

            function fileName(path, fallback) {
                var parts = path.split(/[\\/]/);
                var name = parts[parts.length - 1];
                return name && name !== "." && name !== ".." ? name : fallback;
            }

            var suggestedName = fileName(default_location, "download");
            var pickerOptions = {suggestedName: suggestedName};
            var types = [];
            for (var i = 0; i < nfilters && c_filters; ++i) {
                var filter = (c_filters >> 2) + i * 2;
                var c_name = HEAPU32[filter];
                var c_pattern = HEAPU32[filter + 1];
                if (!c_pattern) continue;
                var extensions = UTF8ToString(c_pattern).split(";")
                    .filter(function(ext) { return /^[A-Za-z0-9]{1,15}$/.test(ext); })
                    .map(function(ext) { return "." + ext; });
                if (extensions.length) {
                    types.push({description: c_name ? UTF8ToString(c_name) : "", accept: {"application/octet-stream": extensions}});
                }
            }
            if (types.length) pickerOptions.types = types;
            var finished = false;
            var panel = null;
            var usePicker = typeof window.showSaveFilePicker === "function";

            function closeDialog() {
                if (panel) panel.remove();
                SDL3.dialogSaving = false;
            }

            function cancelDialog() {
                finished = true;
                closeDialog();
                _SDL_Emscripten_OnFileDialogCancel(callback, userdata, -1);
            }

            function collectFile(name) {
                var dir = "/tmp/filedialog-save-" + (SDL3.dialog_count = (SDL3.dialog_count || 0) + 1);
                var path = dir + "/" + name;
                var c_path = 0;
                var c_files = 0;
                FS.mkdir(dir);
                try {
                    c_path = stringToNewUTF8(path);
                    c_files = _malloc(8);
                    if (!c_path || !c_files) throw new Error("Could not allocate save dialog paths");
                    HEAPU32[c_files >> 2] = c_path;
                    HEAPU32[(c_files >> 2) + 1] = 0;
                    finished = true;
                    // The callback runs on this main thread and writes the file before it returns.
                    _SDL_Emscripten_OnFileDialogComplete(callback, userdata, c_files, -1);
                    return new Blob([FS.readFile(path)], {type: "application/octet-stream"});
                } finally {
                    if (c_path) _Emscripten_force_free(c_path);
                    if (c_files) _Emscripten_force_free(c_files);
                    try { FS.unlink(path); } catch (error) {}
                    FS.rmdir(dir);
                }
            }

            async function saveFile() {
                if (panel) panel.remove();
                var handle = null;
                if (usePicker) {
                    try {
                        handle = await window.showSaveFilePicker(pickerOptions);
                    } catch (error) {
                        if (error.name === "AbortError") {
                            cancelDialog();
                        } else {
                            usePicker = false;
                            showSaveButton();
                        }
                        return;
                    }
                }
                try {
                    if (handle) {
                        var writer = await handle.createWritable();
                        try {
                            await writer.write(collectFile(fileName(handle.name, suggestedName)));
                            await writer.close();
                        } catch (error) {
                            await writer.abort().catch(function() {});
                            throw error;
                        }
                    } else {
                        var url = URL.createObjectURL(collectFile(suggestedName));
                        var link = document.createElement("a");
                        link.href = url;
                        link.download = suggestedName;
                        document.body.appendChild(link);
                        link.click();
                        link.remove();
                        setTimeout(function() { URL.revokeObjectURL(url); }, 1000);
                    }
                } catch (error) {
                    console.error("Could not save file:", error);
                    if (!finished) _SDL_Emscripten_OnFileDialogError(callback, userdata, -1);
                } finally {
                    closeDialog();
                }
            }

            function showSaveButton() {
                panel = document.createElement("div");
                panel.style.cssText = "position:fixed; inset:auto 8px 8px auto; margin:0; z-index:10000; display:flex; gap:8px; padding:8px; background:#181820; color:white; border:1px solid #888; border-radius:6px";
                var save = document.createElement("button");
                save.type = "button";
                save.textContent = usePicker ? "Save As…" : "Download";
                save.onclick = saveFile;
                var cancel = document.createElement("button");
                cancel.type = "button";
                cancel.textContent = "Cancel";
                cancel.onclick = cancelDialog;
                panel.append(save, cancel);
                document.body.appendChild(panel);
                if (panel.showPopover) {
                    panel.popover = "manual";
                    panel.showPopover();
                }
            }

            if (!navigator.userActivation || navigator.userActivation.isActive) saveFile();
            else showSaveButton();
            return;
        }

        var filter = "";
        if (nfilters > 0 && c_filters !== 0) {
            for (var i = 0; i < nfilters; ++i) {
                var filter_ptr = c_filters + i * 8;
                var c_name = HEAP32[filter_ptr >> 2];
                var c_pattern = HEAP32[(filter_ptr + 4) >> 2];
                var name = c_name ? UTF8ToString(c_name) : "";
                var pattern = c_pattern ? UTF8ToString(c_pattern) : "";
                if (!pattern) {
                    continue;
                }

                if (pattern == "*") {
                    // Allow any file
                    filter = "";
                    break;
                }

                var extensions = pattern.split(';');
                for (var j = 0; j < extensions.length; ++j) {
                    if (filter != "") {
                        filter += ", ";
                    }
                    filter += "." + extensions[j];
                }
            }
        }

        var input = document.createElement("input");
        input.type = "file";
        input.multiple = !!allow_many;
        if (is_folder) input.webkitdirectory = true;
        else input.accept = filter;

        input.oncancel = function() {
            input.oncancel = null;
            input.onchange = null;
            _SDL_Emscripten_OnFileDialogCancel(callback, userdata, -1);
        };
        input.onchange = function() {
            input.oncancel = null;
            input.onchange = null;

            var files = Array.from(input.files);
            if (files.length == 0) {
                _SDL_Emscripten_OnFileDialogCancel(callback, userdata, -1);
                return;
            }

            if (is_folder) {
                (async function() {
                    const base = "/tmp/filedialog";
                    const dir = base + "/" + (SDL3.dialog_count || 0);
                    SDL3.dialog_count = (SDL3.dialog_count || 0) + 1;
                    const directories = new Set();
                    const written = [];
                    const roots = new Set();
                    let paths = 0;
                    const names = [];
                    function makeDir(path) {
                        if (!directories.has(path)) {
                            FS.mkdir(path);
                            directories.add(path);
                        }
                    }
                    try {
                        try { FS.mkdir(base); } catch (error) {
                            if (!FS.isDir(FS.stat(base).mode)) throw error;
                        }
                        makeDir(dir);
                        for (const file of files) {
                            const parts = file.webkitRelativePath.split("/");
                            if (parts.length < 2 || parts.some(part => !part || part === "." || part === ".." || /[\\:]/.test(part))) {
                                throw new Error("Invalid imported directory path");
                            }
                            roots.add(dir + "/" + parts[0]);
                            const filename = parts.pop();
                            let parent = dir;
                            for (const part of parts) {
                                parent += "/" + part;
                                makeDir(parent);
                            }
                            const path = parent + "/" + filename;
                            written.push(path);
                            FS.writeFile(path, new Uint8Array(await file.arrayBuffer()));
                        }
                        paths = _malloc((roots.size + 1) * 4);
                        if (!paths) throw new Error("Could not allocate directory paths");
                        for (const root of roots) {
                            const name = stringToNewUTF8(root);
                            if (!name) throw new Error("Could not allocate directory name");
                            HEAPU32[(paths >> 2) + names.length] = name;
                            names.push(name);
                        }
                        HEAPU32[(paths >> 2) + names.length] = 0;
                    } catch (error) {
                        for (const path of written) {
                            try { FS.unlink(path); } catch (ignored) {}
                        }
                        for (const path of Array.from(directories).reverse()) {
                            try { FS.rmdir(path); } catch (ignored) {}
                        }
                        for (const name of names) _Emscripten_force_free(name);
                        if (paths) _Emscripten_force_free(paths);
                        _SDL_Emscripten_OnFileDialogError(callback, userdata, -1);
                        return;
                    }
                    try {
                        _SDL_Emscripten_OnFileDialogComplete(callback, userdata, paths, -1);
                    } finally {
                        for (const name of names) _Emscripten_force_free(name);
                        _Emscripten_force_free(paths);
                    }
                })();
                return;
            }

            var c_fs_filepath_arr = _malloc((files.length + 1) * 4);
            if (!c_fs_filepath_arr) {
                _SDL_Emscripten_OnFileDialogError(callback, userdata, -1);
                return;
            }
            for (var i = 0; i <= files.length; ++i) {
                HEAP32[(c_fs_filepath_arr >> 2) + i] = 0;
            }
            function releaseFilepaths() {
                for (var i = 0; i < files.length; ++i) {
                    var c_fs_filepath = HEAP32[(c_fs_filepath_arr >> 2) + i];
                    if (c_fs_filepath) {
                        _Emscripten_force_free(c_fs_filepath);
                    }
                }
                _Emscripten_force_free(c_fs_filepath_arr);
            }

            var fs_tmpdir = "/tmp/filedialog";
            try { FS.mkdir(fs_tmpdir); } catch (e) {}

            var file_promises = [];
            for (var i = 0; i < files.length; ++i) {
                file_promises.push(files[i].arrayBuffer());
            }

            Promise.all(file_promises).then(function(file_buffers) {
                for (var i = 0; i < file_buffers.length; ++i) {
                    if (!SDL3.dialog_count) {
                        SDL3.dialog_count = 0;
                    }
                    var fs_dialogdir = fs_tmpdir + "/" + SDL3.dialog_count;
                    SDL3.dialog_count += 1;

                    var fs_filepath = fs_dialogdir + "/" + files[i].name;
                    var c_fs_filepath = stringToNewUTF8(fs_filepath);
                    var uint8_array = new Uint8Array(file_buffers[i]);

                    FS.mkdir(fs_dialogdir);
                    var stream = FS.open(fs_filepath, "w");
                    FS.write(stream, uint8_array, 0, uint8_array.length, 0, true);
                    FS.close(stream);
                    HEAP32[(c_fs_filepath_arr >> 2) + i] = c_fs_filepath;
                }
                _SDL_Emscripten_OnFileDialogComplete(callback, userdata, c_fs_filepath_arr, -1);
                releaseFilepaths();
            }).catch(function() {
                _SDL_Emscripten_OnFileDialogError(callback, userdata, -1);
                releaseFilepaths();
            });
        };

        // Browsers show the picker only while the page has a user activation, which a touch gets when it ends,
        // not when it starts. Without one, it opens on the next tap, click or key press.
        if (!navigator.userActivation || navigator.userActivation.isActive) {
            input.click();
        } else {
            var events = (["pointerup", "touchend", "click", "keydown"]);
            var open = function() {
                for (var i = 0; i < events.length; ++i) {
                    document.removeEventListener(events[i], open, true);
                }
                input.click();
            };
            for (var i = 0; i < events.length; ++i) {
                document.addEventListener(events[i], open, true);
            }
        }
    }, callback, userdata, filters, nfilters, allow_many, type == SDL_FILEDIALOG_SAVEFILE, default_location, type == SDL_FILEDIALOG_OPENFOLDER);
    /* *INDENT-ON* */ // clang-format on
}
