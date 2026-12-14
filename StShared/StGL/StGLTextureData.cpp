/**
 * Copyright © 2009-2020 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#include <StGLStereo/StGLTextureData.h>
#include <StStrings/StLogger.h>

#include <StGLCore/StGLCore11.h>
#include <StGLCore/StGLCore20.h>
#include <StGLCore/StGLCore44.h>
#include <StGL/StGLContext.h>
#include <StGL/StGLEGLImage.h>

#include <StAV/StAVImage.h>

#include <mutex>
#include <vector>

namespace {

#if !defined(GL_ES_VERSION_2_0)
    // GL_MAP_FLUSH_EXPLICIT_BIT is a mapping access flag - NOT a valid glBufferStorage flag
    constexpr GLbitfield THE_PBO_STORAGE_FLAGS = GL_MAP_READ_BIT
                                               | GL_MAP_WRITE_BIT
                                               | GL_MAP_PERSISTENT_BIT;
    constexpr GLbitfield THE_PBO_MAP_FLAGS = THE_PBO_STORAGE_FLAGS
                                           | GL_MAP_FLUSH_EXPLICIT_BIT;
    constexpr size_t THE_PBO_PLANE_ALIGN = 16; // alignment for plane blocks inside the buffer

    // GL objects of slots destroyed without GL context - deleted on next GL thread tick
    StMutex THE_PBO_ORPHAN_MUTEX;
    std::vector<GLuint> THE_PBO_ORPHAN_BUFFERS;
    std::vector<GLsync> THE_PBO_ORPHAN_FENCES;

    /// TODO
    static void addPboOrphan(GLuint theBufferId, GLsync theFence) {
        if (theBufferId == 0 && theFence == nullptr) {
            return;
        }
        StMutexAuto aLock(THE_PBO_ORPHAN_MUTEX);
        if (theBufferId != 0) {
            THE_PBO_ORPHAN_BUFFERS.push_back(theBufferId);
        }
        if (theFence != nullptr) {
            THE_PBO_ORPHAN_FENCES.push_back(theFence);
        }
    }

    void releasePboOrphans(StGLContext& theCtx) {
        std::vector<GLuint> aBufs;
        std::vector<GLsync> aFences;
        THE_PBO_ORPHAN_MUTEX.lock();
        aBufs.swap(THE_PBO_ORPHAN_BUFFERS);
        aFences.swap(THE_PBO_ORPHAN_FENCES);
        THE_PBO_ORPHAN_MUTEX.unlock();
        if (!aBufs.empty()) {
            theCtx.core20fwd->glDeleteBuffers(GLsizei(aBufs.size()), aBufs.data());
        }
        if (!aFences.empty()) {
            for(size_t anIter = 0; anIter < aFences.size(); ++anIter) {
                theCtx.core44->glDeleteSync(aFences[anIter]);
            }
        }
    }
#endif

}

StGLTextureData::StGLTextureData(const std::shared_ptr<StGLTextureUploadParams>& theUploadParams)
: myUploadParams(theUploadParams) {
    //
}

StGLTextureData::~StGLTextureData() {
    reset();
#if !defined(GL_ES_VERSION_2_0)
    addPboOrphan(myPboId, myUploadFence);
#endif
    myPboId = 0;
    myUploadFence = nullptr;
}

void StGLTextureData::reset() {
    myDataPair.nullify();
    myDataL.nullify();
    myDataR.nullify();
    if(myDataPtr != NULL) {
        stMemFreeAligned(myDataPtr);
        myDataPtr = NULL;
    }
    myDataSizeBytes = 0;
    myFillRows = myFillFromRow = 0;
    // note: myAhb is intentionally kept allocated here - AHardwareBuffer(s)
    // are reused across frames (queue slot may be filled again); releasing
    // them per frame would thrash the gralloc allocator.
    myIsAhbMode = false;
    // note: PBO object and its upload fence are intentionally kept here too
    // (GL objects are reused across frames; busy flag is only cleared once
    // the upload fence is confirmed signaled, never by reset()).
    myIsPboMode = false;
}

bool StGLTextureData::reAllocate(const size_t theSizeBytes) {
    // reallocate only if summary data is not same
    // this allows to smoothly switch to different stereo source formats
    // over/under -> sideBySide -> mono
    // because the summary buffer needed for both views will be same
    if(myDataSizeBytes != theSizeBytes) {
        reset();
        myDataSizeBytes = theSizeBytes;
        myDataPtr       = stMemAllocAligned<GLubyte*>(myDataSizeBytes);

        // reset the buffer (make black)
        /// this is probably useless and wrong in case of non RGB image data
        stMemZero(myDataPtr, myDataSizeBytes);
        ST_DEBUG_LOG("StGLTextureData (re)allocated to " + myDataSizeBytes + " bytes");
        return true;
    }
    return false;
}

static GLubyte* readFromParallel(const StImagePlane& theSrc,
                                 GLubyte*            theDataPtr,
                                 StImagePlane&       theDataL,
                                 StImagePlane&       theDataR) {
    if(theSrc.isNull()) {
        return theDataPtr;
    }

    const size_t srcDataSizeXHalf = theSrc.getSizeX() / 2;
    const size_t anOutRowBytes    = getEvenNumber(srcDataSizeXHalf * theSrc.getSizePixelBytes());
    theDataL.initWrapper(theSrc.getFormat(), theDataPtr,
                         srcDataSizeXHalf, theSrc.getSizeY(),
                         anOutRowBytes);
    theDataR.initWrapper(theSrc.getFormat(), &theDataPtr[theDataL.getSizeBytes()],
                         theDataL.getSizeX(), theDataL.getSizeY(),
                         anOutRowBytes);

    const size_t aCopyRows      = stMin(theDataL.getSizeY(), theSrc.getSizeY());
    const size_t aCopyRowBytes  = stMin(theDataL.getSizeX(), srcDataSizeXHalf) * theDataL.getSizePixelBytes();

    // copy row by row
    size_t aRowInc = theSrc.isTopDown() ? 1 : size_t(-1);
    size_t aRowTo  = theSrc.isTopDown() ? 0 : (aCopyRows - 1);
    for(size_t aRowFrom = 0; aRowFrom < aCopyRows; ++aRowFrom, aRowTo += aRowInc) {
        stMemCpy(theDataL.changeData(aRowTo, 0),
                 theSrc.getData(aRowFrom, 0),
                 aCopyRowBytes);
        stMemCpy(theDataR.changeData(aRowTo, 0),
                 theSrc.getData(aRowFrom, srcDataSizeXHalf),
                 aCopyRowBytes);
    }
    return &theDataPtr[2 * theDataL.getSizeBytes()];
}

static GLubyte* readFromOverUnderLR(const StImagePlane& theSrc,
                                    GLubyte*            theDataPtr,
                                    StImagePlane&       theDataL,
                                    StImagePlane&       theDataR) {
    if(theSrc.isNull()) {
        return theDataPtr;
    }

    const size_t srcDataSizeYHalf = theSrc.getSizeY() / 2;
    const size_t anOutRowBytes    = getEvenNumber(theSrc.getSizeX() * theSrc.getSizePixelBytes());
    theDataL.initWrapper(theSrc.getFormat(), theDataPtr,
                         theSrc.getSizeX(), srcDataSizeYHalf,
                         anOutRowBytes);
    theDataR.initWrapper(theSrc.getFormat(), &theDataPtr[theDataL.getSizeBytes()],
                         theDataL.getSizeX(), theDataL.getSizeY(),
                         anOutRowBytes);

    const size_t aCopyRows      = stMin(theDataL.getSizeY(), srcDataSizeYHalf);
    const size_t aCopyRowBytes  = stMin(theDataL.getSizeX(), theSrc.getSizeX()) * theDataL.getSizePixelBytes();

    if(theDataL.getSizeRowBytes() == theSrc.getSizeRowBytes() && theSrc.isTopDown()) {
        // perform fat copy
        stMemCpy(theDataL.changeData(),
                 theSrc.getData(0, 0),
                 aCopyRows * aCopyRowBytes);
        stMemCpy(theDataR.changeData(),
                 theSrc.getData(srcDataSizeYHalf, 0),
                 aCopyRows * aCopyRowBytes);
    } else {
        // check if data is upside-down
        const size_t aRowTop    = theSrc.isTopDown() ? 0 : srcDataSizeYHalf;
        const size_t aRowBottom = theSrc.isTopDown() ? srcDataSizeYHalf : 0;

        // copy row by row
        const size_t aRowInc = theSrc.isTopDown() ? 1 : size_t(-1);
        size_t       aRowTo  = theSrc.isTopDown() ? 0 : (aCopyRows - 1);
        for(size_t aRow = 0; aRow < aCopyRows; ++aRow, aRowTo += aRowInc) {
            stMemCpy(theDataL.changeData(aRowTo, 0),
                     theSrc.getData(aRowTop + aRow, 0),
                     aCopyRowBytes);
        }
        aRowTo = theSrc.isTopDown() ? 0 : (aCopyRows - 1);
        for(size_t aRow = 0; aRow < aCopyRows; ++aRow, aRowTo += aRowInc) {
            stMemCpy(theDataR.changeData(aRowTo, 0),
                     theSrc.getData(aRowBottom + aRow, 0),
                     aCopyRowBytes);
        }
    }
    return &theDataPtr[2 * theDataL.getSizeBytes()];
}


static GLubyte* readFromRowInterlace(const StImagePlane& theSrc,
                                     GLubyte*            theDataPtr,
                                     StImagePlane&       theDataL,
                                     StImagePlane&       theDataR) {
    if(theSrc.isNull()) {
        return theDataPtr;
    }

    const size_t srcDataSizeYHalf = theSrc.getSizeY() / 2;
    const size_t anOutRowBytes = getEvenNumber(theSrc.getSizeX() * theSrc.getSizePixelBytes());
    theDataL.initWrapper(theSrc.getFormat(), theDataPtr,
                         theSrc.getSizeX(), srcDataSizeYHalf,
                         anOutRowBytes);
    theDataR.initWrapper(theSrc.getFormat(), &theDataPtr[theDataL.getSizeBytes()],
                         theDataL.getSizeX(), theDataL.getSizeY(),
                         anOutRowBytes);

    const size_t aCopyRows     = stMin(theDataL.getSizeY(), srcDataSizeYHalf);
    const size_t aCopyRowBytes = stMin(theDataL.getSizeX(), theSrc.getSizeX()) * theDataL.getSizePixelBytes();

    const size_t aSrcRowLeft   = theSrc.isTopDown() ? 0 : 1;
    const size_t aSrcRowRight  = theSrc.isTopDown() ? 1 : 0;

    // prepare iterator for bottom-up source data
    const size_t aRowInc = theSrc.isTopDown() ? 1 : size_t(-1);
    size_t       aRowTo  = theSrc.isTopDown() ? 0 : (aCopyRows - 1);

    // copy row by row
    for(size_t aRowFrom = 0; aRowFrom < aCopyRows; ++aRowFrom, aRowTo += aRowInc) {
        stMemCpy(theDataR.changeData(aRowTo, 0),
                 theSrc.getData(2 * aRowFrom + aSrcRowRight, 0),
                 aCopyRowBytes);
        stMemCpy(theDataL.changeData(aRowTo, 0),
                 theSrc.getData(2 * aRowFrom + aSrcRowLeft, 0),
                 aCopyRowBytes);
    }
    return &theDataPtr[2 * theDataL.getSizeBytes()];
}

static GLubyte* readFromTiled4X(const StImagePlane& theDataSrc,
                                GLubyte*            theDataOutPtr,
                                StImagePlane&       theDataOutL,
                                StImagePlane&       theDataOutR) {
    if(theDataSrc.isNull()) {
        return theDataOutPtr;
    }

    const size_t aDataSizeX = (theDataSrc.getSizeX() / 3) * 2;
    const size_t aDataSizeY = (theDataSrc.getSizeY() / 3) * 2;
    const size_t aDataSizeXHalf = aDataSizeX / 2;

    const size_t anOutRowBytes = getEvenNumber(aDataSizeX * theDataSrc.getSizePixelBytes());
    theDataOutL.initWrapper(theDataSrc.getFormat(), theDataOutPtr,
                            aDataSizeX, aDataSizeY,
                            anOutRowBytes);
    theDataOutR.initWrapper(theDataSrc.getFormat(), &theDataOutPtr[theDataOutL.getSizeBytes()],
                            theDataOutL.getSizeX(), theDataOutL.getSizeY(),
                            anOutRowBytes);

    size_t aCopyRows     = stMin(theDataOutL.getSizeY(), aDataSizeY);
    size_t aCopyRowBytes = stMin(theDataOutL.getSizeX(), aDataSizeX) * theDataOutL.getSizePixelBytes();

    // check if data is upside-down
    size_t aRowSrcTop = theDataSrc.isTopDown() ? 0 : (theDataSrc.getSizeY() - 1);

    // copy Left view (1 big tile at top-left corner)
    const size_t aRowInc = theDataSrc.isTopDown() ? 1 : size_t(-1);
    size_t aRowTo  = 0;
    size_t aRowSrc = aRowSrcTop;
    for(; aRowTo < aCopyRows; ++aRowTo, aRowSrc += aRowInc) {
        stMemCpy(theDataOutL.changeData(aRowTo, 0),
                 theDataSrc.getData(aRowSrc, 0),
                 aCopyRowBytes);
    }

    // copy Right view (first half-width tile at top-right
    aCopyRowBytes = (aDataSizeX / 2) * theDataOutL.getSizePixelBytes();
    aRowTo  = 0;
    aRowSrc = aRowSrcTop;
    for(; aRowTo < aCopyRows; ++aRowTo, aRowSrc += aRowInc) {
        stMemCpy(theDataOutR.changeData(aRowTo, 0),
                 theDataSrc.getData(aRowSrc, aDataSizeX),
                 aCopyRowBytes);
    }

    // copy Right view (first 0.25 tile at bottom-left)
    aCopyRows = aDataSizeY / 2;
    aRowSrcTop = theDataSrc.isTopDown() ? aDataSizeY : (theDataSrc.getSizeY() - aDataSizeY);
    aRowTo  = 0;
    aRowSrc = aRowSrcTop;
    for(; aRowTo < aCopyRows; ++aRowTo, aRowSrc += aRowInc) {
        stMemCpy(theDataOutR.changeData(aRowTo, aDataSizeXHalf),
                 theDataSrc.getData(aRowSrc, 0),
                 aCopyRowBytes);
    }

    // copy Right view (second 0.25 tile at bottom)
    aRowTo  = aCopyRows;
    aRowSrc = aRowSrcTop;
    aCopyRows += aCopyRows;
    for(; aRowTo < aCopyRows; ++aRowTo, aRowSrc += aRowInc) {
        stMemCpy(theDataOutR.changeData(aRowTo, aDataSizeXHalf),
                 theDataSrc.getData(aRowSrc, aDataSizeXHalf),
                 aCopyRowBytes);
    }

    return &theDataOutPtr[2 * theDataOutL.getSizeBytes()];
}

static GLubyte* readFromMono(const StImagePlane& theSrc,
                             GLubyte*            theDataPtr,
                             StImagePlane&       theData) {
    if(theSrc.isNull()) {
        return theDataPtr;
    }

    const size_t anOutRowBytes = getEvenNumber(theSrc.getSizeX() * theSrc.getSizePixelBytes());
    theData.initWrapper(theSrc.getFormat(), theDataPtr,
                        theSrc.getSizeX(), theSrc.getSizeY(),
                        anOutRowBytes);

    if(theData.getSizeRowBytes() == theSrc.getSizeRowBytes() && theSrc.isTopDown()) {
        // perform fat copy
        stMemCpy(theData.changeData(), theSrc.getData(),
                 stMin(theData.getSizeBytes(), theSrc.getSizeBytes()));
    } else {
        const size_t aCopyRows     = stMin(theData.getSizeY(), theSrc.getSizeY());
        const size_t aCopyRowBytes = stMin(theData.getSizeX(), theSrc.getSizeX()) * theData.getSizePixelBytes();
        const size_t aRowInc       = theSrc.isTopDown() ? 1 : size_t(-1);
        size_t       aRowTo        = theSrc.isTopDown() ? 0 : (aCopyRows - 1);
        for(size_t aRowFrom = 0; aRowFrom < aCopyRows; ++aRowFrom, aRowTo += aRowInc) {
            stMemCpy(theData.changeData(aRowTo, 0), theSrc.getData(aRowFrom, 0), aCopyRowBytes);
        }
    }
    return &theDataPtr[theData.getSizeBytes()];
}

/**
 * Compute buffer size to fit image copy
 * with reserve for different source formats.
 */
