/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
#include "SDL_internal.h"
#include "../SDL_dialog.h"
#include "../SDL_dialog_utils.h"

#ifdef SDL_DIALOG_UIKIT

#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

/* Files and folders are opened in place, without copying them, and saving exports an empty file to where the user
   picks. The returned paths lie outside the app's sandbox and stay accessible while the app runs. Files in iCloud
   are downloaded before the callback runs. The document picker has no title or button labels to set. */

static NSMutableSet *activeDialogs;
static NSMutableArray<NSURL *> *accessedURLs;

@interface SDL_UIKitDialog : NSObject <UIDocumentPickerDelegate>
@property(nonatomic) SDL_DialogFileCallback callback;
@property(nonatomic) void *userdata;
@property(nonatomic) SDL_FileDialogType type;
@property(nonatomic) const SDL_DialogFileFilter *filters;
@property(nonatomic) int nfilters;
@property(nonatomic, strong) NSURL *exportFolder;
@end

static bool PatternMatches(const char *pattern, NSString *extension)
{
    char *copy = SDL_strdup(pattern);
    char *state = NULL;
    bool matches = false;

    if (!copy) {
        return false;
    }

    for (char *part = SDL_strtok_r(copy, ";", &state); part && !matches; part = SDL_strtok_r(NULL, ";", &state)) {
        matches = SDL_strcmp(part, "*") == 0 || [extension caseInsensitiveCompare:[NSString stringWithUTF8String:part]] == NSOrderedSame;
    }

    SDL_free(copy);
    return matches;
}

static void KeepAccess(NSURL *url)
{
    if ([url startAccessingSecurityScopedResource]) {
        if (!accessedURLs) {
            accessedURLs = [NSMutableArray array];
        }
        [accessedURLs addObject:url];
    }
}

@implementation SDL_UIKitDialog

- (int)filterForURL:(NSURL *)url
{
    if (!self.filters || self.nfilters <= 0) {
        return -1;
    }

    for (int i = 0; i < self.nfilters; i++) {
        if (PatternMatches(self.filters[i].pattern, url.pathExtension)) {
            return i;
        }
    }

    return -1;
}

- (void)finish:(NSArray<NSURL *> *)urls
{
    const char **list = SDL_calloc(urls.count + 1, sizeof(const char *));

    if (!list) {
        self.callback(self.userdata, NULL, -1);
    } else {
        int count = 0;

        for (NSURL *url in urls) {
            const char *path = url.fileSystemRepresentation;
            if (path) {
                list[count++] = path;
            }
        }

        self.callback(self.userdata, list, count > 0 ? [self filterForURL:urls.firstObject] : -1);
        SDL_free(list);
    }

    if (self.exportFolder) {
        [NSFileManager.defaultManager removeItemAtURL:self.exportFolder error:nil];
    }

    [activeDialogs removeObject:self];
}

- (void)fail
{
    self.callback(self.userdata, NULL, -1);

    if (self.exportFolder) {
        [NSFileManager.defaultManager removeItemAtURL:self.exportFolder error:nil];
    }

    [activeDialogs removeObject:self];
}

- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls
{
    for (NSURL *url in urls) {
        KeepAccess(url);
    }

    if (self.type != SDL_FILEDIALOG_OPENFILE) {
        [self finish:urls];
        return;
    }

    // Files kept in iCloud may not be on the device yet: a coordinated read downloads them.
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSFileCoordinator *coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];

        for (NSURL *url in urls) {
            NSError *error = nil;
            [coordinator coordinateReadingItemAtURL:url options:NSFileCoordinatorReadingWithoutChanges error:&error byAccessor:^(NSURL *newURL) {}];
        }

        dispatch_async(dispatch_get_main_queue(), ^{
            [self finish:urls];
        });
    });
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)controller
{
    [self finish:@[]];
}

@end

static void AddFileExtensionTypes(NSMutableArray<UTType *> *types, const char *pattern)
{
    char *copy = SDL_strdup(pattern);
    char *state = NULL;

    if (!copy) {
        return;
    }

    for (char *part = SDL_strtok_r(copy, ";", &state); part; part = SDL_strtok_r(NULL, ";", &state)) {
        if (SDL_strcmp(part, "*") == 0) {
            [types addObject:UTTypeItem];
            continue;
        }

        UTType *type = [UTType typeWithFilenameExtension:[NSString stringWithUTF8String:part]];
        if (type && ![types containsObject:type]) {
            [types addObject:type];
        }
    }

    SDL_free(copy);
}

static NSString *FirstExtension(const SDL_DialogFileFilter *filters, int nfilters)
{
    for (int i = 0; filters && i < nfilters; i++) {
        char *copy = SDL_strdup(filters[i].pattern);
        char *state = NULL;

        if (!copy) {
            return nil;
        }

        for (char *part = SDL_strtok_r(copy, ";", &state); part; part = SDL_strtok_r(NULL, ";", &state)) {
            if (SDL_strcmp(part, "*") != 0) {
                NSString *extension = [NSString stringWithUTF8String:part];
                SDL_free(copy);
                return extension;
            }
        }

        SDL_free(copy);
    }

    return nil;
}

