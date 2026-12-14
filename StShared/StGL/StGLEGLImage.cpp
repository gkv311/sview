/**
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#include <StGL/StGLEGLImage.h>

#include <StStrings/StLogger.h>
#include <stAssert.h>
#include <stTypes.h>

#if defined(__ANDROID__)
#include <dlfcn.h>
#include <mutex>
#include <string.h>

#include <android/hardware_buffer.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>

namespace {

    typedef int    (*AhbAllocate_t)(const AHardwareBuffer_Desc* theDesc,
                                    AHardwareBuffer**           theOutBuffer);
    typedef void   (*AhbDescribe_t)(const AHardwareBuffer* theBuffer,
                                    AHardwareBuffer_Desc*  theOutDesc);
    typedef int    (*AhbLock_t)(const AHardwareBuffer* theBuffer,
                                uint64_t               theUsage,
                                int32_t                theFence,
                                const ARect*           theRect,
                                void**                 theOutAddress);
    typedef int    (*AhbUnlock_t)(const AHardwareBuffer* theBuffer,
                                  int32_t*               theOutFence);
    typedef void   (*AhbRelease_t)(AHardwareBuffer* theBuffer);

    typedef EGLClientBuffer (*EglGetNativeClientBuffer_t)(const struct AHardwareBuffer* theBuffer);
    typedef EGLImageKHR     (*EglCreateImage_t)(EGLDisplay      theDisplay,
                                                EGLContext      theContext,
                                                EGLenum         theTarget,
                                                EGLClientBuffer theBuffer,
                                                const EGLint*   theAttribList);
    typedef EGLBoolean      (*EglDestroyImage_t)(EGLDisplay  theDisplay,
                                                 EGLImageKHR theImage);

    //! Dynamically loaded AHardwareBuffer/EGLImage entry points.
    //! AHardwareBuffer is available since API 26, thus loaded via dlsym()
    //! to keep compatibility with older API levels.
    struct AhbProcs {
        AhbAllocate_t              allocate     = nullptr;
        AhbDescribe_t              describe     = nullptr;
        AhbLock_t                  lock         = nullptr;
        AhbUnlock_t                unlock       = nullptr;
        AhbRelease_t               release      = nullptr;
        EglGetNativeClientBuffer_t getClientBuf = nullptr;
        EglCreateImage_t           createImage  = nullptr;
        EglDestroyImage_t          destroyImage = nullptr;

        bool isValid() const {
            return allocate     != nullptr
                && describe     != nullptr
                && lock         != nullptr
                && unlock       != nullptr
                && release      != nullptr
                && getClientBuf != nullptr
                && createImage  != nullptr
                && destroyImage != nullptr;
        }
    };

    AhbProcs loadProcs() {
        AhbProcs aProcs;
        void* aLibAndroid = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
        if(aLibAndroid == nullptr) {
            return aProcs;
        }
        aProcs.allocate = (AhbAllocate_t )dlsym(aLibAndroid, "AHardwareBuffer_allocate");
        aProcs.describe = (AhbDescribe_t )dlsym(aLibAndroid, "AHardwareBuffer_describe");
        aProcs.lock     = (AhbLock_t     )dlsym(aLibAndroid, "AHardwareBuffer_lock");
        aProcs.unlock   = (AhbUnlock_t   )dlsym(aLibAndroid, "AHardwareBuffer_unlock");
        aProcs.release  = (AhbRelease_t  )dlsym(aLibAndroid, "AHardwareBuffer_release");
        aProcs.getClientBuf = (EglGetNativeClientBuffer_t )eglGetProcAddress("eglGetNativeClientBufferANDROID");
        aProcs.createImage  = (EglCreateImage_t           )eglGetProcAddress("eglCreateImageKHR");
        aProcs.destroyImage = (EglDestroyImage_t          )eglGetProcAddress("eglDestroyImageKHR");
        return aProcs;
    }

    const AhbProcs& ahbProcs() {
        static AhbProcs theProcs = loadProcs();
        return theProcs;
    }

    bool hasToken(const char* theExtList,
                  const char* theToken) {
        const size_t aTokenLen = strlen(theToken);
        for (const char* anIter = strstr(theExtList, theToken);
            anIter != nullptr;
            anIter = strstr(anIter + aTokenLen, theToken)) {
            const char aBefore = (anIter == theExtList) ? ' ' : anIter[-1];
            const char anAfter = anIter[aTokenLen];
            if (aBefore == ' ' && (anAfter == ' ' || anAfter == '\0')) {
                return true;
            }
        }
        return false;
    }

    EGLDisplay getEglDisplay() {
        EGLDisplay aDisplay = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (aDisplay == EGL_NO_DISPLAY) {
            return EGL_NO_DISPLAY;
        }
        EGLint aMajor = 0, aMinor = 0;
        if (eglInitialize(aDisplay, &aMajor, &aMinor) == EGL_FALSE) {
            return EGL_NO_DISPLAY;
        }
        return aDisplay;
    }

    bool checkEglImportSupport() {
        if (!ahbProcs().isValid()) {
            return false;
        }
        EGLDisplay aDisplay = getEglDisplay();
        if (aDisplay == EGL_NO_DISPLAY) {
            return false;
        }
        const char* anExts = eglQueryString(aDisplay, EGL_EXTENSIONS);
        if (anExts == nullptr) {
            return false;
        }
        return hasToken(anExts, "EGL_ANDROID_get_native_client_buffer")
            && hasToken(anExts, "EGL_ANDROID_image_native_buffer")
            && hasToken(anExts, "EGL_KHR_image_base");
    }

}

#endif

StGLEGLImageFrame::StGLEGLImageFrame() {
    stMemZero(this, sizeof(*this));
}

StGLEGLImageFrame::~StGLEGLImageFrame() {
    release();
}

bool StGLEGLImageFrame::isSupported() {
#if defined(__ANDROID__)
    static std::once_flag aOnce;
    static bool theSupported = false;
    std::call_once(aOnce, []() {
        theSupported = checkEglImportSupport();
    });
    return theSupported;
#else
    return false;
#endif
}

size_t StGLEGLImageFrame::getNbPlanes() const {
    return myNbPlanes;
}

size_t StGLEGLImageFrame::getPlaneSizeX(size_t thePlane) const {
    return thePlane < myNbPlanes ? size_t(mySizesX[thePlane]) : 0;
}

size_t StGLEGLImageFrame::getPlaneSizeY(size_t thePlane) const {
    return thePlane < myNbPlanes ? size_t(mySizesY[thePlane]) : 0;
}

size_t StGLEGLImageFrame::getPlaneStrideBytes(size_t thePlane) const {
    return thePlane < myNbPlanes ? myStrides[thePlane] : 0;
}

size_t StGLEGLImageFrame::getTexelBytes(size_t thePlane) const {
    return thePlane < myNbPlanes ? myTexelBytes[thePlane] : 0;
}

bool StGLEGLImageFrame::allocate(const int*   theSizesX,
                                 const int*   theSizesY,
                                 const size_t theNbPlanes,
                                 const size_t theTexelBytes) {
#if defined(__ANDROID__)
    uint32_t anAhbFormat = 0;
    switch (theTexelBytes) {
        case 1: anAhbFormat = AHARDWAREBUFFER_FORMAT_R8_UNORM;       break;
        case 4: anAhbFormat = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM; break;
        default: return false;
    }
    if (theNbPlanes == 0 || theNbPlanes > NB_PLANES_MAX) {
        return false;
    }
    if (!isSupported()) {
        return false;
    }
    bool isSameSizes = (myNbPlanes == theNbPlanes);
    if (isSameSizes) {
        for (size_t aPlaneId = 0; aPlaneId < theNbPlanes; ++aPlaneId) {
            if (mySizesX[aPlaneId] != theSizesX[aPlaneId]
             || mySizesY[aPlaneId] != theSizesY[aPlaneId]
             || myTexelBytes[aPlaneId] != theTexelBytes) {
                isSameSizes = false;
                break;
            }
        }
    }
    if (isSameSizes) {
        // just reuse existing buffers
        return true;
    }
    release();

    const AhbProcs& aProcs = ahbProcs();
    const uint64_t aUsage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE
                          | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN
                          | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
    for (size_t aPlaneId = 0; aPlaneId < theNbPlanes; ++aPlaneId) {
        AHardwareBuffer_Desc aDesc = {};
        aDesc.width  = (uint32_t )theSizesX[aPlaneId];
        aDesc.height = (uint32_t )theSizesY[aPlaneId];
        aDesc.layers = 1;
        aDesc.format = anAhbFormat;
        aDesc.usage  = aUsage;
        AHardwareBuffer* aBuffer = nullptr;
        if (aProcs.allocate(&aDesc, &aBuffer) != 0 || aBuffer == nullptr) {
            ST_DEBUG_LOG("StGLEGLImageFrame - AHardwareBuffer allocation failed for plane " + aPlaneId);
            release();
            return false;
        }
        AHardwareBuffer_Desc aDescReal = {};
        aProcs.describe(aBuffer, &aDescReal);
        if (aDescReal.stride < (uint32_t )theSizesX[aPlaneId]) {
            // unusable stride reported by the driver
            aProcs.release(aBuffer);
            release();
            return false;
        }
        myBuffers[aPlaneId]    = aBuffer;
        mySizesX[aPlaneId]     = theSizesX[aPlaneId];
        mySizesY[aPlaneId]     = theSizesY[aPlaneId];
        myStrides[aPlaneId]    = size_t(aDescReal.stride) * theTexelBytes; // stride is in pixels
        myTexelBytes[aPlaneId] = theTexelBytes;
    }
    myNbPlanes = theNbPlanes;
    return true;
#else
    (void)theSizesX;
    (void)theSizesY;
    (void)theNbPlanes;
    (void)theTexelBytes;
    return false;
#endif
}

bool StGLEGLImageFrame::lockWrite(void** thePointers) const {
#if defined(__ANDROID__)
    const AhbProcs& aProcs = ahbProcs();
    for (size_t aPlaneId = 0; aPlaneId < myNbPlanes; ++aPlaneId) {
        thePointers[aPlaneId] = nullptr;
    }
    for (size_t aPlaneId = 0; aPlaneId < myNbPlanes; ++aPlaneId) {
        void* aDataPtr = nullptr;
        if (aProcs.lock((const AHardwareBuffer* )myBuffers[aPlaneId],
                       AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN,
                       -1, nullptr, &aDataPtr) != 0) {
            unlock();
            return false;
        }
        thePointers[aPlaneId] = aDataPtr;
    }
    return true;
#else
    (void)thePointers;
    return false;
#endif
}

bool StGLEGLImageFrame::lockRead(void** thePointers) const {
#if defined(__ANDROID__)
    const AhbProcs& aProcs = ahbProcs();
    for (size_t aPlaneId = 0; aPlaneId < myNbPlanes; ++aPlaneId) {
        thePointers[aPlaneId] = nullptr;
    }
    for (size_t aPlaneId = 0; aPlaneId < myNbPlanes; ++aPlaneId) {
        void* aDataPtr = nullptr;
        if (aProcs.lock((const AHardwareBuffer* )myBuffers[aPlaneId],
                        AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,
                        -1, nullptr, &aDataPtr) != 0) {
            unlock();
            return false;
        }
        thePointers[aPlaneId] = aDataPtr;
    }
    return true;
#else
    (void)thePointers;
    return false;
#endif
}

void StGLEGLImageFrame::unlock() const {
#if defined(__ANDROID__)
    const AhbProcs& aProcs = ahbProcs();
    if (!aProcs.isValid()) {
        return;
    }
    for (size_t aPlaneId = 0; aPlaneId < myNbPlanes; ++aPlaneId) {
        if (myBuffers[aPlaneId] != nullptr) {
            aProcs.unlock((AHardwareBuffer* )myBuffers[aPlaneId], nullptr);
        }
    }
#endif
}

void* StGLEGLImageFrame::getImage(size_t thePlane) {
#if defined(__ANDROID__)
    if (thePlane >= myNbPlanes) {
        return nullptr;
    }
    if (myImages[thePlane] != nullptr) {
        return myImages[thePlane];
    }
    const AhbProcs& aProcs = ahbProcs();
    if (!aProcs.isValid()) {
        return nullptr;
    }
    EGLDisplay aDisplay = getEglDisplay();
    if (aDisplay == EGL_NO_DISPLAY) {
        return nullptr;
    }
    EGLClientBuffer aClientBuf = aProcs.getClientBuf((const AHardwareBuffer* )myBuffers[thePlane]);
    if (aClientBuf == nullptr) {
        return nullptr;
    }
    const EGLint anAttribs[] = { EGL_NONE };
    EGLImageKHR anImage = aProcs.createImage(aDisplay, EGL_NO_CONTEXT,
                                             EGL_NATIVE_BUFFER_ANDROID, aClientBuf, anAttribs);
    if (anImage == EGL_NO_IMAGE_KHR) {
        ST_DEBUG_LOG("StGLEGLImageFrame - eglCreateImageKHR failed for plane " + thePlane);
        return nullptr;
    }
    myImages[thePlane] = anImage;
    return anImage;
#else
    (void)thePlane;
    return nullptr;
#endif
}

void StGLEGLImageFrame::release() {
#if defined(__ANDROID__)
    const AhbProcs& aProcs = ahbProcs();
    if (aProcs.isValid()) {
        EGLDisplay aDisplay = getEglDisplay();
        if (aDisplay != EGL_NO_DISPLAY) {
            for (size_t aPlaneId = 0; aPlaneId < NB_PLANES_MAX; ++aPlaneId) {
                if (myImages[aPlaneId] != nullptr) {
                    aProcs.destroyImage(aDisplay, (EGLImageKHR )myImages[aPlaneId]);
                }
            }
        }
        for (size_t aPlaneId = 0; aPlaneId < NB_PLANES_MAX; ++aPlaneId) {
            if (myBuffers[aPlaneId] != nullptr) {
                aProcs.release((AHardwareBuffer* )myBuffers[aPlaneId]);
            }
        }
    }
    stMemZero(myBuffers, sizeof(myBuffers));
    stMemZero(myImages,  sizeof(myImages));
    stMemZero(mySizesX,  sizeof(mySizesX));
    stMemZero(mySizesY,  sizeof(mySizesY));
    stMemZero(myStrides, sizeof(myStrides));
    myNbPlanes = 0;
#endif
}