inline size_t computeBufferSize(const StImage& theData) {
    if(theData.isNull()) {
        return 0;
    }
    size_t aBufferSize = 0;
    for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
        const StImagePlane& aPlane = theData.getPlane(aPlaneId);
        size_t sizeX_4 = getAligned(aPlane.getSizeX(), 4);
        size_t sizeY_4 = getAligned(aPlane.getSizeY(), 4);
        aBufferSize += sizeX_4 * sizeY_4 * aPlane.getSizePixelBytes();
    }
    return aBufferSize;
}

/**
 * Determine packed cubemap format (6:1 or 3:2).
 */
inline bool checkCubeMap(const StImagePlane& thePlane,
                         size_t&             theCoeffX,
                         size_t&             theCoeffY) {
    if(thePlane.isNull()) {
        return true;
    }

    if(theCoeffX == 0) {
        if(thePlane.getSizeX() / 6 == thePlane.getSizeY()) {
            theCoeffX = 6;
            theCoeffY = 1;
            return true;
        } else if(thePlane.getSizeY() / 6 == thePlane.getSizeX()) {
            theCoeffX = 1;
            theCoeffY = 6;
            return true;
        } else if(thePlane.getSizeX() / 3 == thePlane.getSizeY() / 2) {
            theCoeffX = 3;
            theCoeffY = 2;
            return true;
        } else if(thePlane.getSizeX() / 2 == thePlane.getSizeY() / 3) {
            theCoeffX = 2;
            theCoeffY = 3;
            return true;
        }
        return false;
    }
    return thePlane.getSizeX() / theCoeffX == thePlane.getSizeY() / theCoeffY;
}