static UIViewController *TopViewController(SDL_Window *window)
{
    UIWindow *target = nil;

    if (window) {
        target = (__bridge UIWindow *)SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    }

    if (!target) {
        for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
            if (![scene isKindOfClass:[UIWindowScene class]]) {
                continue;
            }

            for (UIWindow *candidate in ((UIWindowScene *)scene).windows) {
                if (candidate.isKeyWindow || !target) {
                    target = candidate;
                }
            }
        }
    }

    UIViewController *controller = target.rootViewController;
    while (controller.presentedViewController && !controller.presentedViewController.isBeingDismissed) {
        controller = controller.presentedViewController;
    }

    return controller;
}

void SDL_SYS_ShowFileDialogWithProperties(SDL_FileDialogType type, SDL_DialogFileCallback callback, void *userdata, SDL_PropertiesID props)
{
    SDL_DialogFileFilter *filters = SDL_GetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, NULL);
    int nfilters = (int)SDL_GetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, 0);
    SDL_Window *window = SDL_GetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, NULL);
    const char *location = SDL_GetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, NULL);
    bool allow_many = SDL_GetBooleanProperty(props, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, false);

    if (filters) {
        const char *msg = validate_filters(filters, nfilters);

        if (msg) {
            SDL_SetError("%s", msg);
            callback(userdata, NULL, -1);
            return;
        }
    }

    // Where to start: a folder as it is, a file by its folder. Saving takes the file's name too.
    NSURL *directory = nil;
    NSString *fileName = nil;

    if (location && *location) {
        NSString *path = [NSString stringWithUTF8String:location];
        BOOL isDirectory = NO;

        if ([NSFileManager.defaultManager fileExistsAtPath:path isDirectory:&isDirectory] && isDirectory) {
            directory = [NSURL fileURLWithPath:path isDirectory:YES];
        } else {
            NSString *parent = path.stringByDeletingLastPathComponent;
            if (parent.length > 0 && [NSFileManager.defaultManager fileExistsAtPath:parent isDirectory:&isDirectory] && isDirectory) {
                directory = [NSURL fileURLWithPath:parent isDirectory:YES];
            }
            fileName = path.lastPathComponent;
        }
    }

    SDL_UIKitDialog *dialog = [[SDL_UIKitDialog alloc] init];
    dialog.callback = callback;
    dialog.userdata = userdata;
    dialog.type = type;
    dialog.filters = filters;
    dialog.nfilters = nfilters;

    // UIKit is only used from the main thread, and SDL lets this be called from any.
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!activeDialogs) {
            activeDialogs = [NSMutableSet set];
        }
        [activeDialogs addObject:dialog];

        UIDocumentPickerViewController *picker = nil;
        NSString *name = fileName;

        if (type == SDL_FILEDIALOG_SAVEFILE) {
            // There is no save picker: an empty file is exported, and the app writes over it where the user put it.
            if (name.length == 0) {
                name = @"Untitled";
            }

            NSString *extension = FirstExtension(filters, nfilters);
            if (name.pathExtension.length == 0 && extension) {
                name = [name stringByAppendingPathExtension:extension];
            }

            NSURL *folder = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString] isDirectory:YES];
            NSURL *file = [folder URLByAppendingPathComponent:name];
            NSError *error = nil;

            dialog.exportFolder = folder;

            if (![NSFileManager.defaultManager createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:&error] ||
                ![[NSData data] writeToURL:file options:0 error:&error]) {
                SDL_SetError("Could not prepare the file to save: %s", error.localizedDescription.UTF8String);
                [dialog fail];
                return;
            }

            picker = [[UIDocumentPickerViewController alloc] initForExportingURLs:@[ file ] asCopy:NO];
        } else {
            NSMutableArray<UTType *> *types = [NSMutableArray array];

            if (type == SDL_FILEDIALOG_OPENFOLDER) {
                [types addObject:UTTypeFolder];
            } else {
                for (int i = 0; filters && i < nfilters; i++) {
                    AddFileExtensionTypes(types, filters[i].pattern);
                }

                if (types.count == 0) {
                    [types addObject:UTTypeItem];
                }
            }

            picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:types asCopy:NO];
            picker.allowsMultipleSelection = allow_many ? YES : NO;
        }

        picker.delegate = dialog;
        picker.shouldShowFileExtensions = YES;
        if (directory) {
            picker.directoryURL = directory;
        }

        UIViewController *parent = TopViewController(window);

        if (!parent) {
            SDL_SetError("No window to show the file dialog on");
            [dialog fail];
            return;
        }

        [parent presentViewController:picker animated:YES completion:nil];
    });
}

#endif // SDL_DIALOG_UIKIT
