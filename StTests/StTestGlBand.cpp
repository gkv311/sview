/**
 * Copyright © 2011-2013 Kirill Gavrilov <kirill@sview.ru>
 *
 * StTests program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * StTests program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public
 * License along with this program.
 * If not, see <http://www.gnu.org/licenses/>.
 */

#include "StTestGlBand.h"

#include <StCore/StWindow.h>

#include <StGL/StGLTexture.h>
#include <StGL/StGLContext.h>
#include <StGLCore/StGLCore44.h>

#include <StStrings/stConsole.h>

#include <StImage/StImagePlane.h>
#include <StTemplates/StHandle.h>

#include <cstring>

namespace {

    static constexpr size_t TEST_ITERATIONS   = 100;
    static constexpr double TEST_ITERATIONS_F = 100.0;

}

void StTestGlBand::testTextureFill(StGLContext&  theCtx,
                                   const GLsizei theFrameSizeX,
                                   const GLsizei theFrameSizeY) {
    StImagePlane anImgPlane;
    if(!anImgPlane.initZero(StImagePlane::ImgRGB, theFrameSizeX, theFrameSizeY)) {
    //if(!anImgPlane.initZero(StImagePlane::ImgRGB, theFrameSizeX, theFrameSizeY, 3 * theFrameSizeX + 512)) {
        st::cout << stostream_text("Fail to initialize RGB image plane...\n");
    }

    StGLTexture aTexture(GL_RGB8);
    if(!aTexture.initTrash(theCtx, theFrameSizeX, theFrameSizeY)) {
        st::cout << stostream_text("Fail to create texture ") << theFrameSizeX << stostream_text(" x ") << theFrameSizeY << stostream_text("\n");
        return;
    }
    st::cout << stostream_text("Fill RGB Texture from frame ") << theFrameSizeX << stostream_text(" x ") << theFrameSizeY << stostream_text("\n");
    myTimer.restart();
    for(size_t anIter = 0; anIter < TEST_ITERATIONS; ++anIter) {
        if(!aTexture.fill(theCtx, anImgPlane)) {
            st::cout << stostream_text("Fail to fill texture...\n");
            aTexture.release(theCtx);
            return;
        }
    }
    double aTimeAllSec = myTimer.getElapsedTimeInSec();
    double aTimeSec = aTimeAllSec / TEST_ITERATIONS_F;
    double aSpeed = (TEST_ITERATIONS_F * anImgPlane.getSizeBytes() / aTimeAllSec) / (1024.0 * 1024.0);
    st::cout << stostream_text("  fill speed:\t") << aSpeed << stostream_text(" MiB/sec\n");
    st::cout << stostream_text("  fill time: \t") << (1000.0 * aTimeSec)  << stostream_text(" msec\n");
    st::cout << stostream_text("  fill FPS:  \t") << (TEST_ITERATIONS_F / aTimeAllSec)  << stostream_text("\n");

    aTexture.release(theCtx);
}