void StGLTextureData::copyProps(const StImage& theDataL,
                                const StImage& theDataR) {
    myDataPair.setColorModel(theDataL.getColorModel());
    myDataPair.setColorScale(theDataL.getColorScale());
    myDataPair.setPixelRatio(theDataL.getPixelRatio());
    myDataL.setColorModel(theDataL.getColorModel());
    myDataL.setColorScale(theDataL.getColorScale());
    myDataL.setPixelRatio(theDataL.getPixelRatio());
    myDataR.setColorModel(theDataR.isNull() ? theDataL.getColorModel() : theDataR.getColorModel());
    myDataR.setColorScale(theDataR.isNull() ? theDataL.getColorScale() : theDataR.getColorScale());
    myDataR.setPixelRatio(theDataR.isNull() ? theDataL.getPixelRatio() : theDataR.getPixelRatio());
}

inline bool canCopyReference(const StImage& theData) {
    if (theData.isNull()) {
        return true;
    }

    return theData.getBufferCounter().get() != nullptr && theData.isTopDown();
}

void StGLTextureData::updateData(const StGLDeviceCaps& theDeviceCaps,
                                 const StImage& theDataL,
                                 const StImage& theDataR,
                                 const std::shared_ptr<StStereoParams>& theStParams,
                                 const StFormat theFormat,
                                 const StCubemap theCubemap,
                                 const double thePts) {
    // setup new stereo source
    myStParams  = theStParams;
    myPts       = thePts;
    mySrcFormat = theFormat != StFormat_AUTO ? theFormat : StFormat_Mono;

    // reset fill texture state
    myFillRows = myFillFromRow = 0;
    myIsAhbMode  = false;

    // try storing frame into AHardwareBuffer(s) imported as EGLImage(s)
    // (avoids both CPU buffer copy in queue and GL texture upload)
    if (tryUpdateDataAhb(theDeviceCaps, theDataL, theDataR, theCubemap)) {
        validateCubemap(StCubemap_OFF);
        return;
    }

    // try storing frame into persistently-mapped PBO (desktop zero-stall upload)
    if (tryUpdateDataPbo(theDeviceCaps, theDataL, theDataR, theCubemap)) {
        validateCubemap(StCubemap_OFF);
        return;
    }

    if(canCopyReference(theDataL)
    && canCopyReference(theDataR)) {
        bool toCopy = false;
        switch(mySrcFormat) {
            case StFormat_SideBySide_LR:
            case StFormat_SideBySide_RL: {
                if(!theDeviceCaps.hasUnpack) {
                    // slow copying to GPU memory
                    toCopy = true;
                    break;
                }

                reset();
                copyProps(theDataL, theDataR);
                StImage& aDataL = (mySrcFormat == StFormat_SideBySide_LR)
                                ? myDataL : myDataR;
                StImage& aDataR = (mySrcFormat == StFormat_SideBySide_LR)
                                ? myDataR : myDataL;
                myDataPair.initReference(theDataL);
                for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
                    const StImagePlane& aFromPlane = myDataPair.getPlane(aPlaneId);
                    if(aFromPlane.isNull()) {
                        continue;
                    }
                    const size_t aSizeX = aFromPlane.getSizeX() / 2;
                    aDataL.changePlane(aPlaneId).initWrapper(aFromPlane.getFormat(),
                                                             aFromPlane.accessData(0, 0),
                                                             aSizeX, aFromPlane.getSizeY(),
                                                             aFromPlane.getSizeRowBytes());
                    aDataR.changePlane(aPlaneId).initWrapper(aFromPlane.getFormat(),
                                                             aFromPlane.accessData(0, aSizeX),
                                                             aSizeX, aFromPlane.getSizeY(),
                                                             aFromPlane.getSizeRowBytes());
                }
                break;
            }
            case StFormat_TopBottom_LR:
            case StFormat_TopBottom_RL: {
                if(!theDeviceCaps.hasUnpack
                &&  theCubemap != StCubemap_OFF) {
                    // slow copying to GPU memory
                    toCopy = true;
                    break;
                }

                reset();
                copyProps(theDataL, theDataR);
                StImage& aDataL = (mySrcFormat == StFormat_TopBottom_LR)
                                ? myDataL : myDataR;
                StImage& aDataR = (mySrcFormat == StFormat_TopBottom_LR)
                                ? myDataR : myDataL;
                myDataPair.initReference(theDataL);
                for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
                    const StImagePlane& aFromPlane = myDataPair.getPlane(aPlaneId);
                    if(aFromPlane.isNull()) {
                        continue;
                    }
                    const size_t aSizeY = aFromPlane.getSizeY() / 2;
                    aDataL.changePlane(aPlaneId).initWrapper(aFromPlane.getFormat(),
                                                             aFromPlane.accessData(0, 0),
                                                             aFromPlane.getSizeX(), aSizeY,
                                                             aFromPlane.getSizeRowBytes());
                    aDataR.changePlane(aPlaneId).initWrapper(aFromPlane.getFormat(),
                                                             aFromPlane.accessData(aSizeY, 0),
                                                             aFromPlane.getSizeX(), aSizeY,
                                                             aFromPlane.getSizeRowBytes());
                }
                break;
            }
            case StFormat_Rows: {
                if(!theDeviceCaps.hasUnpack) {
                    // slow copying to GPU memory
                    toCopy = true;
                    break;
                }

                reset();
                copyProps(theDataL, theDataR);
                myDataL.setPixelRatio(theDataL.getPixelRatio() * 0.5f);
                myDataR.setPixelRatio(theDataL.getPixelRatio() * 0.5f);
                StImage& aDataL = myDataL;
                StImage& aDataR = myDataR;
                myDataPair.initReference(theDataL);
                for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
                    const StImagePlane& aFromPlane = myDataPair.getPlane(aPlaneId);
                    if(aFromPlane.isNull()) {
                        continue;
                    }
                    const size_t aSizeY = aFromPlane.getSizeY() / 2;
                    aDataL.changePlane(aPlaneId).initWrapper(aFromPlane.getFormat(),
                                                             aFromPlane.accessData(0, 0),
                                                             aFromPlane.getSizeX(), aSizeY,
                                                             aFromPlane.getSizeRowBytes() * 2);
                    aDataR.changePlane(aPlaneId).initWrapper(aFromPlane.getFormat(),
                                                             aFromPlane.accessData(1, 0),
                                                             aFromPlane.getSizeX(), aSizeY,
                                                             aFromPlane.getSizeRowBytes() * 2);
                }
                break;
            }
            case StFormat_Columns:
            case StFormat_Tiled4x: {
                toCopy = true;
                break;
            }
            case StFormat_Mono:
            case StFormat_SeparateFrames:
            case StFormat_FrameSequence:
            case StFormat_AnaglyphRedCyan:
            case StFormat_AnaglyphGreenMagenta:
            case StFormat_AnaglyphYellowBlue:
            case StFormat_AUTO: {
                if(!theDeviceCaps.hasUnpack
                &&  theCubemap != StCubemap_OFF) {
                    // slow copying to GPU memory
                    toCopy = true;
                    break;
                }

                reset();
                copyProps(theDataL, theDataR);
                myDataL.initReference(theDataL);
                myDataR.initReference(theDataR);
                break;
            }
            case StFormat_NB: {
                reset();
                return;
            }
        }

        if(!toCopy) {
            validateCubemap(theCubemap);
            return;
        }
    }

    myDataPair.setBufferCounter(NULL);
    myDataL.setBufferCounter(NULL);
    myDataR.setBufferCounter(NULL);

    // reallocate buffer if needed
    const size_t aNewSizeBytes = computeBufferSize(theDataL) + computeBufferSize(theDataR);
    if(aNewSizeBytes == 0) {
        // invalid data
        myDataPair.nullify();
        myDataL.nullify();
        myDataR.nullify();
        myCubemapFormat = StCubemap_OFF;
        return;
    }

    reAllocate(aNewSizeBytes);
    copyProps(theDataL, theDataR);

    switch(mySrcFormat) {
        case StFormat_SideBySide_LR:
        case StFormat_SideBySide_RL: {
            GLubyte* aDataDispl = myDataPtr;
            for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
                aDataDispl = readFromParallel(theDataL.getPlane(aPlaneId), aDataDispl,
                                              (mySrcFormat == StFormat_SideBySide_LR) ? myDataL.changePlane(aPlaneId) : myDataR.changePlane(aPlaneId),
                                              (mySrcFormat == StFormat_SideBySide_LR) ? myDataR.changePlane(aPlaneId) : myDataL.changePlane(aPlaneId));
            }
            break;
        }
        case StFormat_TopBottom_LR:
        case StFormat_TopBottom_RL: {
            GLubyte* aDataDispl = myDataPtr;
            for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
                aDataDispl = readFromOverUnderLR(theDataL.getPlane(aPlaneId), aDataDispl,
                                                 (mySrcFormat == StFormat_TopBottom_LR) ? myDataL.changePlane(aPlaneId) : myDataR.changePlane(aPlaneId),
                                                 (mySrcFormat == StFormat_TopBottom_LR) ? myDataR.changePlane(aPlaneId) : myDataL.changePlane(aPlaneId));
            }
            break;
        }
        case StFormat_Rows: {
            myDataL.setPixelRatio(theDataL.getPixelRatio() * 0.5f);
            myDataR.setPixelRatio(theDataL.getPixelRatio() * 0.5f);
            GLubyte* aDataDispl = myDataPtr;
            // TODO (Kirill Gavrilov#9) wrong for yuv420p?
            for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
                aDataDispl = readFromRowInterlace(theDataL.getPlane(aPlaneId), aDataDispl,
                                                  myDataL.changePlane(aPlaneId), myDataR.changePlane(aPlaneId));

            }
            break;
        }
        case StFormat_FrameSequence:
        case StFormat_SeparateFrames: {
            myDataR.setColorModel(theDataR.getColorModel());
            myDataR.setPixelRatio(theDataR.getPixelRatio());
            GLubyte* aDataDispl = myDataPtr;
            for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
                aDataDispl = readFromMono(theDataL.getPlane(aPlaneId), aDataDispl, myDataL.changePlane(aPlaneId));
            }
            for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
                aDataDispl = readFromMono(theDataR.getPlane(aPlaneId), aDataDispl, myDataR.changePlane(aPlaneId));
            }
            break;
        }
        case StFormat_Tiled4x: {
            GLubyte* aDataDispl = myDataPtr;
            for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
                aDataDispl = readFromTiled4X(theDataL.getPlane(aPlaneId), aDataDispl,
                                             myDataL.changePlane(aPlaneId), myDataR.changePlane(aPlaneId));
            }
            break;
        }
        case StFormat_AnaglyphRedCyan:
        case StFormat_AnaglyphGreenMagenta:
        case StFormat_AnaglyphYellowBlue:
        case StFormat_Columns: // not supported
        case StFormat_Mono:
        default: {
            GLubyte* aDataDispl = myDataPtr;
            for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
                aDataDispl = readFromMono(theDataL.getPlane(aPlaneId), aDataDispl, myDataL.changePlane(aPlaneId));
            }
            break;
        }
    }
    validateCubemap(theCubemap);
}

