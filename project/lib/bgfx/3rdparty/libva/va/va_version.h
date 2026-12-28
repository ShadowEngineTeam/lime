/*
 * Copyright (C) 2009 Splitted-Desktop Systems. All Rights Reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sub license, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 * 
 * The above copyright notice and this permission notice (including the
 * next paragraph) shall be included in all copies or substantial portions
 * of the Software.
 * 
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 * OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT.
 * IN NO EVENT SHALL PRECISION INSIGHT AND/OR ITS SUPPLIERS BE LIABLE FOR
 * ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 * TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
 * SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */

#ifndef VA_VERSION_H
#define VA_VERSION_H

/**
 * VA_MAJOR_VERSION:
 *
 * The major version of VA-API (1, if %VA_VERSION is 1.2.3)
 */
#define VA_MAJOR_VERSION    1

/**
 * VA_MINOR_VERSION:
 *
 * The minor version of VA-API (2, if %VA_VERSION is 1.2.3)
 */
#define VA_MINOR_VERSION    24

/**
 * VA_MICRO_VERSION:
 *
 * The micro version of VA-API (3, if %VA_VERSION is 1.2.3)
 */
#define VA_MICRO_VERSION    0

/**
 * VA_VERSION:
 *
 * The full version of VA-API, like 1.2.3
 */
#define VA_VERSION          1.24.0

/**
 * VA_VERSION_S:
 *
 * The full version of VA-API, in string form (suited for string
 * concatenation)
 */
#define VA_VERSION_S       "1.24.0"

/**
 * VA_VERSION_HEX:
 *
 * Numerically encoded version of VA-API, like 0x010203
 */
#define VA_VERSION_HEX     ((VA_MAJOR_VERSION << 24) | \
                            (VA_MINOR_VERSION << 16) | \
                            (VA_MICRO_VERSION << 8))

/**
 * VA_CHECK_VERSION:
 * @major: major version, like 1 in 1.2.3
 * @minor: minor version, like 2 in 1.2.3
 * @micro: micro version, like 3 in 1.2.3
 *
 * Evaluates to %TRUE if the version of VA-API is greater than
 * @major, @minor and @micro
 */
#define VA_CHECK_VERSION(major,minor,micro) \
        (VA_MAJOR_VERSION > (major) || \
         (VA_MAJOR_VERSION == (major) && VA_MINOR_VERSION > (minor)) || \
         (VA_MAJOR_VERSION == (major) && VA_MINOR_VERSION == (minor) && VA_MICRO_VERSION >= (micro)))

#endif /* VA_VERSION_H */

/* hxffmpeg: libva is opened at run time, by custom/libva/loader.c */
#define vaAcquireBufferHandle hxffmpeg_vaAcquireBufferHandle
#define vaBeginPicture hxffmpeg_vaBeginPicture
#define vaCreateBuffer hxffmpeg_vaCreateBuffer
#define vaCreateConfig hxffmpeg_vaCreateConfig
#define vaCreateContext hxffmpeg_vaCreateContext
#define vaCreateImage hxffmpeg_vaCreateImage
#define vaCreateSurfaces hxffmpeg_vaCreateSurfaces
#define vaDeriveImage hxffmpeg_vaDeriveImage
#define vaDestroyBuffer hxffmpeg_vaDestroyBuffer
#define vaDestroyConfig hxffmpeg_vaDestroyConfig
#define vaDestroyContext hxffmpeg_vaDestroyContext
#define vaDestroyImage hxffmpeg_vaDestroyImage
#define vaDestroySurfaces hxffmpeg_vaDestroySurfaces
#define vaEndPicture hxffmpeg_vaEndPicture
#define vaEntrypointStr hxffmpeg_vaEntrypointStr
#define vaErrorStr hxffmpeg_vaErrorStr
#define vaExportSurfaceHandle hxffmpeg_vaExportSurfaceHandle
#define vaGetConfigAttributes hxffmpeg_vaGetConfigAttributes
#define vaGetDisplayAttributes hxffmpeg_vaGetDisplayAttributes
#define vaGetDisplayDRM hxffmpeg_vaGetDisplayDRM
#define vaGetImage hxffmpeg_vaGetImage
#define vaInitialize hxffmpeg_vaInitialize
#define vaMapBuffer hxffmpeg_vaMapBuffer
#define vaMapBuffer2 hxffmpeg_vaMapBuffer2
#define vaMaxNumEntrypoints hxffmpeg_vaMaxNumEntrypoints
#define vaMaxNumImageFormats hxffmpeg_vaMaxNumImageFormats
#define vaMaxNumProfiles hxffmpeg_vaMaxNumProfiles
#define vaProfileStr hxffmpeg_vaProfileStr
#define vaPutImage hxffmpeg_vaPutImage
#define vaQueryConfigEntrypoints hxffmpeg_vaQueryConfigEntrypoints
#define vaQueryConfigProfiles hxffmpeg_vaQueryConfigProfiles
#define vaQueryImageFormats hxffmpeg_vaQueryImageFormats
#define vaQuerySurfaceAttributes hxffmpeg_vaQuerySurfaceAttributes
#define vaQueryVendorString hxffmpeg_vaQueryVendorString
#define vaReleaseBufferHandle hxffmpeg_vaReleaseBufferHandle
#define vaRenderPicture hxffmpeg_vaRenderPicture
#define vaSetDriverName hxffmpeg_vaSetDriverName
#define vaSetErrorCallback hxffmpeg_vaSetErrorCallback
#define vaSetInfoCallback hxffmpeg_vaSetInfoCallback
#define vaSyncBuffer hxffmpeg_vaSyncBuffer
#define vaSyncSurface hxffmpeg_vaSyncSurface
#define vaTerminate hxffmpeg_vaTerminate
#define vaUnmapBuffer hxffmpeg_vaUnmapBuffer