void StTestGlBand::testTextureFillPbo(StGLContext&  theCtx,
                                      const GLsizei theFrameSizeX,
                                      const GLsizei theFrameSizeY) {
#if defined(GL_ES_VERSION_2_0)
    (void )theCtx;
    (void )theFrameSizeX;
    (void )theFrameSizeY;
#else
    if (!theCtx.getDeviceCaps().hasPersistentPbo) {
        st::cout << stostream_text("Fill from persistently-mapped PBO skipped (unsupported by this GL)\n");
        return;
    }

    // GL 3.2 sync objects + GL 4.4 immutable storage entry points
    StImagePlane anImgPlane;
    if (!anImgPlane.initZero(StImagePlane::ImgRGB, theFrameSizeX, theFrameSizeY)) {
        st::cout << stostream_text("Fail to initialize RGB image plane...\n");
        return;
    }
    StGLTexture aTexture(GL_RGB8);
    if (!aTexture.initTrash(theCtx, theFrameSizeX, theFrameSizeY)) {
        st::cout << stostream_text("Fail to create texture ") << theFrameSizeX << stostream_text(" x ") << theFrameSizeY << stostream_text("\n");
        return;
    }

    const GLbitfield aStorageFlags = GL_MAP_READ_BIT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT;
    const GLbitfield aMapFlags = aStorageFlags | GL_MAP_FLUSH_EXPLICIT_BIT;
    const size_t aDataBytes = anImgPlane.getSizeBytes();

    // create the ring of persistently-mapped PBOs
    static constexpr size_t TEST_PBO_RING_SIZE = 4;
    GLuint   aPboIds[TEST_PBO_RING_SIZE]  = {};
    GLubyte* aPboMaps[TEST_PBO_RING_SIZE] = {};
    GLsync aPboFences[TEST_PBO_RING_SIZE] = {};
    size_t aNbCreated = 0;
    for (size_t anIter = 0; anIter < TEST_PBO_RING_SIZE; ++anIter) {
        theCtx.core44->glGenBuffers(1, &aPboIds[anIter]);
        theCtx.core44->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, aPboIds[anIter]);
        theCtx.core44->glBufferStorage(GL_PIXEL_UNPACK_BUFFER, ptrdiff_t(aDataBytes), nullptr, aStorageFlags);
        GLenum anErr = theCtx.core44->glGetError();
        if (anErr == GL_NO_ERROR) {
            aPboMaps[anIter] = (GLubyte* )theCtx.core44->glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, ptrdiff_t(aDataBytes), aMapFlags);
            anErr = theCtx.core44->glGetError();
        }
        if (anErr != GL_NO_ERROR || aPboMaps[anIter] == nullptr) {
            break;
        }
        aNbCreated = anIter + 1;
    }
    theCtx.core44->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    if (aNbCreated == 0) {
        st::cout << stostream_text("Fail to create persistently-mapped PBO\n");
        aTexture.release(theCtx);
        return;
    }

    theCtx.core44->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    aTexture.bind(theCtx);

    // single buffer with fence wait per iteration (synchronized upload)
    st::cout << stostream_text("Fill RGB Texture from mapped PBO (sync) ") << theFrameSizeX << stostream_text(" x ") << theFrameSizeY << stostream_text("\n");
    theCtx.core44->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, aPboIds[0]);
    myTimer.restart();
    for (size_t anIter = 0; anIter < TEST_ITERATIONS; ++anIter) {
        std::memcpy(aPboMaps[0], anImgPlane.getData(0, 0), aDataBytes);
        theCtx.core44->glFlushMappedBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, ptrdiff_t(aDataBytes));
        theCtx.core44->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                                          theFrameSizeX, theFrameSizeY,
                                          GL_RGB, GL_UNSIGNED_BYTE,
                                          (const GLvoid* )0); // offset within the bound PBO
        const GLsync aFence = theCtx.core44->glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        if (aFence != nullptr) {
            // Intel driver raises GL_INVALID_VALUE for GL_SYNC_FLUSH_COMMANDS_BIT -
            // submit the command stream with explicit glFlush() and wait unflagged
            theCtx.core44->glFlush();
            theCtx.core44->glClientWaitSync(aFence, 0, 1000000000ULL);
            theCtx.core44->glDeleteSync(aFence);
        }
    }
    theCtx.core44->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    double aTimeAllSec = myTimer.getElapsedTimeInSec();
    if (theCtx.core44->glGetError() != GL_NO_ERROR) {
        st::cout << stostream_text("GL error during synchronized PBO upload...\n");
    } else {
        double aSpeed = (TEST_ITERATIONS_F * aDataBytes / aTimeAllSec) / (1024.0 * 1024.0);
        st::cout << stostream_text("  fill speed:\t") << aSpeed << stostream_text(" MiB/sec\n");
        st::cout << stostream_text("  fill time: \t") << (1000.0 * aTimeAllSec / TEST_ITERATIONS_F) << stostream_text(" msec\n");
        st::cout << stostream_text("  fill FPS:  \t") << (TEST_ITERATIONS_F / aTimeAllSec) << stostream_text("\n");
    }

    // ring of buffers issued without waiting (uploads overlap with the CPU
    // memcpy of the next frame - the throughput ceiling of the queue ring)
    st::cout << stostream_text("Fill RGB Texture from PBO ring (") << aNbCreated
             << stostream_text(" buffers, async) ") << theFrameSizeX << stostream_text(" x ") << theFrameSizeY << stostream_text("\n");
    myTimer.restart();
    for (size_t anIter = 0; anIter < TEST_ITERATIONS; ++anIter) {
        const size_t aSlotId = anIter % aNbCreated;
        // the slot should be already free - wait for the previous upload if not
        if (aPboFences[aSlotId] != nullptr) {
            theCtx.core44->glFlush();
            theCtx.core44->glClientWaitSync(aPboFences[aSlotId], 0, 1000000000ULL);
            theCtx.core44->glDeleteSync(aPboFences[aSlotId]);
            aPboFences[aSlotId] = nullptr;
        }
        theCtx.core44->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, aPboIds[aSlotId]);
        std::memcpy(aPboMaps[aSlotId], anImgPlane.getData(0, 0), aDataBytes);
        theCtx.core44->glFlushMappedBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, ptrdiff_t(aDataBytes));
        theCtx.core44->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                                          theFrameSizeX, theFrameSizeY,
                                          GL_RGB, GL_UNSIGNED_BYTE,
                                          (const GLvoid* )0);
        aPboFences[aSlotId] = theCtx.core44->glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        theCtx.core44->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    }
    // drain the fences of still in-flight uploads
    theCtx.core44->glFlush();
    for (size_t anIter = 0; anIter < aNbCreated; ++anIter) {
        if (aPboFences[anIter] != nullptr) {
            theCtx.core44->glClientWaitSync(aPboFences[anIter], 0, 1000000000ULL);
            theCtx.core44->glDeleteSync(aPboFences[anIter]);
            aPboFences[anIter] = nullptr;
        }
    }
    aTimeAllSec = myTimer.getElapsedTimeInSec();
    if (theCtx.core44->glGetError() != GL_NO_ERROR) {
        st::cout << stostream_text("GL error during ring PBO upload...\n");
    } else {
        double aSpeed = (TEST_ITERATIONS_F * aDataBytes / aTimeAllSec) / (1024.0 * 1024.0);
        st::cout << stostream_text("  fill speed:\t") << aSpeed << stostream_text(" MiB/sec\n");
        st::cout << stostream_text("  fill time: \t") << (1000.0 * aTimeAllSec / TEST_ITERATIONS_F) << stostream_text(" msec\n");
        st::cout << stostream_text("  fill FPS:  \t") << (TEST_ITERATIONS_F / aTimeAllSec) << stostream_text("\n");
    }

    // deleting mapped buffers implicitly unmaps them
    aTexture.unbind(theCtx);
    theCtx.core44->glDeleteBuffers(GLsizei(TEST_PBO_RING_SIZE), aPboIds);
    aTexture.release(theCtx);