void StGLTextureData::validateCubemap(const StCubemap theCubemap) {
    if(theCubemap != StCubemap_Packed
    && theCubemap != StCubemap_PackedEAC) {
        myCubemapFormat = StCubemap_OFF;
        return;
    }

    myCubemapFormat = theCubemap;
    if(theCubemap == StCubemap_PackedEAC) {
        return;
    }

    size_t aCoeffs[2] = {0, 0};
    if(!myDataL.isNull()) {
        for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
            const StImagePlane& aPlane = myDataL.getPlane(aPlaneId);
            if(!checkCubeMap(aPlane, aCoeffs[0], aCoeffs[1])) {
                myCubemapFormat = StCubemap_OFF;
                return;
            }
        }
    }
    if(!myDataR.isNull()) {
        for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
            const StImagePlane& aPlane = myDataR.getPlane(aPlaneId);
            if(!checkCubeMap(aPlane, aCoeffs[0], aCoeffs[1])) {
                myCubemapFormat = StCubemap_OFF;
                return;
            }
        }
    }
}

void StGLTextureData::fillTexture(StGLContext&        theCtx,
                                  StGLFrameTexture&   theFrameTexture,
                                  const StImagePlane& theData) {
    if(!theFrameTexture.isValid() || theData.isNull()) {
        return;
    }

    if(myCubemapFormat != StCubemap_Packed
    && myCubemapFormat != StCubemap_PackedEAC) {
        theFrameTexture.fillPatch(theCtx, theData, GL_TEXTURE_2D, myFillFromRow, myFillFromRow + myFillRows);
        return;
    }

    size_t aCoeffs[2] = {0, 0};
    if(myCubemapFormat == StCubemap_PackedEAC) {
        if(theData.getSizeX() > theData.getSizeY()) {
            aCoeffs[0] = 3;
            aCoeffs[1] = 2;
        } else {
            aCoeffs[0] = 2;
            aCoeffs[1] = 3;
        }
    } else {
        if(!checkCubeMap(theData, aCoeffs[0], aCoeffs[1])) {
            return;
        }
    }

    const size_t aPatchX = theData.getSizeX() / aCoeffs[0];
    const size_t aPatchY = theData.getSizeY() / aCoeffs[1];
    if(aPatchX < 2 || aPatchY < 2) {
        return;
    }

    static const GLenum THE_SIDES_GL[6] = { GL_TEXTURE_CUBE_MAP_POSITIVE_X, GL_TEXTURE_CUBE_MAP_NEGATIVE_X,
                                            GL_TEXTURE_CUBE_MAP_POSITIVE_Y, GL_TEXTURE_CUBE_MAP_NEGATIVE_Y,
                                            GL_TEXTURE_CUBE_MAP_POSITIVE_Z, GL_TEXTURE_CUBE_MAP_NEGATIVE_Z };
    static const GLenum THE_SIDES_EAC32[6] = { GL_TEXTURE_CUBE_MAP_POSITIVE_X, GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, GL_TEXTURE_CUBE_MAP_NEGATIVE_X,
                                               GL_TEXTURE_CUBE_MAP_NEGATIVE_Y, GL_TEXTURE_CUBE_MAP_POSITIVE_Z, GL_TEXTURE_CUBE_MAP_POSITIVE_Y };
    static const GLenum THE_SIDES_EAC23[6] = { GL_TEXTURE_CUBE_MAP_NEGATIVE_X, GL_TEXTURE_CUBE_MAP_POSITIVE_Y,
                                               GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, GL_TEXTURE_CUBE_MAP_POSITIVE_Z,
                                               GL_TEXTURE_CUBE_MAP_POSITIVE_X, GL_TEXTURE_CUBE_MAP_NEGATIVE_Y };

    const GLenum* aTargets = myCubemapFormat == StCubemap_PackedEAC
                           ? (aCoeffs[1] == 3 ? THE_SIDES_EAC23 : THE_SIDES_EAC32)
                           : THE_SIDES_GL;
    for(size_t aTargetIter = 0; aTargetIter < 6; ++aTargetIter) {
        StImagePlane aPlane;
        size_t aTop = 0, aLeft = 0;
        bool toTranspose = false;
        switch(aCoeffs[1]) {
            case 1: { // 6x1
                aLeft = aPatchX * aTargetIter;
                aTop  = 0;
                break;
            }
            case 2: { // 3x2
                if(aTargetIter >= 3) {
                    // second row
                    aLeft = aPatchX * (aTargetIter - 3);
                    aTop  = aPatchY;
                    if(myCubemapFormat == StCubemap_PackedEAC) {
                        toTranspose = true;
                    }
                } else {
                    // first row
                    aLeft = aPatchX * aTargetIter;
                    aTop  = 0;
                }
                break;
            }
            case 3: { // 2x3
                if(aTargetIter >= 4) {
                    // third row
                    aLeft = aPatchX * (aTargetIter - 4);
                    aTop  = aPatchY * 2;
                } else if(aTargetIter >= 2) {
                    // second row
                    aLeft = aPatchX * (aTargetIter - 2);
                    aTop  = aPatchY;
                } else {
                    // first row
                    aLeft = aPatchX * aTargetIter;
                    aTop  = 0;
                }

                if(myCubemapFormat == StCubemap_PackedEAC
                && (aTargetIter % 2) == 0) {
                    toTranspose = true;
                }
                break;
            }
            case 6: { // 1x6
                aLeft = 0;
                aTop  = aPatchY * aTargetIter;
                break;
            }
        }
        if(!aPlane.initWrapper(theData.getFormat(), const_cast<GLubyte* >(theData.getData(aTop, aLeft)),
                               aPatchX, aPatchY, theData.getSizeRowBytes())) {
            ST_DEBUG_LOG("StGLTextureData::fillTexture(). wrapping failure");
            continue;
        }

        StImagePlane* aResPlane = &aPlane;

        // this is too slow without multi-threading
        (void )toTranspose;
        /*if(toTranspose) {
            StImagePlane& aTmpPlane = theCtx.getTmpImagePlane1();
            aTmpPlane.initTransposedCopy(aPlane, aCoeffs[1] != 3);
            aResPlane = &aTmpPlane;
        }

        if(aPatchX != aPatchY) {
            size_t aPatch = stMax(aPatchX, aPatchY);
            StImagePlane& aTmpPlane2 = theCtx.getTmpImagePlane2();
            if(aTmpPlane2.getFormat() != aResPlane->getFormat()
            || aTmpPlane2.getSizeX() != aResPlane->getSizeX()
            || aTmpPlane2.getSizeY() != aResPlane->getSizeY()) {
                aTmpPlane2.initTrash(aResPlane->getFormat(), aPatch, aPatch);
            }
            if(!aTmpPlane2.isNull()) {
                StAVImage::resizePlane(*aResPlane, aTmpPlane2);
                aResPlane = &aTmpPlane2;
            }
        }*/

        theFrameTexture.fillPatch(theCtx, *aResPlane, aTargets[aTargetIter], myFillFromRow, myFillFromRow + myFillRows);
    }
}

