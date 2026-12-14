/**
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __StGLEGLImage_h_
#define __StGLEGLImage_h_

#include <stTypes.h>

#include <stddef.h>

/**
 * Set of AHardwareBuffer planes imported as EGLImage(s) - Android-specific
 * storage for decoded video frames:
 *  - CPU (video) thread copies frame planes into AHardwareBuffer(s)
 *    via lock/unlock;
 *  - GPU (GL) thread attaches these buffers as GL textures through EGLImage
 *    (glEGLImageTargetTexture2DOES) - without any pixel upload.
 *
 * Requires Android 8.0 (API 26) for AHardwareBuffer, EGL_ANDROID_get_native_client_buffer,
 * EGL_ANDROID_image_native_buffer and GL_OES_EGL_image. Entry points are loaded
 * dynamically, so on older devices (or missing EGL extensions) the object
 * gracefully refuses to allocate.
 */
class StGLEGLImageFrame {

        public:

    static constexpr size_t NB_PLANES_MAX = 4; //!< maximal number of planes

        public:

    /**
     * Empty constructor.
     */
    ST_CPPEXPORT StGLEGLImageFrame();

    /**
     * Destructor - releases EGLImage(s) and AHardwareBuffer(s).
     */
    ST_CPPEXPORT ~StGLEGLImageFrame();

    /**
     * @return true if AHardwareBuffer/EGLImage import is available on this device.
     */
    ST_CPPEXPORT static bool isSupported();

    /**
     * @return number of allocated planes (0 when empty).
     */
    ST_CPPEXPORT size_t getNbPlanes() const;

    /**
     * @return plane dimensions in pixels.
     */
    ST_CPPEXPORT size_t getPlaneSizeX(size_t thePlane) const;

    /**
     * @return plane dimensions in pixels.
     */
    ST_CPPEXPORT size_t getPlaneSizeY(size_t thePlane) const;

    /**
     * @return plane row stride in bytes (as allocated by the driver).
     */
    ST_CPPEXPORT size_t getPlaneStrideBytes(size_t thePlane) const;

    /**
     * @return bytes per plane pixel (texel), as requested at allocate().
     */
    ST_CPPEXPORT size_t getTexelBytes(size_t thePlane) const;

    /**
     * Allocate (or reuse) single-component/packed buffers of the given sizes,
     * with CPU write/read and GPU sampling usages.
     * @param theSizesX    plane widths in pixels
     * @param theSizesY    plane heights in pixels
     * @param theNbPlanes  number of planes
     * @param theTexelBytes bytes per plane pixel: 1 (R8_UNORM), 2 (R16_UNORM)
     *                     or 4 (R8G8B8A8_UNORM)
     * @return true on success (false when feature unavailable or allocation failed)
     */
    ST_CPPEXPORT bool allocate(const int*    theSizesX,
                               const int*    theSizesY,
                               const size_t  theNbPlanes,
                               const size_t  theTexelBytes = 1);

    /**
     * Lock planes for CPU writing (blocks until buffers become available).
     * @param thePointers array receiving one locked pointer per plane
     * @return true on success
     */
    ST_CPPEXPORT bool lockWrite(void** thePointers) const;

    /**
     * Lock planes for CPU reading (e.g., for snapshot readback).
     * @param thePointers array receiving one locked pointer per plane
     * @return true on success
     */
    ST_CPPEXPORT bool lockRead(void** thePointers) const;

    /**
     * Unlock previously locked planes.
     */
    ST_CPPEXPORT void unlock() const;

    /**
     * Return EGLImage handle for the plane, creating it on first request.
     * @return image handle or NULL on failure
     */
    ST_CPPEXPORT void* getImage(size_t thePlane);

    /**
     * Destroy EGLImage(s) and release AHardwareBuffer(s).
     */
    ST_CPPEXPORT void release();

        private:

    void*  myBuffers[NB_PLANES_MAX] = {};    //!< AHardwareBuffer* per plane
    void*  myImages[NB_PLANES_MAX] = {};     //!< EGLImageKHR per plane
    int    mySizesX[NB_PLANES_MAX] = {};     //!< plane width in pixels
    int    mySizesY[NB_PLANES_MAX] = {};     //!< plane height in pixels
    size_t myStrides[NB_PLANES_MAX] = {};    //!< plane row stride in bytes
    size_t myTexelBytes[NB_PLANES_MAX] = {}; //!< bytes per plane pixel
    size_t myNbPlanes = 0;                   //!< number of allocated planes

};

#endif // __StGLEGLImage_h_