#endif
}

void StTestGlBand::testTextureRead(StGLContext&  theCtx,
                                   const GLsizei theFrameSizeX,
                                   const GLsizei theFrameSizeY) {
#if defined(GL_ES_VERSION_2_0)
    (void )theCtx;
    (void )theFrameSizeX;
    (void )theFrameSizeY;
    return;
#else
    StGLTexture aTexture(GL_RGB8);
    if(!aTexture.initBlack(theCtx, theFrameSizeX, theFrameSizeY)) {
        st::cout << stostream_text("Fail to create texture ") << theFrameSizeX << stostream_text(" x ") << theFrameSizeY << stostream_text("\n");
        return;
    }

    StImagePlane anImgPlane;
    if(!anImgPlane.initTrash(StImagePlane::ImgBGR, theFrameSizeX, theFrameSizeY)) {
        st::cout << stostream_text("Fail to initialize RGB image plane...\n");
    }

    aTexture.bind(theCtx);
    st::cout << stostream_text("Read RGB Texture to frame ") << theFrameSizeX << stostream_text(" x ") << theFrameSizeY << stostream_text("\n");
    myTimer.restart();
    for(size_t anIter = 0; anIter < TEST_ITERATIONS; ++anIter) {
        theCtx.core11fwd->glGetTexImage(GL_TEXTURE_2D, 0, GL_BGR, GL_UNSIGNED_BYTE, anImgPlane.changeData());
    }
    aTexture.unbind(theCtx);
    double aTimeAllSec = myTimer.getElapsedTimeInSec();
    double aTimeSec = aTimeAllSec / TEST_ITERATIONS_F;
    double aSpeed = (TEST_ITERATIONS_F * anImgPlane.getSizeBytes() / aTimeAllSec) / (1024.0 * 1024.0);
    st::cout << stostream_text("  read speed:\t") << aSpeed << stostream_text(" MiB/sec\n");
    st::cout << stostream_text("  read time: \t") << (1000.0 * aTimeSec)  << stostream_text(" msec\n");
    st::cout << stostream_text("  read FPS:  \t") << (TEST_ITERATIONS_F / aTimeAllSec)  << stostream_text("\n");

    aTexture.release(theCtx);
#endif
}

