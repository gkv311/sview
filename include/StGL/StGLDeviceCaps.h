/**
 * Copyright © 2016-2019 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __StGLDeviceCaps_h_
#define __StGLDeviceCaps_h_

#include <StImage/StImagePlane.h>

/**
 * Structure defining OpenGL device capabilities
 * which can be considered within data preparation.
 */
struct StGLDeviceCaps {
    /**
     * Texture size limits.
     */
    int maxTexDim = 0;

    /**
     * Device support data transferring with row unpack size specified.
     * GL_PACK_ROW_LENGTH / GL_UNPACK_ROW_LENGTH can be used - OpenGL ES 3.0+ or any desktop.
     */
    bool hasUnpack = true;

    /**
     * Device support importing AHardwareBuffer-backed EGLImage as GL texture.
     * Android 8.0+ (API 26) with GL_OES_EGL_image and proper EGL extensions.
     */
    bool hasEGLImageImport = false;

    /**
     * Device support persistently-mapped pixel buffers (GL_ARB_buffer_storage
     * or OpenGL 4.4+) for zero-stall streaming upload on desktop OpenGL.
     */
    bool hasPersistentPbo = false;

    /**
     * Return TRUE if image format can be uploaded into OpenGL texture.
     */
    ST_LOCAL bool isSupportedFormat(StImagePlane::ImgFormat theFormat) const { return mySupportedFormats[theFormat]; }

    /**
     * Set if image format can be uploaded into OpenGL texture.
     */
    ST_LOCAL void setSupportedFormat(StImagePlane::ImgFormat theFormat, bool theIsSupported) { mySupportedFormats[theFormat] = theIsSupported; }

    /**
     * Empty constructor.
     */
    ST_LOCAL StGLDeviceCaps() {
        //
    }

        private:

    bool mySupportedFormats[StImagePlane::ImgNB] {};

};

#endif // __StGLDeviceCaps_h_