void StGLTextureData::setupDataRectangle(const StImagePlane& theImagePlane,
                                         const GLfloat       thePixelRatio,
                                         StGLFrameTexture&   theTextureFrame) {
    if(theImagePlane.isNull() || !theTextureFrame.isValid()) {
        return;
    }

    size_t anImgSizeX = theImagePlane.getSizeX();
    size_t anImgSizeY = theImagePlane.getSizeY();

    StPanorama aPano = StPanorama_OFF;
    size_t aCoeffs[2] = {0, 0};
    if(myCubemapFormat == StCubemap_Packed
    && checkCubeMap(theImagePlane, aCoeffs[0], aCoeffs[1])) {
        anImgSizeX = anImgSizeX / aCoeffs[0];
        anImgSizeY = anImgSizeY / aCoeffs[1];
        switch(aCoeffs[0]) {
            case 1: aPano = StPanorama_Cubemap1_6; break;
            case 3: aPano = StPanorama_Cubemap3_2; break;
            case 6: aPano = StPanorama_Cubemap6_1; break;
        }
    } else if(myCubemapFormat == StCubemap_PackedEAC) {
        if(theImagePlane.getSizeX() > theImagePlane.getSizeY()) {
            aCoeffs[0] = 3;
            aCoeffs[1] = 2;
            aPano = StPanorama_Cubemap3_2ytb;
        } else {
            aCoeffs[0] = 2;
            aCoeffs[1] = 3;
            aPano = StPanorama_Cubemap2_3ytb;
        }
        anImgSizeX = anImgSizeX / aCoeffs[0];
        anImgSizeY = anImgSizeY / aCoeffs[1];
    }

    const GLfloat aSizeXFloat = stMin(GLfloat(anImgSizeX), GLfloat(theTextureFrame.getSizeX()));
    const GLfloat aSizeYFloat = stMin(GLfloat(anImgSizeY), GLfloat(theTextureFrame.getSizeY()));
    StGLVec2 aDataSize (aSizeXFloat / GLfloat(theTextureFrame.getSizeX()),
                        aSizeYFloat / GLfloat(theTextureFrame.getSizeY()));
    if(aDataSize.x() > 1.0f) {
        aDataSize.x() = 1.0f;
    }
    if(aDataSize.y() > 1.0f) {
        aDataSize.y() = 1.0f;
    }
    theTextureFrame.setDataSize(aDataSize);
    theTextureFrame.setDisplayRatio((thePixelRatio * aSizeXFloat) / aSizeYFloat);
    theTextureFrame.setPixelRatio(thePixelRatio);
    theTextureFrame.setPackedPanorama(aPano);
}

void StGLTextureData::setupAttributes(StGLFrameTextures& stFrameTextures, const StImage& theImage) {
    for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
        setupDataRectangle(theImage.getPlane(aPlaneId), theImage.getPixelRatio(), stFrameTextures.getPlane(aPlaneId));
    }
    stFrameTextures.setSource(myStParams);
}

static void prepareTextures(StGLContext&       theCtx,
                            const StImage&     theImage,
                            const StCubemap    theCubemap,
                            StGLFrameTextures& theTextureFrame) {
    GLint anInternalFormat = GL_RGB8;
    theTextureFrame.setColorModel(theImage.getColorModel(),
                                  theImage.getColorScale());
    for(size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
        const StImagePlane& anImgPlane = theImage.getPlane(aPlaneId);
        StGLFrameTexture&   aTexture   = theTextureFrame.getPlane(aPlaneId);
        if(anImgPlane.isNull()) {
            aTexture.release(theCtx);
            continue;
        }

        if(!StGLTexture::getInternalFormat(theCtx, anImgPlane.getFormat(), anInternalFormat)) {
            aTexture.release(theCtx);
            continue;
        }
        GLenum  aTarget = GL_TEXTURE_2D;
        GLsizei aSizeX  = (GLsizei )anImgPlane.getSizeX();
        GLsizei aSizeY  = (GLsizei )anImgPlane.getSizeY();
        if(theCubemap == StCubemap_Packed) {
            size_t aCoeffs[2] = {0, 0};
            if(!checkCubeMap(anImgPlane, aCoeffs[0], aCoeffs[1])) {
                aTexture.release(theCtx);
                continue;
            }
            aTarget = GL_TEXTURE_CUBE_MAP;
            aSizeX  = aSizeX / GLsizei(aCoeffs[0]);
            aSizeY  = aSizeY / GLsizei(aCoeffs[1]);
            if(aSizeX < 1) {
                aTexture.release(theCtx);
                continue;
            }
            aSizeX  = stMax(aSizeX, aSizeY); // cubemap requires squared images
            aSizeY  = stMax(aSizeX, aSizeY);
        } else if(theCubemap == StCubemap_PackedEAC) {
            if(aSizeX > aSizeY) {
                aSizeX /= 3;
                aSizeY /= 2;
            } else {
                aSizeX /= 2;
                aSizeY /= 3;
            }
            aTarget = GL_TEXTURE_CUBE_MAP;
            aSizeX  = stMax(aSizeX, aSizeY); // cubemap requires squared images
            aSizeY  = stMax(aSizeX, aSizeY);
        }
        if(aSizeX < 1) {
            aTexture.release(theCtx);
            continue;
        }
        theTextureFrame.preparePlane(theCtx,
                                     aPlaneId,
                                     aSizeX, aSizeY,
                                     anInternalFormat,
                                     aTarget);
    }
}

bool StGLTextureData::fillTexture(StGLContext&     theCtx,
                                  StGLQuadTexture& theQTexture) {
    // confirm completed PBO uploads across the ring (cheap non-blocking checks)
    checkPboFences(theCtx);

    // zero-copy path - attach AHardwareBuffer-backed EGLImage(s) to GL textures
    if (myIsAhbMode) {
        // mono frame - only LEFT view carries data
        theQTexture.getBack(StGLQuadTexture::RIGHT_TEXTURE).release(theCtx);
        return fillTextureAhb(theCtx, theQTexture.getBack(StGLQuadTexture::LEFT_TEXTURE));
    }

    // setup rows count to be filled per fillTexture()
    if (myFillRows == 0 || myFillFromRow == 0) {
        // prepare textures for new data
        prepareTextures(theCtx, myDataL, myCubemapFormat, theQTexture.getBack(StGLQuadTexture::LEFT_TEXTURE));
        prepareTextures(theCtx, myDataR, myCubemapFormat, theQTexture.getBack(StGLQuadTexture::RIGHT_TEXTURE));

        // remove links to old stereo parameters
        theQTexture.getBack(StGLQuadTexture::LEFT_TEXTURE).setSource(std::shared_ptr<StStereoParams>());
        theQTexture.getBack(StGLQuadTexture::RIGHT_TEXTURE).setSource(std::shared_ptr<StStereoParams>());

        // ensure persistently-mapped PBO exists for this slot (GL thread)
        createPboIfNeeded(theCtx);

        const int aNbRowsL = stMin(int(myDataL.getSizeY()), theQTexture.getBack(StGLQuadTexture::LEFT_TEXTURE).getSizeY());
        const int aNbRowsR = !myDataR.isNull()
                           ? stMin(int(myDataR.getSizeY()), theQTexture.getBack(StGLQuadTexture::RIGHT_TEXTURE).getSizeY())
                           : 0;
        const int aNbMaxRows = stMax(aNbRowsL, aNbRowsR);

        const int aMaxUploadChunkMiB   = myUploadParams->MaxUploadChunkMiB;
        const int aMaxUploadIterations = myUploadParams->MaxUploadIterations;
        int aNbIters = 1;
        if (aMaxUploadChunkMiB > 0 && aMaxUploadIterations > 1) {
            size_t aStride = 0;
            for (int aPlaneIter = 0; aPlaneIter < 4; ++aPlaneIter) {
                const StImagePlane& aPlaneL = myDataL.getPlane(aPlaneIter);
                if (!aPlaneL.isNull()) {
                    // don't use aPlane.getSizeRowBytes() here since it may contain extra padding for side-by-side input
                    aStride += aPlaneL.getSizeX() * aPlaneL.getSizePixelBytes();
                }
                if (!myDataR.isNull()) {
                    const StImagePlane& aPlaneR = myDataR.getPlane(aPlaneIter);
                    if (!aPlaneR.isNull()) {
                        aStride += aPlaneR.getSizeX() * aPlaneR.getSizePixelBytes();
                    }
                }
            }

            const int aNbMaxFrameRows = int((size_t(aMaxUploadChunkMiB) * 1024 * 1024) / aStride);
            aNbIters = stMin(aMaxUploadIterations, aNbMaxRows / aNbMaxFrameRows);
        }
        myFillRows = (aNbIters > 0) ? (aNbMaxRows / aNbIters) : aNbMaxRows;
        if (myCubemapFormat == StCubemap_Packed || myCubemapFormat == StCubemap_PackedEAC) {
            myFillRows = INT_MAX; /// TODO handle cube maps incremental updates specificall
        }
        myFillFromRow = 0;
    }

    // single-call async DMA upload from the mapped PBO
    if (myIsPboMode) {
        return fillTexturePbo(theCtx, theQTexture);
    }

    if (myFillRows == 0) {
        // prevent dead loop
        return true;
    }

    if (theQTexture.getBack(StGLQuadTexture::LEFT_TEXTURE).isValid()) {
        for (size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
            fillTexture(theCtx,
                        theQTexture.getBack(StGLQuadTexture::LEFT_TEXTURE).getPlane(aPlaneId),
                        myDataL.getPlane(aPlaneId));
        }
    }
    if (theQTexture.getBack(StGLQuadTexture::RIGHT_TEXTURE).isValid()) {
        for (size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
            fillTexture(theCtx,
                        theQTexture.getBack(StGLQuadTexture::RIGHT_TEXTURE).getPlane(aPlaneId),
                        myDataR.getPlane(aPlaneId));
        }
    }
    theQTexture.getBack(StGLQuadTexture::LEFT_TEXTURE).unbind(theCtx);

    myFillFromRow += myFillRows;
    if (myFillFromRow >= GLsizei(myDataL.getSizeY())
     && (myDataR.isNull() || myFillFromRow >= GLsizei(myDataR.getSizeY()))) {
        if (!myDataL.isNull() && theQTexture.getBack(StGLQuadTexture::LEFT_TEXTURE).isValid()) {
            setupAttributes(theQTexture.getBack(StGLQuadTexture::LEFT_TEXTURE), myDataL);
        }
        if (!myDataR.isNull() && theQTexture.getBack(StGLQuadTexture::RIGHT_TEXTURE).isValid()) {
            setupAttributes(theQTexture.getBack(StGLQuadTexture::RIGHT_TEXTURE), myDataR);
        }

        if (myStParams.get() != nullptr) {
            myStParams->StereoFormat = mySrcFormat;
        }
        return true;
    } else {
        return false;
    }
}