void StTestGlBand::testFrameCopyRAM(const GLsizei theFrameSizeX,
                                    const GLsizei theFrameSizeY) {
    StImagePlane anImgPlaneSrc, anImgPlaneDst;
    if(!anImgPlaneSrc.initTrash(StImagePlane::ImgRGB, theFrameSizeX, theFrameSizeY)
    || !anImgPlaneDst.initTrash(StImagePlane::ImgRGB, theFrameSizeX, theFrameSizeY)) {
        st::cout << stostream_text("Fail to initialize RGB image plane...\n");
        return;
    }

    st::cout << stostream_text("RGB Frame to Frame ") << theFrameSizeX << stostream_text(" x ") << theFrameSizeY << stostream_text(" (RAM)\n");
    myTimer.restart();
    for(size_t anIter = 0; anIter < TEST_ITERATIONS; ++anIter) {
        if(!anImgPlaneDst.fill(anImgPlaneSrc, false)) {
            st::cout << stostream_text("Fail to fill the image plane...\n");
            return;
        }
    }
    double aTimeAllSec = myTimer.getElapsedTimeInSec();
    double aTimeSec = aTimeAllSec / TEST_ITERATIONS_F;
    double aSpeed = (TEST_ITERATIONS_F * anImgPlaneSrc.getSizeBytes() / aTimeAllSec) / (1024.0 * 1024.0);
    st::cout << stostream_text("  fill speed:\t") << aSpeed << stostream_text(" MiB/sec\n");
    st::cout << stostream_text("  fill time: \t") << (1000.0 * aTimeSec)  << stostream_text(" msec\n");
    st::cout << stostream_text("  fill FPS:  \t") << (TEST_ITERATIONS_F / aTimeAllSec)  << stostream_text("\n");
}

void StTestGlBand::perform() {
    // create the window
    StHandle<StWindow> aWin = new StWindow();
    aWin->setPlacement(StRectI_t(256, 768, 256, 768));
    aWin->setTitle("sView - Tests");
    aWin->create();

    // perform tests
    aWin->stglMakeCurrent();
    StGLContext aCtx(true);

    const StGLBoxPx aVPort = aWin->stglViewport(ST_WIN_MASTER);
    aCtx.stglResizeViewport(aVPort);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    aWin->stglSwap();

    // 2x 1080p
    GLsizei aFrameSizeX = 1920;
    GLsizei aFrameSizeY = 1080 * 2;
    testTextureFill(aCtx, aFrameSizeX, aFrameSizeY);
    testTextureFillPbo(aCtx, aFrameSizeX, aFrameSizeY);
    testTextureRead(aCtx, aFrameSizeX, aFrameSizeY);
    testFrameCopyRAM(aFrameSizeX, aFrameSizeY);

    // close the window
    aWin.nullify();
}
