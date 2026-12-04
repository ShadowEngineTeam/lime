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

// Opens files and folders with the system document picker. Files are copied into the app's
// temporary folder, folders are opened in place and stay accessible while the app runs.
// Saving has no picker of its own on iOS, so it is not supported.
@interface SDL_UIKitDialog : NSObject <UIDocumentPickerDelegate>
@property(nonatomic) SDL_DialogFileCallback callback;
@property(nonatomic) void *userdata;
@property(nonatomic) int filter;
@property(nonatomic) BOOL folder;
@end

static NSMutableSet *activeDialogs;

@implementation SDL_UIKitDialog

- (void)finish:(NSArray<NSURL *> *)urls
{
    const char **list = SDL_calloc(urls.count + 1, sizeof(const char *));

    if (!list) {
        self.callback(self.userdata, NULL, -1);
    } else {
        int count = 0;

        for (NSURL *url in urls) {
            if (self.folder) {
                [url startAccessingSecurityScopedResource];
            }

            const char *path = url.fileSystemRepresentation;
            if (path) {
                list[count++] = path;
            }
        }

        self.callback(self.userdata, list, count > 0 ? self.filter : -1);
        SDL_free(list);
    }

    [activeDialogs removeObject:self];
}

- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls
{
    [self finish:urls];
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

        const char *dot = SDL_strrchr(part, '.');
        UTType *type = [UTType typeWithFilenameExtension:[NSString stringWithUTF8String:dot ? dot + 1 : part]];
        if (type) {
            [types addObject:type];
        }
    }

    SDL_free(copy);
}

static UIViewController *TopViewController(void)
{
    UIWindow *keyWindow = nil;

    for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if (![scene isKindOfClass:[UIWindowScene class]]) {
            continue;
        }

        for (UIWindow *window in ((UIWindowScene *)scene).windows) {
            if (window.isKeyWindow || !keyWindow) {
                keyWindow = window;
            }
        }
    }

    UIViewController *controller = keyWindow.rootViewController;
    while (controller.presentedViewController) {
        controller = controller.presentedViewController;
    }

    return controller;
}

void SDL_SYS_ShowFileDialogWithProperties(SDL_FileDialogType type, SDL_DialogFileCallback callback, void *userdata, SDL_PropertiesID props)
{
    SDL_DialogFileFilter *filters = SDL_GetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, NULL);
    int nfilters = (int)SDL_GetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, 0);
    bool allow_many = SDL_GetBooleanProperty(props, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, false);

    if (type == SDL_FILEDIALOG_SAVEFILE) {
        SDL_Unsupported();
        callback(userdata, NULL, -1);
        return;
    }

    if (filters) {
        const char *msg = validate_filters(filters, nfilters);

        if (msg) {
            SDL_SetError("%s", msg);
            callback(userdata, NULL, -1);
            return;
        }
    }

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

    SDL_UIKitDialog *dialog = [[SDL_UIKitDialog alloc] init];
    dialog.callback = callback;
    dialog.userdata = userdata;
    dialog.filter = (filters && nfilters > 0) ? 0 : -1;
    dialog.folder = type == SDL_FILEDIALOG_OPENFOLDER;

    dispatch_async(dispatch_get_main_queue(), ^{
        UIViewController *parent = TopViewController();

        if (!parent) {
            SDL_SetError("No window to show the file dialog on");
            callback(userdata, NULL, -1);
            return;
        }

        UIDocumentPickerViewController *picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:types asCopy:!dialog.folder];
        picker.delegate = dialog;
        picker.allowsMultipleSelection = allow_many ? YES : NO;

        if (!activeDialogs) {
            activeDialogs = [NSMutableSet set];
        }
        [activeDialogs addObject:dialog];

        [parent presentViewController:picker animated:YES completion:nil];
    });
}

#endif // SDL_DIALOG_UIKIT