void StGLTextureData::getCopy(StImage* theDataL,
                              StImage* theDataR) const {
    if (myIsAhbMode) {
        getCopyAhb(theDataL);
        return;
    }
    if (theDataL != nullptr) {
        theDataL->initCopy(myDataL, true);
    }
    if (theDataR != nullptr) {
        theDataR->initCopy(myDataR, true);
    }
}

bool StGLTextureData::tryUpdateDataAhb(const StGLDeviceCaps& theDeviceCaps,
                                       const StImage&        theDataL,
                                       const StImage&        theDataR,
                                       const StCubemap       theCubemap) {
    const StImage::ImgColorModel aColorModel = theDataL.getColorModel();
    if (!theDeviceCaps.hasEGLImageImport
     || !StGLEGLImageFrame::isSupported()
     || theCubemap != StCubemap_OFF // packed cubemap requires special texture setup
     || !theDataR.isNull() // mono frame is expected
     || theDataL.isNull()
     || (aColorModel != StImage::ImgColor_YUV
      && aColorModel != StImage::ImgColor_YUVA
      && aColorModel != StImage::ImgColor_RGBA)) {
        return false;
    }

    // supported layouts:
    //  - planar YUV 8-bit with arbitrary chroma decimation and optional alpha plane
    //    (YUV420P/422P/444P), shaders sample chroma via per-plane sizes;
    //  - packed RGBA (single plane).
    const StImagePlane& aPlane0 = theDataL.getPlane(0);
    size_t      aTexelBytes = 0;
    size_t      aNbPlanes   = 0;
    const StImagePlane* aPlanes[StGLEGLImageFrame::NB_PLANES_MAX] = {};
    if (aPlane0.isNull()) {
        return false;
    }
    switch (aPlane0.getFormat()) {
        case StImagePlane::ImgGray:   aTexelBytes = 1; break;
        case StImagePlane::ImgGray16: aTexelBytes = 2; break;
        case StImagePlane::ImgRGBA:   aTexelBytes = 4; break;
        default: return false;
    }
    if (!theDeviceCaps.isSupportedFormat(aPlane0.getFormat())) {
        return false;
    }
    if (aTexelBytes == 4) {
        // packed RGBA - single plane
        if (!theDataL.getPlane(1).isNull()) {
            return false;
        }
        aPlanes[0] = &aPlane0;
        aNbPlanes  = 1;
    } else {
        // planar YUV - color range must match the component bit depth
        const StImage::ImgColorScale aScale = theDataL.getColorScale();
        if (aTexelBytes == 1) {
            if (aScale != StImage::ImgScale_Full
             && aScale != StImage::ImgScale_Mpeg) {
                return false;
            }
        } else if (aScale != StImage::ImgScale_Full
               && aScale != StImage::ImgScale_Mpeg // 16 bits per component
               && aScale != StImage::ImgScale_Mpeg9
               && aScale != StImage::ImgScale_Jpeg9
               && aScale != StImage::ImgScale_Mpeg10
               && aScale != StImage::ImgScale_Jpeg10) {
            return false;
        }
        const StImagePlane& aPlaneU = theDataL.getPlane(1);
        const StImagePlane& aPlaneV = theDataL.getPlane(2);
        if (aPlaneU.isNull() || aPlaneV.isNull()
         || aPlaneU.getFormat() != aPlane0.getFormat()
         || aPlaneV.getFormat() != aPlane0.getFormat()
         || aPlaneU.getSizeX() != aPlaneV.getSizeX()
         || aPlaneU.getSizeY() != aPlaneV.getSizeY()
         || aPlaneU.getSizeX() > aPlane0.getSizeX()
         || aPlaneU.getSizeY() > aPlane0.getSizeY()) {
            return false;
        }
        aPlanes[0] = &aPlane0;
        aPlanes[1] = &aPlaneU;
        aPlanes[2] = &aPlaneV;
        aNbPlanes  = 3;
        // optional alpha plane (YUVA) of the same format and full size
        const StImagePlane& aPlaneA = theDataL.getPlane(3);
        if (!aPlaneA.isNull()) {
            if (aPlaneA.getFormat() != aPlane0.getFormat()
             || aPlaneA.getSizeX() != aPlane0.getSizeX()
             || aPlaneA.getSizeY() != aPlane0.getSizeY()) {
                return false;
            }
            aPlanes[3] = &aPlaneA;
            aNbPlanes  = 4;
        }
    }

    int aSizesX[StGLEGLImageFrame::NB_PLANES_MAX] = {0, 0, 0, 0};
    int aSizesY[StGLEGLImageFrame::NB_PLANES_MAX] = {0, 0, 0, 0};
    for (size_t aPlaneId = 0; aPlaneId < aNbPlanes; ++aPlaneId) {
        aSizesX[aPlaneId] = int(aPlanes[aPlaneId]->getSizeX());
        aSizesY[aPlaneId] = int(aPlanes[aPlaneId]->getSizeY());
    }
    if (!myAhb.allocate(aSizesX, aSizesY, aNbPlanes, aTexelBytes)) {
        return false;
    }

    // free CPU buffer of the previous frame - data will be stored in myAhb
    reset();

    // copy planes row-by-row honoring strides and orientation
    void* aPtrs[StGLEGLImageFrame::NB_PLANES_MAX] = {};
    if (!myAhb.lockWrite(aPtrs)) {
        return false;
    }
    bool isCopied = true;
    for (size_t aPlaneId = 0; aPlaneId < aNbPlanes && isCopied; ++aPlaneId) {
        const StImagePlane& aSrc  = *aPlanes[aPlaneId];
        GLubyte* aDstBase = (GLubyte* )aPtrs[aPlaneId];
        const size_t aDstStride    = myAhb.getPlaneStrideBytes(aPlaneId);
        const size_t aDstSizeX     = myAhb.getPlaneSizeX(aPlaneId);
        const size_t aDstSizeY     = myAhb.getPlaneSizeY(aPlaneId);
        const size_t aCopyRowBytes = stMin(aSrc.getSizeX(), aDstSizeX) * aTexelBytes;
        if (aDstStride < aCopyRowBytes) {
            isCopied = false;
            break;
        }
        // normalize to top row first (same as CPU copy path)
        const size_t aRowInc = aSrc.isTopDown() ? 1 : size_t(-1);
        size_t aRowTo = aSrc.isTopDown() ? 0 : (aDstSizeY - 1);
        for (size_t aRow = 0; aRow < aDstSizeY; ++aRow, aRowTo += aRowInc) {
            stMemCpy(aDstBase + aRow * aDstStride,
                     aSrc.getData(aRowTo, 0),
                     aCopyRowBytes);
        }
    }
    myAhb.unlock();
    if (!isCopied) {
        return false;
    }

    // import as EGLImage right away - failure means fallback to CPU path
    for (size_t aPlaneId = 0; aPlaneId < aNbPlanes; ++aPlaneId) {
        if (myAhb.getImage(aPlaneId) == nullptr) {
            return false;
        }
    }

    copyProps(theDataL, theDataR);
    myIsAhbMode = true;
    return true;
}

bool StGLTextureData::fillTextureAhb(StGLContext&       theCtx,
                                     StGLFrameTextures& theFrameTextures) {
    const size_t aNbPlanes = myAhb.getNbPlanes();
    if (aNbPlanes == 0) {
        myIsAhbMode = false;
        return false;
    }
    // (re)attach EGLImage(s) to GL textures - back textures may still hold
    // another queue slot's images (texture objects are shared across slots)
    for (size_t aPlaneId = 0; aPlaneId < aNbPlanes; ++aPlaneId) {
        StGLFrameTexture& aTexture = theFrameTextures.getPlane(aPlaneId);
        if (!aTexture.initFromEGLImage(theCtx,
                                       myAhb.getImage(aPlaneId),
                                       GLsizei(myAhb.getPlaneSizeX(aPlaneId)),
                                       GLsizei(myAhb.getPlaneSizeY(aPlaneId)))) {
            // fallback to CPU copy path (myDataL is empty - textures will be released)
            myIsAhbMode = false;
            return false;
        }
    }
    for (size_t aPlaneId = aNbPlanes; aPlaneId < 4; ++aPlaneId) {
        theFrameTextures.getPlane(aPlaneId).release(theCtx);
    }

    theFrameTextures.setColorModel(myDataPair.getColorModel(), myDataPair.getColorScale());
    setupAttributesAhb(theFrameTextures);
    if (myStParams.get() != nullptr) {
        myStParams->StereoFormat = mySrcFormat;
    }
    return true;
}

void StGLTextureData::setupAttributesAhb(StGLFrameTextures& stFrameTextures) {
    for (size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
        StGLFrameTexture& aTexture = stFrameTextures.getPlane(aPlaneId);
        if (!aTexture.isValid()) {
            continue;
        }

        aTexture.setDataSize(StGLVec2(1.0f, 1.0f));
        aTexture.setDisplayRatio((myDataPair.getPixelRatio() * GLfloat(aTexture.getSizeX())) / GLfloat(aTexture.getSizeY()));
        aTexture.setPixelRatio(myDataPair.getPixelRatio());
        aTexture.setPackedPanorama(StPanorama_OFF);
    }
    stFrameTextures.setSource(myStParams);
}

void StGLTextureData::getCopyAhb(StImage* theDataL) const {
    if (theDataL == nullptr || myAhb.getNbPlanes() == 0) {
        return;
    }
    StImagePlane::ImgFormat aPlaneFmt;
    switch (myAhb.getTexelBytes(0)) {
        case 1: aPlaneFmt = StImagePlane::ImgGray; break;
        case 4: aPlaneFmt = StImagePlane::ImgRGBA; break;
        default: return;
    }
    const size_t aNbPlanes = myAhb.getNbPlanes();
    theDataL->nullify();
    for (size_t aPlaneId = 0; aPlaneId < aNbPlanes; ++aPlaneId) {
        if (!theDataL->changePlane(aPlaneId).initTrash(aPlaneFmt,
                                                       myAhb.getPlaneSizeX(aPlaneId),
                                                       myAhb.getPlaneSizeY(aPlaneId))) {
            theDataL->nullify();
            return;
        }
    }
    theDataL->setColorModel(myDataPair.getColorModel());
    theDataL->setColorScale(myDataPair.getColorScale());
    theDataL->setPixelRatio(myDataPair.getPixelRatio());

    void* aPtrs[StGLEGLImageFrame::NB_PLANES_MAX] = {};
    if (!myAhb.lockRead(aPtrs)) {
        theDataL->nullify();
        return;
    }
    for (size_t aPlaneId = 0; aPlaneId < aNbPlanes; ++aPlaneId) {
        const GLubyte* aSrc = (const GLubyte* )aPtrs[aPlaneId];
        const size_t aSrcStride = myAhb.getPlaneStrideBytes(aPlaneId);
        StImagePlane& aDst = theDataL->changePlane(aPlaneId);
        for (size_t aRow = 0; aRow < aDst.getSizeY(); ++aRow) {
            stMemCpy(aDst.changeData(aRow, 0),
                     aSrc + aRow * aSrcStride,
                     aDst.getSizeRowBytes());
        }
    }
    myAhb.unlock();
}

bool StGLTextureData::tryUpdateDataPbo(const StGLDeviceCaps& theDeviceCaps,
                                       const StImage&        theDataL,
                                       const StImage&        theDataR,
                                       const StCubemap       theCubemap) {
#if !defined(GL_ES_VERSION_2_0)
    if (theCubemap != StCubemap_OFF // packed cubemap requires special upload logic
     || !theDeviceCaps.hasPersistentPbo
     || myPboMap == nullptr
     || myIsPboBusy
     || myToResizePbo
     || theDataL.isNull()) {
        return false;
    }

    // compute the required size - planes are packed sequentially with source strides
    const StImage* aSrcViews[2] = {&theDataL, &theDataR};
    const size_t aNbSrcViews = theDataR.isNull() ? 1 : 2;
    size_t aNeedBytes = 0;
    for (size_t aViewId = 0; aViewId < aNbSrcViews; ++aViewId) {
        for (size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
            const StImagePlane& aSrc = aSrcViews[aViewId]->getPlane(aPlaneId);
            if (aSrc.isNull()) {
                continue;
            }
            if (!theDeviceCaps.isSupportedFormat(aSrc.getFormat())) {
                return false;
            }
            aNeedBytes = (aNeedBytes + THE_PBO_PLANE_ALIGN - 1) & ~(THE_PBO_PLANE_ALIGN - 1);
            aNeedBytes += aSrc.getSizeRowBytes() * aSrc.getSizeY();
        }
    }
    if (aNeedBytes == 0) {
        return false;
    }
    if (aNeedBytes > myPboBytes) {
        myToResizePbo = true; // GL thread will (re)create the buffer
        return false;
    }

    // free CPU buffer of the previous frame - data will be stored in the PBO
    reset();
    copyProps(theDataL, theDataR);

    GLubyte* aMap = (GLubyte* )myPboMap.load();
    size_t anOffset = 0;
    StImage* aDstViews[2] = {&myDataL, &myDataR};
    for (size_t aViewId = 0; aViewId < aNbSrcViews; ++aViewId) {
        for (size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
            const StImagePlane& aSrc = aSrcViews[aViewId]->getPlane(aPlaneId);
            if (aSrc.isNull()) {
                continue;
            }
            anOffset = (anOffset + THE_PBO_PLANE_ALIGN - 1) & ~(THE_PBO_PLANE_ALIGN - 1);
            GLubyte* aDst = aMap + anOffset;
            // copy rows normalizing to top row first (same as CPU copy path)
            const size_t aSrcRowBytes = aSrc.getSizeRowBytes();
            const size_t aRows        = aSrc.getSizeY();
            const size_t aRowInc      = aSrc.isTopDown() ? 1 : size_t(-1);
            size_t aRowFrom = aSrc.isTopDown() ? 0 : (aRows - 1);
            for (size_t aRow = 0; aRow < aRows; ++aRow, aRowFrom += aRowInc) {
                stMemCpy(aDst + aRow * aSrcRowBytes,
                         aSrc.getData(aRowFrom, 0),
                         aSrcRowBytes);
            }
            aDstViews[aViewId]->changePlane(aPlaneId).initWrapper(aSrc.getFormat(), aDst,
                                                                  aSrc.getSizeX(), aSrc.getSizeY(),
                                                                  aSrcRowBytes);
            anOffset += aSrcRowBytes * aRows;
        }
    }
    myIsPboMode = true;
    myIsPboBusy = true; // publish only after data has been written
    return true;
#else
    (void)theDeviceCaps, (void)theDataL, (void)theDataR, (void)theCubemap;
    return false;
#endif
}

void StGLTextureData::createPboIfNeeded(StGLContext& theCtx) {
#if !defined(GL_ES_VERSION_2_0)
    if (!theCtx.getDeviceCaps().hasPersistentPbo
     || myIsPboMode
     || myDataL.isNull()
     || myCubemapFormat == StCubemap_Packed
     || myCubemapFormat == StCubemap_PackedEAC) {
        return;
    }
    if (myPboId != 0 && !myToResizePbo) {
        return; // buffer already allocated and fits
    }

    // compute the required size from CPU-stored planes (both views)
    const StImage* aViews[2] = {&myDataL, &myDataR};
    const size_t aNbViews = myDataR.isNull() ? 1 : 2;
    size_t aNeedBytes = 0;
    for (size_t aViewId = 0; aViewId < aNbViews; ++aViewId) {
        for (size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
            const StImagePlane& aPlane = aViews[aViewId]->getPlane(aPlaneId);
            if (aPlane.isNull()) {
                continue;
            }
            aNeedBytes = (aNeedBytes + THE_PBO_PLANE_ALIGN - 1) & ~(THE_PBO_PLANE_ALIGN - 1);
            aNeedBytes += aPlane.getSizeRowBytes() * aPlane.getSizeY();
        }
    }
    if (aNeedBytes == 0) {
        return;
    }

    releasePboOrphans(theCtx);

    if (myPboId != 0) {
        // resize - wait for the pending upload (may block shortly), then recreate
        if (myUploadFence != nullptr) {
            theCtx.core44->glClientWaitSync(myUploadFence, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000ULL);
            theCtx.core44->glDeleteSync(myUploadFence);
            myUploadFence = nullptr;
            myIsPboBusy = false;
        }
        // deleting a mapped buffer implicitly unmaps it (no explicit glUnmapBuffer needed)
        theCtx.core44->glDeleteBuffers(1, &myPboId);
        myPboId = 0;
        myPboMap = nullptr;
        myPboBytes = 0;
    }

    GLuint aNewPboId = 0;
    theCtx.core44->glGenBuffers(1, &aNewPboId);
    theCtx.core44->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, aNewPboId);
    theCtx.core44->glBufferStorage(GL_PIXEL_UNPACK_BUFFER, ptrdiff_t(aNeedBytes), nullptr, THE_PBO_STORAGE_FLAGS);
    GLenum anErr = theCtx.core44->glGetError();
    void* aMap = nullptr;
    if (anErr == GL_NO_ERROR) {
        aMap  = theCtx.core44->glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, ptrdiff_t(aNeedBytes), THE_PBO_MAP_FLAGS);
        anErr = theCtx.core44->glGetError();
    }
    theCtx.core44->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    if (anErr != GL_NO_ERROR || aMap == nullptr) {
        ST_DEBUG_LOG("StGLTextureData - persistently-mapped PBO creation failed");
        theCtx.core44->glDeleteBuffers(1, &aNewPboId);
        return;
    }
    myPboId = aNewPboId;
    myPboMap = aMap;
    myPboBytes = aNeedBytes;
    myToResizePbo = false;
#else
    (void)theCtx;
#endif
}

bool StGLTextureData::fillTexturePbo(StGLContext&     theCtx,
                                     StGLQuadTexture& theQTexture) {
#if !defined(GL_ES_VERSION_2_0)
    GLubyte* aMap = (GLubyte* )myPboMap.load();
    if (aMap == nullptr || myPboId == 0) {
        myIsPboMode = false;
        return false;
    }

    const StImage* aViews[2] = {&myDataL, &myDataR};
    StGLFrameTextures* aTexViews[2] = {&theQTexture.getBack(StGLQuadTexture::LEFT_TEXTURE),
                                       &theQTexture.getBack(StGLQuadTexture::RIGHT_TEXTURE)};
    const size_t aNbViews = myDataR.isNull() ? 1 : 2;

    // record the upload completion fence (covers all reads of the mapped buffer)
    const auto aRecordFence = [this, &theCtx]() {
        if (myUploadFence != nullptr) {
            theCtx.core44->glDeleteSync(myUploadFence);
            myUploadFence = nullptr;
        }

        myUploadFence = theCtx.core44->glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    };

    // issue one async DMA transfer per plane (the pointer is a byte offset while the PBO is bound);
    // on GL error re-issue from host memory, so that the normal path never re-reads the wrappers
    // (video thread may rewrite the PBO as soon as the fence is confirmed)
    for (int aPass = 0; aPass < 2; ++aPass) {
        const bool anUsePbo = (aPass == 0);
        if (anUsePbo) {
            theCtx.core44->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, myPboId);
            theCtx.core44->glFlushMappedBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, ptrdiff_t(myPboBytes.load()));
        }
        theCtx.core44->glGetError(); // clear pending errors to not misattribute them
        for (size_t aViewId = 0; aViewId < aNbViews; ++aViewId) {
            for (size_t aPlaneId = 0; aPlaneId < 4; ++aPlaneId) {
                const StImagePlane& aPlane = aViews[aViewId]->getPlane(aPlaneId);
                StGLFrameTexture& aTexture = aTexViews[aViewId]->getPlane(aPlaneId);
                if (aPlane.isNull()) {
                    aTexture.release(theCtx);
                    continue;
                }
                if (!aTexture.isValid()) {
                    continue;
                }
                aTexture.bind(theCtx);
                GLenum aPixelFormat = GL_RGB;
                GLenum aDataType    = GL_UNSIGNED_BYTE;
                if (!StGLTexture::getDataFormat(theCtx, aPlane, aPixelFormat, aDataType)) {
                    continue;
                }
                const size_t aRowBytes   = aPlane.getSizeRowBytes();
                const size_t aPixelBytes = aPlane.getSizePixelBytes();
                const size_t anOffset    = size_t((const GLubyte* )aPlane.getData(0, 0) - aMap);
                const GLsizei aWidth  = GLsizei(stMin(aPlane.getSizeX(), size_t(aTexture.getSizeX())));
                const GLsizei aHeight = GLsizei(stMin(aPlane.getSizeY(), size_t(aTexture.getSizeY())));
                // batched upload when GL-computed row stride matches the source one
                const size_t anAlignment      = stMin(aPlane.getMaxRowAligment(), size_t(8));
                const size_t aRowBytesAligned = (aRowBytes + anAlignment - 1) & ~(anAlignment - 1);
                if (aRowBytesAligned == aRowBytes) {
                    theCtx.core20fwd->glPixelStorei(GL_UNPACK_ALIGNMENT, GLint(anAlignment));
                    if (theCtx.getDeviceCaps().hasUnpack) {
                        theCtx.core20fwd->glPixelStorei(GL_UNPACK_ROW_LENGTH, GLint(aRowBytes / aPixelBytes));
                    }
                    theCtx.core20fwd->glTexSubImage2D(GL_TEXTURE_2D, 0,
                                                      0, 0,
                                                      aWidth, aHeight,
                                                      aPixelFormat, aDataType,
                                                      anUsePbo
                                                          ? (const GLvoid* )anOffset
                                                          : (const GLvoid* )aPlane.getData(0, 0));
                    if (theCtx.getDeviceCaps().hasUnpack) {
                        theCtx.core20fwd->glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
                    }
                } else {
                    // row-by-row upload for non-aligned strides
                    // (any PBO offset is valid with GL_UNPACK_ALIGNMENT = 1)
                    theCtx.core20fwd->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                    for (GLsizei aRow = 0; aRow < aHeight; ++aRow) {
                        theCtx.core20fwd->glTexSubImage2D(GL_TEXTURE_2D, 0,
                                                          0, aRow,
                                                          aWidth, 1,
                                                          aPixelFormat, aDataType,
                                                          anUsePbo
                                                        ? (const GLvoid* )(anOffset + aRow * aRowBytes)
                                                        : (const GLvoid* )aPlane.getData(aRow, 0));
                    }
                }
            }
        }
        aTexViews[0]->unbind(theCtx);
        if (aNbViews > 1) {
            aTexViews[1]->unbind(theCtx);
        }
        if (anUsePbo) {
            theCtx.core44->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        }
        if (theCtx.core44->glGetError() == GL_NO_ERROR) {
            break;
        }
        if (!anUsePbo) {
            // uploads fail even from host memory - drop the frame;
            // fence keeps myIsPboBusy until pass 0 in-flight DMA completes
            ST_DEBUG_LOG("StGLTextureData - texture upload failure from PBO and host memory, dropping frame");
            aRecordFence();
            reset();
            return true;
        }
        ST_DEBUG_LOG("StGLTextureData - PBO upload failure, re-issuing upload from host memory");
    }

    aRecordFence();
    if (!myDataL.isNull() && theQTexture.getBack(StGLQuadTexture::LEFT_TEXTURE).isValid()) {
        setupAttributes(theQTexture.getBack(StGLQuadTexture::LEFT_TEXTURE), myDataL);
    }
    if (!myDataR.isNull() && theQTexture.getBack(StGLQuadTexture::RIGHT_TEXTURE).isValid()) {
        setupAttributes(theQTexture.getBack(StGLQuadTexture::RIGHT_TEXTURE), myDataR);
    }
    if (myStParams.get() != nullptr) {
        myStParams->StereoFormat = mySrcFormat;
    }
    return true;
#else
    (void)theCtx, (void)theQTexture;
    return false;
#endif
}

void StGLTextureData::checkPboFence(StGLContext& theCtx) {
#if !defined(GL_ES_VERSION_2_0)
    if(myUploadFence == nullptr) {
        myIsPboBusy = false; // no upload pending for this slot
        return;
    }

    const GLenum aRes = theCtx.core44->glClientWaitSync(myUploadFence, 0, 0); // non-blocking check
    if (aRes == GL_ALREADY_SIGNALED
     || aRes == GL_CONDITION_SATISFIED) {
        theCtx.core44->glDeleteSync(myUploadFence);
        myUploadFence = nullptr;
        myIsPboBusy = false;
    }
#else
    (void)theCtx;
#endif
}

void StGLTextureData::checkPboFences(StGLContext& theCtx) {
#if !defined(GL_ES_VERSION_2_0)
    releasePboOrphans(theCtx);
    for (StGLTextureData* anIter = myNext; anIter != nullptr && anIter != this; anIter = anIter->getNext()) {
        anIter->checkPboFence(theCtx);
    }
    checkPboFence(theCtx);
#else
    (void)theCtx;
#endif
}
