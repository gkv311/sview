/**
 * StCore, window system independent C++ toolkit for writing OpenGL applications.
 * Copyright © 2024-2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#if defined(__linux__) && defined(ST_HAVE_WAYLAND)

#include "StWindowImpl.h"

#include <StStrings/StLogger.h>
#include <StThreads/StProcess.h>
#include <StGL/StGLContext.h>

#include "stvkeyswayland.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdlib.h>
#include <string>
#include <vector>

#include <poll.h>
#include <sys/mman.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <wayland-egl.h>

// generated from xdg-shell.xml by wayland-scanner 1.22.0
#include "xdg-shell-client-protocol.pxx"
// generated from xdg-decoration-unstable-v1.xml by wayland-scanner 1.20.0
#include "xdg-decoration-client-protocol.pxx"

/**
 * Detect the decoration zone at specified position on the frame surface.
 */
static StWlCsdZone stWlCsdHitTest(const StWindowImpl* theWin,
                                  const double        theX,
                                  const double        theY) {
    if (theWin == nullptr || !theWin->myMaster.isCsdFrame) {
        return ST_WL_CSD_NONE;
    }
    const StRectI_t& aRect  = theWin->attribs.IsFullScreen ? theWin->myRectFull : theWin->myRectNorm;
    const int32_t    aTitleH = theWin->attribs.IsFullScreen ? 0 : StWindowImpl::THE_WL_CSD_TITLE_H;
    const int32_t    aBorder = theWin->attribs.IsFullScreen ? 0 : StWindowImpl::THE_WL_CSD_BORDER;
    const int32_t aW = aRect.width()  + 2 * aBorder;
    const int32_t aH = aTitleH + aRect.height() + aBorder;
    const int32_t aX = (int32_t )theX;
    const int32_t aY = (int32_t )theY;
    if (aX < 0 || aY < 0 || aX >= aW || aY >= aH) {
        return ST_WL_CSD_NONE;
    }
    if (aY < aTitleH) {
        // the topmost strip of the title bar resizes the window like the borders
        if (aY < aBorder) {
            if (aX < aBorder) {
                return ST_WL_CSD_TL;
            } else if (aX >= aW - aBorder) {
                return ST_WL_CSD_TR;
            }
            return ST_WL_CSD_T;
        }
        // three square buttons at the right edge: [minimize][maximize][close]
        if (aX >= aW - aTitleH) {
            return ST_WL_CSD_CLOSE;
        } else if (aX >= aW - 2 * aTitleH && aW >= 2 * aTitleH) {
            return ST_WL_CSD_MAX;
        } else if (aX >= aW - 3 * aTitleH && aW >= 3 * aTitleH) {
            return ST_WL_CSD_MIN;
        }
        return ST_WL_CSD_TITLE;
    }
    const bool toLeft  = aX < aBorder;
    const bool toRight = aX >= aW - aBorder;
    if (aY >= aH - aBorder) {
        if (toLeft) {
            return ST_WL_CSD_BL;
        } else if (toRight) {
            return ST_WL_CSD_BR;
        }
        return ST_WL_CSD_B;
    }
    if (toLeft) {
        return ST_WL_CSD_L;
    } else if (toRight) {
        return ST_WL_CSD_R;
    }
    return ST_WL_CSD_NONE;
}

/**
 * @return system cursor theme name for the decoration zone.
 */
static const char* stWlCsdCursorName(StWlCsdZone theZone) {
    switch (theZone) {
        case ST_WL_CSD_L:  return "left_side";
        case ST_WL_CSD_R:  return "right_side";
        case ST_WL_CSD_B:  return "bottom_side";
        case ST_WL_CSD_BL: return "bottom_left_corner";
        case ST_WL_CSD_BR: return "bottom_right_corner";
        case ST_WL_CSD_T:  return "top_side";
        case ST_WL_CSD_TL: return "top_left_corner";
        case ST_WL_CSD_TR: return "top_right_corner";
        default:           return "left_ptr";
    }
}

/**
 * @return XDG toplevel resize edge for the decoration zone.
 */
static xdg_toplevel_resize_edge stWlCsdZone2Edge(StWlCsdZone theZone) {
    switch (theZone) {
        case ST_WL_CSD_L:  return XDG_TOPLEVEL_RESIZE_EDGE_LEFT;
        case ST_WL_CSD_R:  return XDG_TOPLEVEL_RESIZE_EDGE_RIGHT;
        case ST_WL_CSD_B:  return XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM;
        case ST_WL_CSD_BL: return XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT;
        case ST_WL_CSD_BR: return XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT;
        case ST_WL_CSD_T:  return XDG_TOPLEVEL_RESIZE_EDGE_TOP;
        case ST_WL_CSD_TL: return XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT;
        case ST_WL_CSD_TR: return XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT;
        default:           return XDG_TOPLEVEL_RESIZE_EDGE_NONE;
    }
}

/**
 * Request un-maximizing the toplevel.
 * The windowed dimensions are restored client-side on the pending configure
 * (some compositors answer it with a 0x0 size forgetting the restore geometry).
 */
static void stWlCsdUnmaximize(StWindowImpl* theWin,
                              xdg_toplevel* theTop) {
    theWin->myWlUnmaxPending = true;
    xdg_toplevel_unset_maximized(theTop);
    wl_surface_commit(theWin->myMaster.hWlSurface.get());
}

/**
 * Toggle the toplevel maximization state.
 */
static void stWlCsdToggleMaximized(StWindowImpl* theWin,
                                   xdg_toplevel* theTop) {
    if (theWin->myWlCsd.IsMaximized) {
        stWlCsdUnmaximize(theWin, theTop);
    } else {
        xdg_toplevel_set_maximized(theTop);
        wl_surface_commit(theWin->myMaster.hWlSurface.get());
    }
}

// max pointer movement between clicks for double-click and for drag threshold initiating
static constexpr double THE_WL_CSD_DBLCLICK_DIST = 4.0;

/**
 * Handle pointer button on the CSD frame surface
 * (window buttons, title bar dragging, resize borders).
 */
static void stWlCsdHandleButton(StWindowImpl*  theWin,
                                const uint32_t theSerial,
                                const uint32_t theTime,
                                const uint32_t theButton,
                                const uint32_t theState) {
    if (theButton != BTN_LEFT) {
        return;
    }
    if (theState != WL_POINTER_BUTTON_STATE_PRESSED) {
        // the interactive move is initiated by the pointer motion while the button is held
        theWin->myWlCsd.IsMovePending = false;
        return;
    }
    xdg_toplevel* aTop = theWin->myMaster.hXdgTop.get();
    wl_seat*      aSeat = theWin->myMaster.stWlDisplay->getWlSeat();
    if (aTop == nullptr || aSeat == nullptr) {
        return;
    }
    const StWlCsdZone aZone = stWlCsdHitTest(theWin, theWin->myWlCsd.FramePtX, theWin->myWlCsd.FramePtY);
    switch (aZone) {
        case ST_WL_CSD_CLOSE: {
            // close button has no dedicated protocol request - emit the close event
            theWin->myStEvent.Type       = stEvent_Close;
            theWin->myStEvent.Close.Time = theWin->getEventTime(theTime);
            theWin->signals.onClose->emit(theWin->myStEvent.Close);
            break;
        }
        case ST_WL_CSD_TITLE: {
            constexpr uint32_t THE_WL_CSD_DBLCLICK_MS = 400;
            theWin->myWlCsd.IsMovePending = false;
            const double aDx = std::abs(theWin->myWlCsd.FramePtX - theWin->myWlCsd.LastClickX);
            const double aDy = std::abs(theWin->myWlCsd.FramePtY - theWin->myWlCsd.LastClickY);
            if (theWin->myWlCsd.LastClickMs != 0
             && theTime - theWin->myWlCsd.LastClickMs < THE_WL_CSD_DBLCLICK_MS
             && aDx < THE_WL_CSD_DBLCLICK_DIST && aDy < THE_WL_CSD_DBLCLICK_DIST) {
                // toggle maximization on the double click
                stWlCsdToggleMaximized(theWin, aTop);
                theWin->myWlCsd.LastClickMs = 0;
            } else {
                if (theWin->myWlCsd.IsMaximized) {
                    // postpone the interactive move until the pointer motion exceeds distance threshold,
                    // some compositors react to this request immediately, breaking the double-click detection
                    theWin->myWlCsd.MoveSerial = theSerial;
                    theWin->myWlCsd.MovePtX    = theWin->myWlCsd.FramePtX;
                    theWin->myWlCsd.MovePtY    = theWin->myWlCsd.FramePtY;
                    theWin->myWlCsd.IsMovePending = true;
                } else {
                    xdg_toplevel_move(aTop, aSeat, theSerial);
                }
                theWin->myWlCsd.LastClickMs = theTime;
                theWin->myWlCsd.LastClickX = theWin->myWlCsd.FramePtX;
                theWin->myWlCsd.LastClickY = theWin->myWlCsd.FramePtY;
            }
            break;
        }
        case ST_WL_CSD_MIN: {
            xdg_toplevel_set_minimized(aTop);
            break;
        }
        case ST_WL_CSD_MAX: {
            stWlCsdToggleMaximized(theWin, aTop);
            break;
        }
        case ST_WL_CSD_L:
        case ST_WL_CSD_R:
        case ST_WL_CSD_B:
        case ST_WL_CSD_BL:
        case ST_WL_CSD_BR:
        case ST_WL_CSD_T:
        case ST_WL_CSD_TL:
        case ST_WL_CSD_TR: {
            if (!theWin->myWlCsd.IsMaximized
             && !theWin->attribs.IsFullScreen) {
                xdg_toplevel_resize(aTop, aSeat, theSerial, stWlCsdZone2Edge(aZone));
            }
            break;
        }
        default:
            break;
    }
}

/**
 * Update the hovered window button and redraw the decorations on change.
 */
static void stWlCsdSetHover(StWindowImpl* theWin,
                            const int     theBtnZone) {
    if (theWin->myWlCsd.HoverBtn == theBtnZone) {
        return;
    }
    const int anOldBtn = theWin->myWlCsd.HoverBtn;
    theWin->myWlCsd.HoverBtn = theBtnZone;
    // only the window buttons have a visual hover state within the decorations;
    // transitions between resize zones would commit a pixel-identical frame
    // making it blink on some compositors
    const bool isBtn  = (theBtnZone == ST_WL_CSD_MIN
                      || theBtnZone == ST_WL_CSD_MAX
                      || theBtnZone == ST_WL_CSD_CLOSE);
    const bool wasBtn = (anOldBtn == ST_WL_CSD_MIN
                      || anOldBtn == ST_WL_CSD_MAX
                      || anOldBtn == ST_WL_CSD_CLOSE);
    if ((isBtn || wasBtn)
     && theWin->myMaster.isMapped
     && !theWin->attribs.IsFullScreen) {
        // skipped while fullscreen - the decorations collapse to 0 there,
        // while myRectNorm still holds the windowed size, so a redraw would commit
        // a buffer failing the compositor size check for the maximized state
        theWin->wlCsdDrawFrame(theWin->myMaster, theWin->myRectNorm.width(), theWin->myRectNorm.height());
    }
}

void StWindowImpl::wlConvertRectToBacking(StGLBoxPx& theRect,
                                        const int  theWinId) const {
    int32_t aScale = 1;
    if (theWinId == ST_WIN_SLAVE && myTiledCfg == TiledCfg_Separate) {
        aScale = (int32_t )myMonitors[myMonSlave.idSlave].getScale();
    } else {
        aScale = (int32_t )myMonitors[myWinOnMonitorId].getScale();
    }
    if (aScale > 1) {
        theRect.x()      *= aScale;
        theRect.y()      *= aScale;
        theRect.width()  *= aScale;
        theRect.height() *= aScale;
    }
}

/**
 * Read the whole content of the pipe (with timeout) into a string.
 */
static bool stWlReadPipe(int          theReadFd,
                         std::string& theData,
                         int          theTimeoutMs) {
    for (int anAttempt = 0; anAttempt < theTimeoutMs / 100; ++anAttempt) {
        pollfd aPfd = { theReadFd, POLLIN, 0 };
        const int aRes = ::poll(&aPfd, 1, 100);
        if (aRes > 0 && (aPfd.revents & POLLIN) != 0) {
            char aBuffer[4096];
            const ssize_t aRead = ::read(theReadFd, aBuffer, sizeof(aBuffer));
            if (aRead > 0) {
                theData.append(aBuffer, (size_t )aRead);
            } else if (aRead == 0) {
                return true; // EOF
            } else if (errno != EINTR) {
                return false;
            }
        } else if (aRes < 0 && errno != EINTR) {
            return false;
        }
    }
    return !theData.empty(); // timed out with something received
}

/**
 * Parse uri-list / plain text content into file list
 * (the same logic as XDND selection parsing in the Xlib backend)
 * and emit stEvent_FileDrop.
 */
static void stWlEmitFileDrop(StWindowImpl* theWin,
                             const char*   theData,
                             const double  theTime) {
    std::vector<StString> aPaths;
    const char* aCharFrom      = theData;
    size_t      aCharFromIndex = 0;
    for (StUtf8Iter aCharIter(aCharFrom);; ++aCharIter) {
        // cut filenames separated with CR/LF
        if (*aCharIter == 0
         || *aCharIter == stUtf32_t('\n')
         || *aCharIter == stUtf32_t(13)) {
            size_t aLen = aCharIter.getIndex() - aCharFromIndex;
            if (aLen > 7 && ::strncmp(aCharFrom, "file://", 7) == 0) {
                aCharFrom += 7;
                aLen      -= 7;
            }

            StString aData(aCharFrom, aLen);
            StString aFile;
            aFile.fromUrl(aData);
            if (!aFile.isEmpty()) {
                aPaths.push_back(aFile);
            }

            aCharFromIndex = aCharIter.getIndex() + 1;
            aCharFrom      = aCharIter.getBufferHere() + 1;
            if (*aCharIter == 0) {
                break;
            }
        }
    }

    std::vector<const char*> aDndList;
    for (std::vector<StString>::const_iterator aFileIter = aPaths.begin(); aFileIter != aPaths.end(); ++aFileIter) {
        aDndList.push_back(aFileIter->toCString());
    }
    if (!aDndList.empty()) {
        theWin->myStEvent.Type = stEvent_FileDrop;
        theWin->myStEvent.DNDrop.Time = theTime;
        theWin->myStEvent.DNDrop.NbFiles = aDndList.size();
        theWin->myStEvent.DNDrop.Files   = &aDndList[0];
        theWin->signals.onFileDrop->emit(theWin->myStEvent.DNDrop);
    }
}

/**
 * Update cached mouse position and detect double click on movement.
 */
static void stWlUpdateMousePos(StWindowImpl* theWin,
                               const double  theX,
                               const double  theY) {
    // convert surface-local coordinates into master window normalized coordinates,
    // the same way as Xlib path (correctTiledCursor() + normalization by window rect)
    const StRectI_t& aWinRect = theWin->attribs.IsFullScreen ? theWin->myRectFull : theWin->myRectNorm;
    double aPosX = theX;
    double aPosY = theY;
    switch (theWin->myTiledCfg) {
        case StWindowImpl::TiledCfg_SlaveMasterX: aPosX -= aWinRect.width();  break;
        case StWindowImpl::TiledCfg_SlaveMasterY: aPosY -= aWinRect.height(); break;
        default: break;
    }
    StPointD_t aNewPt(aPosX / double(aWinRect.width()),
                      aPosY / double(aWinRect.height()));
    StPointD_t aDspl = aNewPt - theWin->myMousePt;
    if (std::abs(aDspl.x()) >= 0.0008
     || std::abs(aDspl.y()) >= 0.0008) {
        theWin->myIsMouseMoved = true;
        theWin->checkDoubleClick(aNewPt);
    }
    theWin->myMousePt = aNewPt;
}

/**
 * Convert surface-local coordinates into master window normalized coordinates
 * (the same way as stWlUpdateMousePos()).
 */
static StPointD_t stWlTouchNormalizedPos(StWindowImpl* theWin,
                                         const double  theX,
                                         const double  theY) {
    const StRectI_t& aWinRect = theWin->attribs.IsFullScreen ? theWin->myRectFull : theWin->myRectNorm;
    double aPosX = theX;
    double aPosY = theY;
    switch (theWin->myTiledCfg) {
        case StWindowImpl::TiledCfg_SlaveMasterX: aPosX -= aWinRect.width();  break;
        case StWindowImpl::TiledCfg_SlaveMasterY: aPosY -= aWinRect.height(); break;
        default: break;
    }
    return StPointD_t(aPosX / double(aWinRect.width()),
                      aPosY / double(aWinRect.height()));
}

/**
 * xdg_surface configure listener - ack the configure
 * and request window position update.
 */
static const xdg_surface_listener THE_XDG_SURFACE_LISTENER = {
    .configure = [](void* theData, xdg_surface* theXdgSurface, uint32_t theSerial) {
        StWindowImpl* aThis = (StWindowImpl* )theData;
        if (aThis->myMaster.hXdgSurface.get() == theXdgSurface
         || aThis->mySlave.hXdgSurface.get() == theXdgSurface) {
            xdg_surface_ack_configure(theXdgSurface, theSerial);
            aThis->myIsUpdated = true;
            if (aThis->myWlUnfsPending && !aThis->attribs.IsFullScreen) {
                aThis->myWlUnfsPending = false;
                aThis->myWlUnfsRestore = true;
            }
        }
    }
};

/**
 * xdg_toplevel listener - apply requested window size
 * and handle the close request.
 */
static const xdg_toplevel_listener THE_XDG_TOPLEVEL_LISTENER = {
    .configure = [](void* theData, xdg_toplevel* theToplevel, int32_t theW, int32_t theH, wl_array* theStates) {
        StWindowImpl* aThis = (StWindowImpl* )theData;
        if (aThis->myMaster.hXdgTop.get() != theToplevel) {
            return; // the slave window has no special handling
        }
        const bool aWasActive = aThis->myWlCsd.IsActive;
        const bool aWasMaximized = aThis->myWlCsd.IsMaximized;
        bool aNewMaximized = false;
        bool aNewFullscreen = false;
        aThis->myWlCsd.IsActive = false;
        const uint32_t* aState = (const uint32_t* )theStates->data;
        for (size_t aNbStates = theStates->size / sizeof(uint32_t); aNbStates != 0; --aNbStates, ++aState) {
            if (*aState == XDG_TOPLEVEL_STATE_MAXIMIZED) {
                aNewMaximized = true;
            } else if (*aState == XDG_TOPLEVEL_STATE_FULLSCREEN) {
                aNewFullscreen = true;
            } else if (*aState == XDG_TOPLEVEL_STATE_ACTIVATED) {
                aThis->myWlCsd.IsActive = true;
            }
        }
        if (aWasMaximized && !aNewMaximized
         && theW == 0 && theH == 0
         && !aThis->myWlUnmaxPending) {
            // some composers re-send the toplevel state on (re)activation without
            // the MAXIMIZED flag while the window actually stays maximized
            // (no size change either) - keep the maximized flag in this case
            aNewMaximized = true;
        }
        aThis->myWlCsd.IsMaximized = aNewMaximized;
        ST_DEBUG_LOG("WL: configure " + StString(theW) + "x" + StString(theH)
                  + " fs=" + StString(aNewFullscreen ? 1 : 0)
                  + " max=" + StString(aNewMaximized ? 1 : 0)
                  + " act=" + StString(aThis->myWlCsd.IsActive ? 1 : 0)
                  + " appFs=" + StString(aThis->attribs.IsFullScreen ? 1 : 0)
                  + " unfsPending=" + StString(aThis->myWlUnfsPending ? 1 : 0)
                  + " unfsRestore=" + StString(aThis->myWlUnfsRestore ? 1 : 0));
        if (aThis->myWlCsd.IsMaximized && !aWasMaximized
         && !aThis->attribs.IsFullScreen) {
            // entering maximized state - remember the windowed geometry for restoring,
            // as the compositor may send no restore geometry back on unmaximize
            aThis->myWlRectPreMax = aThis->myRectNorm;
        }
        if (aThis->myWlUnmaxPending) {
            aThis->myWlUnmaxPending = false;
            if (!aThis->attribs.IsFullScreen
             && theW == 0 && theH == 0) {
                // compositor requested unmaximize without the restored geometry, restore the windowed size client-side
                aThis->myWlCsd.IsMaximized = false;
                aThis->myRectNorm = aThis->myWlRectPreMax;
                aThis->myIsUpdated = true;
            }
        }
        // fullscreen state diagnostics - the Wayland protocol gives the client no window position feedback,
        // so size and state flags are the only observable misbehavior indicators
        aThis->myWlFsState = aNewFullscreen;
        if (aThis->attribs.IsFullScreen != aNewFullscreen) {
            ST_ERROR_LOG("WL: fullscreen state mismatch, requested=" + StString(aThis->attribs.IsFullScreen)
                       + ", reported=" + StString(aNewFullscreen)
                       + " (configure " + StString(theW) + "x" + StString(theH) + ")");
        } else if (aNewFullscreen
                && theW != 0 && theH != 0
                && (theW != aThis->myMonitors[aThis->myWinOnMonitorId].getVRect().width()
                 || theH != aThis->myMonitors[aThis->myWinOnMonitorId].getVRect().height())) {
            ST_ERROR_LOG("WL: fullscreen configure size " + StString(theW) + "x" + StString(theH)
                       + " differs from the monitor rect "
                       + StString(aThis->myMonitors[aThis->myWinOnMonitorId].getVRect().width()) + "x"
                       + StString(aThis->myMonitors[aThis->myWinOnMonitorId].getVRect().height()));
        }
        // fullscreen exit race: attribs.IsFullScreen is cleared before the compositor
        // applies unset_fullscreen, so a configure racing the exit may still report
        // the fullscreen size - keep the client-side myRectNorm (restore/activation
        // configures on WSLg rdprail are 0x0 and cannot correct an adopted corruption)
        if (theW != 0 && theH != 0
         && !aThis->attribs.IsFullScreen
         && !aThis->myWlUnfsPending) {
            int32_t aContentW = theW;
            int32_t aContentH = theH;
            if (aThis->myMaster.isCsdFrame) {
                // the compositor configures the whole window including the CSD frame,
                // while myRectNorm describes the GL content area within it
                aContentW -= 2 * StWindowImpl::THE_WL_CSD_BORDER;
                aContentH -= StWindowImpl::THE_WL_CSD_TITLE_H + StWindowImpl::THE_WL_CSD_BORDER;
            }
            ST_DEBUG_LOG("WL: adopt windowed configure size " + StString(theW) + "x" + StString(theH)
                      + " as content " + StString(aContentW) + "x" + StString(aContentH));
            aThis->myRectNorm.right()  = aThis->myRectNorm.left() + aContentW;
            aThis->myRectNorm.bottom() = aThis->myRectNorm.top()  + aContentH;
            aThis->myIsUpdated = true;
        } else if (aNewFullscreen
                && aThis->myTiledCfg == StWindowImpl::TiledCfg_Separate
                && aThis->attribs.Split == StWinSlave_splitOff) {
            // plain fullscreen - adopt compositor-provided geometry instead of client-computed monitor rect:
            // compositor geometry is authoritative, and committing a resized buffer before
            // compositor applies fullscreen state breaks window placement with client-side decorations;
            // buffer is resized by updateWindowPos() once the configure is acked
            if (theW != 0 && theH != 0) {
                // no CSD margins to subtract - they collapse to 0 in fullscreen (no decorations),
                // so the configured size is the content size itself;
                // committing a smaller buffer fails the compositor size check when the configure
                // also carries the maximized state
                if (theW != aThis->myRectFull.width()
                 || theH != aThis->myRectFull.height()) {
                    ST_DEBUG_LOG("WL: adopt fullscreen configure size " + StString(theW) + "x" + StString(theH)
                              + " instead of client-computed " + StString(aThis->myRectFull.width()) + "x"
                              + StString(aThis->myRectFull.height()));
                    aThis->myRectFull.right()  = aThis->myRectFull.left() + theW;
                    aThis->myRectFull.bottom() = aThis->myRectFull.top()  + theH;
                }
            }
            aThis->myIsUpdated = true;
        }
        if (aThis->myMaster.isCsdFrame
         && aThis->myMaster.isMapped
         && !aThis->attribs.IsFullScreen
         && aThis->myWlCsd.IsActive != aWasActive) {
            // reflect the active/inactive state in the decorations;
            // skipped while fullscreen - the decorations collapse to 0 there,
            // while myRectNorm still holds the windowed size, so a redraw would commit
            // a buffer failing the compositor size check for the maximized state
            aThis->wlCsdDrawFrame(aThis->myMaster, aThis->myRectNorm.width(), aThis->myRectNorm.height());
        }
    },
    .close = [](void* theData, xdg_toplevel* ) {
        StWindowImpl* aThis = (StWindowImpl* )theData;
        aThis->myStEvent.Type       = stEvent_Close;
        aThis->myStEvent.Close.Time = aThis->getEventTime();
        aThis->signals.onClose->emit(aThis->myStEvent.Close);
    },
    .configure_bounds = [](void* , xdg_toplevel* , int32_t , int32_t ) {},
    .wm_capabilities  = [](void* , xdg_toplevel* , wl_array* ) {},
};

/**
 * wl_data_offer listener - track supported mime-types
 * for clipboard selection and drag-and-drop offers.
 */
static const wl_data_offer_listener THE_WL_DATA_OFFER_LISTENER = {
    .offer = [](void* theData, wl_data_offer* , const char* theMimeType) {
        StWindowImpl* aThis = (StWindowImpl* )theData;
        if (::strcmp(theMimeType, "text/uri-list") == 0) {
            aThis->myWlDndMime = theMimeType;
        } else if (::strcmp(theMimeType, "text/plain;charset=utf-8") == 0) {
            aThis->myWlSelMime = theMimeType;
        } else if (::strcmp(theMimeType, "text/plain") == 0
               && aThis->myWlSelMime.isEmpty()) {
            aThis->myWlSelMime = theMimeType;
        }
    },
    .source_actions = [](void* , wl_data_offer* , uint32_t ) {},
    .action         = [](void* , wl_data_offer* , uint32_t ) {},
};

/**
 * wl_data_device listener - handle drag-and-drop and clipboard selection offers.
 */
static const wl_data_device_listener THE_WL_DATA_DEVICE_LISTENER = {
    .data_offer = [](void* theData, wl_data_device* , wl_data_offer* theOffer) {
        StWindowImpl* aThis = (StWindowImpl* )theData;
        // mime-types are not known yet
        aThis->myWlDndMime = "";
        aThis->myWlSelMime = "";
        wl_data_offer_add_listener(theOffer, &THE_WL_DATA_OFFER_LISTENER, aThis);
    },
    .enter = [](void* theData, wl_data_device* , uint32_t theSerial, wl_surface* ,
                wl_fixed_t , wl_fixed_t , wl_data_offer* theOffer) {
        StWindowImpl* aThis = (StWindowImpl* )theData;
        aThis->myWlDndOffer = theOffer;
        if (theOffer != nullptr) {
            if (!aThis->myWlDndMime.isEmpty()) {
                wl_data_offer_accept(theOffer, theSerial, aThis->myWlDndMime.toCString());
            } else {
                wl_data_offer_accept(theOffer, theSerial, NULL); // refuse unsupported content
            }
            if (aThis->myWlDataDevVer >= 3) {
                wl_data_offer_set_actions(theOffer,
                                          WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY,
                                          WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
            }
        }
    },
    .leave = [](void* theData, wl_data_device* ) {
        StWindowImpl* aThis = (StWindowImpl* )theData;
        aThis->myWlDndMime = "";
        if (aThis->myWlDndOffer != nullptr) {
            wl_data_offer_destroy(aThis->myWlDndOffer);
            aThis->myWlDndOffer = nullptr;
        }
    },
    .motion = [](void* , wl_data_device* , uint32_t , wl_fixed_t , wl_fixed_t ) {},
    .drop = [](void* theData, wl_data_device* ) {
        StWindowImpl* aThis = (StWindowImpl* )theData;
        aThis->wlHandleDrop();
    },
    .selection = [](void* theData, wl_data_device* , wl_data_offer* theOffer) {
        StWindowImpl* aThis = (StWindowImpl* )theData;
        if (aThis->myWlSelOffer != nullptr) {
            wl_data_offer_destroy(aThis->myWlSelOffer);
        }
        aThis->myWlSelOffer = theOffer;
        if (theOffer == nullptr) {
            aThis->myWlSelMime = "";
        }
    }
};

/**
 * wl_data_source listener - serve clipboard content requested by other clients.
 */
static const wl_data_source_listener THE_WL_DATA_SOURCE_LISTENER = {
    .target = [](void* , wl_data_source* , const char* ) {},
    .send = [](void* theData, wl_data_source* , const char* , int32_t theFd) {
        StWindowImpl* aThis = (StWindowImpl* )theData;
        const char* aText    = aThis->myTextToCopy.toCString();
        size_t      aToWrite = aThis->myTextToCopy.getSize();
        while(aToWrite > 0) {
            const ssize_t aWritten = ::write(theFd, aText, aToWrite);
            if (aWritten <= 0) {
                if (aWritten < 0 && errno == EINTR) {
                    continue;
                }
                break;
            }
            aText    += aWritten;
            aToWrite -= (size_t )aWritten;
        }
        ::close(theFd);
    },
    .cancelled = [](void* theData, wl_data_source* theSource) {
        StWindowImpl* aThis = (StWindowImpl* )theData;
        wl_data_source_destroy(theSource);
        if (aThis->myWlDataSource == theSource) {
            aThis->myWlDataSource = nullptr;
            // we no longer own the clipboard selection (analog of X11 SelectionClear)
            aThis->myTextToCopy = "";
        }
    },
    .dnd_drop_performed = [](void* , wl_data_source* ) {},
    .dnd_finished       = [](void* , wl_data_source* ) {},
    .action             = [](void* , wl_data_source* , uint32_t ) {},
};

/**
 * Workaround for WSLg GPU stack bug: destroying the last EGL display (on window recreation,
 * e.g. runtime output switch) tears down the D3D12 adapter within WSLg GPU stack and unloads
 * the shader compiler library; loading it back re-runs LLVM static initializers and aborts
 * the process ("CommandLine Error: Option 'registered-more-than-once' registered more than once!").
 * Hold an additional global Wayland connection with initialized EGL display for the entire
 * process lifetime to prevent EGL from unloading/reloading the shader library.
 */
static void stWlHoldGlobalEglDisplay() {
    static bool isAttempted = false; // attempt once per process
    if (isAttempted) {
        return;
    }
    isAttempted = true;

    struct utsname anUname = {};
    if (::uname(&anUname) != 0) {
        return;
    }
    StString aRelease(anUname.release);
    aRelease.toLowerCase();
    if (!aRelease.isContains(stCString("microsoft"))) {
        return; // not running under WSL
    }

    wl_display* aWlDisplay = wl_display_connect(nullptr);
    if (aWlDisplay == nullptr) {
        ST_ERROR_LOG("StWindowImpl(Wayland), WSLg: could not open auxiliary global Wayland connection");
        return;
    }
    EGLDisplay anEglDisplay = eglGetDisplay(aWlDisplay);
    if (anEglDisplay == EGL_NO_DISPLAY
    || !eglInitialize(anEglDisplay, nullptr, nullptr)) {
        wl_display_disconnect(aWlDisplay);
        ST_ERROR_LOG("StWindowImpl(Wayland), WSLg: could not initialize auxiliary global EGL display");
        return;
    }
    // intentionally never released to keep the GPU stack loaded
    StLogger::GetDefault().write(StString() + "StWindowImpl(Wayland), WSLg: holding auxiliary global EGL display open"
                               + " to work around shader library unloading/reloading crash on output switch",
                                 StLogger::ST_WARNING);
}

// function create GUI window
bool StWindowImpl::wlCreate() {
    handleFocusLost();

    myInitState = STWIN_INITNOTSTART;

    // open a connection to the Wayland server
    StWlDisplayH stWlDisplay = new StWlDisplay();
    if (!stWlDisplay->open()) {
        stWlDisplay.nullify();
        stError("Wayland, could not connect to display server");
        myInitState = STWIN_ERROR_WL_OPENDISPLAY;
        return false;
    }
    myMaster.stWlDisplay = stWlDisplay;
    mySlave.stWlDisplay  = stWlDisplay; // the slave surface must live within the same connection

    // create an EGL display and GL rendering context (shared between master and slave)
    myMaster.hRC = new StWinGlrc(eglGetDisplay(stWlDisplay->getWlDisplay()),
                                 attribs.IsGlDebug,
                                 attribs.GlColorSize,
                                 attribs.GlDepthSize,
                                 attribs.GlStencilSize);
    if (!myMaster.hRC->isValid()) {
        myMaster.close();
        mySlave.close();
        myInitState = STWIN_ERROR_WL_GLRC_CREATE;
        return false;
    }

    stWlHoldGlobalEglDisplay();

    // detect monitor under the requested window placement
    myWinOnMonitorId = myMonitors[myRectNorm.center()].getId();

    const int32_t aScale = (int32_t )myMonitors[myWinOnMonitorId].getScale();

    if (!wlCreateSurface(myMaster,
                        myRectNorm.width(), myRectNorm.height(),
                        aScale,
                        (myParentWin == NULL))) {
        myMaster.close();
        mySlave.close();
        stError("Wayland, could not create surface for Master");
        myInitState = STWIN_ERROR_WL_CREATEWIN;
        return false;
    }

    if (attribs.Slave != StWinSlave_slaveOff
    && !wlCreateSurface(mySlave,
                        getSlaveWidth(), getSlaveHeight(),
                        aScale,
                        true)) {
        myMaster.close();
        mySlave.close();
        stError("Wayland, could not create surface for Slave");
        myInitState = STWIN_ERROR_WL_CREATEWIN;
        return false;
    }

    // create GL rendering contexts (shared) and EGL surfaces
    const int isGlCtx = myMaster.glCreateContext(attribs.Slave != StWinSlave_slaveOff ? &mySlave : nullptr,
                                                 myRectNorm,
                                                 attribs.GlColorSize,
                                                 attribs.GlDepthSize,
                                                 attribs.GlStencilSize,
                                                 attribs.IsGlStereo,
                                                 attribs.IsGlDebug,
                                                 attribs.ColorSpace);
    if (isGlCtx != STWIN_INIT_SUCCESS) {
        myMaster.close();
        mySlave.close();
        myInitState = isGlCtx;
        return false;
    }

    // the requested colorspace is not applied on Wayland yet - the drawable stays sRGB
    attribs.ColorSpace = ST_WIN_COLORSPACE_SRGB;

    myGlContext = std::make_shared<StGLContext>(myResMgr);
    if (!myGlContext->stglInit()) {
        myMaster.close();
        mySlave.close();
        stError("Critical error - broken GL context!\nInvalid OpenGL driver?");
        myInitState = STWIN_ERROR_WL_GLRC_CREATE;
        return false;
    }

    // wl_seat objects might appear after the initial registry enumeration (rdprail-like
    // compositors) - register listeners via wlInitInput() and re-attach on capability changes
    myMaster.stWlDisplay->signals.onSeatCapabilities = stSlot(this, &StWindowImpl::wlInitInput);
    wlInitInput(myMaster.stWlDisplay->getSeatCaps());

    wlInitDataDevice();

    myMonitors.registerUpdater(true);

    // map windows
    if (!attribs.IsHidden) {
        wlMapWindow(myMaster, myWindowTitle);
    }
    if (attribs.Slave != StWinSlave_slaveOff && !attribs.IsSlaveHidden) {
        wlMapWindow(mySlave, StString());
    }

    myIsUpdated = true;
    myInitState = STWIN_INIT_SUCCESS;
    return true;
}

void StWindowImpl::wlUpdateChildRect() {
    // parent tracking is done by the compositor on Wayland (subsurface follows the parent)
}

bool StWindowImpl::wlCreateSurface(StWinHandles& theWin,
                                   const int     theWidth,
                                   const int     theHeight,
                                   const int32_t theScale,
                                   const bool    theToTakeInput) {
    StWlDisplayH& aDisplay = theWin.stWlDisplay;
    if (aDisplay.isNull() || aDisplay->getWlCompositor() == nullptr) {
        return false;
    }

    wl_compositor* aComp = aDisplay->getWlCompositor();
    theWin.hWlSurface.reset(wl_compositor_create_surface(aComp),
                         [](wl_surface* theSurf) { theSurf != nullptr ? wl_surface_destroy(theSurf) : (void)theSurf; });
    if (theWin.hWlSurface == nullptr) {
        return false;
    }

    if (!theToTakeInput) {
        // an empty input region prevents the compositor from giving keyboard focus to the window
        wl_region* aRegion = wl_compositor_create_region(aComp);
        if (aRegion != nullptr) {
            wl_surface_set_input_region(theWin.hWlSurface.get(), aRegion);
            wl_region_destroy(aRegion);
        }
    }

    if (&theWin == &myMaster) {
        // track the output the window is displayed on (Wayland provides no positioning feedback),
        // to be able requesting fullscreen on the monitor the window was moved onto
        static const wl_surface_listener aSurfListener = {
            .enter = [](void* theData, wl_surface* , wl_output* theOutput) {
                if (theOutput == nullptr) {
                    return;
                }

                StWindowImpl* aThis = (StWindowImpl* )theData;
                if (aThis->myWlOutputs.empty())
                    aThis->myWlActiveOutput = theOutput;

                aThis->myWlOutputs.insert(theOutput);
                aThis->myIsUpdated = true; // process the monitor change even without a configure
            },
            .leave = [](void* theData, wl_surface* , wl_output* theOutput) {
                if (theOutput == nullptr) {
                    return;
                }

                StWindowImpl* aThis = (StWindowImpl* )theData;
                aThis->myWlOutputs.erase(theOutput);
                if (aThis->myWlActiveOutput == theOutput)
                    aThis->myWlActiveOutput = !aThis->myWlOutputs.empty() ? *aThis->myWlOutputs.begin() : nullptr;

                aThis->myIsUpdated = true; // process the monitor change even without a configure
            },
        #if defined(WL_SURFACE_PREFERRED_BUFFER_SCALE_SINCE_VERSION)
            .preferred_buffer_scale = [](void* theData, wl_surface* , int32_t theScale) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                const int32_t aBufScale = std::max(aThis->myMaster.wlBufScale, 1);
                if (theScale != aBufScale) {
                    ST_DEBUG_LOG("WL: preferred buffer scale " + StString(theScale)
                               + " differs from buffer scale " + StString(aBufScale));
                }
            },
        #endif
        #if defined(WL_SURFACE_PREFERRED_BUFFER_TRANSFORM_SINCE_VERSION)
            .preferred_buffer_transform = [](void* , wl_surface* , uint32_t ) {},
        #endif
        };
        wl_surface_add_listener(theWin.hWlSurface.get(), &aSurfListener, this);
    }

    theWin.wlBufScale = aDisplay->setWlSurfaceBufferScale(theWin.hWlSurface.get(), theScale);

    // server will create decorations over emulated window that covers both master and slave surfaces
    const bool toDisallowServerDecor = attribs.Slave == StWinSlave_slaveSync
                                    || attribs.Slave == StWinSlave_slaveFlipX
                                    || attribs.Slave == StWinSlave_slaveFlipY;

    // perform client-side decorations when the compositor has no server-side decoration protocol
    theWin.isCsdFrame = (&theWin == &myMaster)
                     && theToTakeInput
                     && !attribs.IsNoDecor
                     && (aDisplay->getWlDecorMgr() == nullptr || toDisallowServerDecor)
                     && aDisplay->getWlSubCompositor() != nullptr
                     && aDisplay->getWlShm() != nullptr;
    wl_surface* aGlSurf = theWin.hWlSurface.get();
    if (theWin.isCsdFrame) {
        // the decoration frame will be drawn on hWlSurface (holding the xdg_toplevel role),
        // while the GL content goes into a child subsurface
        theWin.hWindowContent.reset(wl_compositor_create_surface(aComp),
                                    [](wl_surface* theSurf) { theSurf != nullptr ? wl_surface_destroy(theSurf) : (void)theSurf; });
        if (theWin.hWindowContent != nullptr) {
            aGlSurf = theWin.hWindowContent.get();
            aDisplay->setWlSurfaceBufferScale(aGlSurf, theScale);
        } else {
            theWin.isCsdFrame = false;
        }
    }

    theWin.hWlEglWindow.reset(wl_egl_window_create(aGlSurf, theWidth * (int )theScale, theHeight * (int )theScale),
                           [](wl_egl_window* theWin) { theWin != nullptr ? wl_egl_window_destroy(theWin) : (void)theWin; });
    if (theWin.hWlEglWindow == nullptr) {
        return false;
    }
    theWin.wlBufW = theWidth  * (int )theScale;
    theWin.wlBufH = theHeight * (int )theScale;

    wl_surface_commit(theWin.hWlSurface.get());
    return true;
}

void StWindowImpl::wlMapWindow(StWinHandles& theWin,
                               const StString& theTitle) {
    if (theWin.isMapped || theWin.hWlSurface == nullptr) {
        return;
    }

    wl_surface* aSurface = theWin.hWlSurface.get();
    StWlDisplayH& aDisplay = theWin.stWlDisplay;
    if (aDisplay.isNull()) {
        return;
    }

    const bool toSubsurface = (&theWin == &myMaster)
                            ? (myParentWin != nullptr)
                            : !attribs.IsFullScreen; // windowed slave should follow the master window
    if (toSubsurface) {
        wl_surface* aParentSurf = (&theWin == &myMaster)
                                ? (wl_surface* )myParentWin
                                : myMaster.hWlSurface.get();
        if (aDisplay->getWlSubCompositor() == nullptr || aParentSurf == nullptr) {
            return;
        }

        theWin.hWlSubsurface.reset(wl_subcompositor_get_subsurface(aDisplay->getWlSubCompositor(), aSurface, aParentSurf),
                                   [](wl_subsurface* theSub) { theSub != nullptr ? wl_subsurface_destroy(theSub) : (void)theSub; });
        if (theWin.hWlSubsurface == nullptr) {
            return;
        }

        // GL content should not be synchronized with parent surface redraws
        wl_subsurface_set_desync(theWin.hWlSubsurface.get());
        const int aCsdOffX = (&theWin != &myMaster && myMaster.isCsdFrame && !attribs.IsFullScreen)
                           ? THE_WL_CSD_BORDER : 0;
        const int aCsdOffY = (&theWin != &myMaster && myMaster.isCsdFrame && !attribs.IsFullScreen)
                           ? THE_WL_CSD_TITLE_H : 0;
        const StPointI_t aPos = (&theWin == &myMaster)
                              ? StPointI_t(myRectNorm.left(), myRectNorm.top())
                              : StPointI_t(getSlaveLeft() - myRectNorm.left() + aCsdOffX,
                                           getSlaveTop()  - myRectNorm.top()  + aCsdOffY);
        wl_subsurface_set_position(theWin.hWlSubsurface.get(), aPos.x(), aPos.y());
        theWin.isMapped = true;
        return;
    }

    if (aDisplay->getXdgWmBase() == nullptr) {
        return;
    }

    theWin.hXdgSurface.reset(xdg_wm_base_get_xdg_surface(aDisplay->getXdgWmBase(), aSurface),
                             [](xdg_surface* theSurf) { theSurf != nullptr ? xdg_surface_destroy(theSurf) : (void)theSurf; });
    if (theWin.hXdgSurface == nullptr) {
        return;
    }
    xdg_surface_add_listener(theWin.hXdgSurface.get(), &THE_XDG_SURFACE_LISTENER, this);

    theWin.hXdgTop.reset(xdg_surface_get_toplevel(theWin.hXdgSurface.get()),
                         [](xdg_toplevel* theTop) { theTop != nullptr ? xdg_toplevel_destroy(theTop) : (void)theTop; });
    if (theWin.hXdgTop == nullptr) {
        theWin.hXdgSurface.reset();
        return;
    }
    xdg_toplevel_add_listener(theWin.hXdgTop.get(), &THE_XDG_TOPLEVEL_LISTENER, this);

    // request server-side window decorations when supported by the compositor
    zxdg_decoration_manager_v1* aDecorMgr = aDisplay->getWlDecorMgr();
    const bool toDecorByServer = (&theWin == &myMaster) && !attribs.IsNoDecor && !theWin.isCsdFrame;
    if (toDecorByServer && aDecorMgr != nullptr) {
        theWin.hXdgDecor.reset(zxdg_decoration_manager_v1_get_toplevel_decoration(aDecorMgr, theWin.hXdgTop.get()),
                               [](zxdg_toplevel_decoration_v1* theDecor) { theDecor != nullptr ? zxdg_toplevel_decoration_v1_destroy(theDecor) : (void)theDecor; });
        if (theWin.hXdgDecor != nullptr) {
            static const zxdg_toplevel_decoration_v1_listener aDecorListener = {
                .configure = [](void* , zxdg_toplevel_decoration_v1* , uint32_t ) {
                    // the compositor is free to choose the decoration mode;
                    // sView does not draw client-side decorations, so nothing to react on
                    // TODO - some compositors (Mutter / GNOME Shell) advertise zxdg_decoration_manager_v1
                    // but force CLIENT_SIDE mode, leaving the window undecorated;
                    // falling back to the CSD frame after the window has been mapped requires
                    // re-binding wl_egl_window onto a new content subsurface (EGLSurface recreation)
                },
            };
            zxdg_toplevel_decoration_v1_add_listener(theWin.hXdgDecor.get(), &aDecorListener, this);
            zxdg_toplevel_decoration_v1_set_mode(theWin.hXdgDecor.get(), ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
        }
    }

    if (&theWin == &myMaster) {
        // the compositor matches app_id against desktop entries (StartupWMClass / desktop file name)
        // to pick up the application icon - log it to diagnose icon lookup issues
        const StString anAppId = StProcess::getProcessName();
        ST_DEBUG_LOG("WL: app_id '" + anAppId + "'");
        xdg_toplevel_set_app_id(theWin.hXdgTop.get(), anAppId.toCString());
        if (!theTitle.isEmpty()) {
            xdg_toplevel_set_title(theWin.hXdgTop.get(), theTitle.toCString());
        }
        // TODO set the window icon via xdg-toplevel-icon protocol when supported by the compositor
    }

    // initial (empty) commit triggers the first configure event - attaching
    // a buffer before it is a protocol error (xdg_surface.error::unconfigured_buffer)
    wl_surface_commit(aSurface);
    wl_display_roundtrip(aDisplay->getWlDisplay()); // wait for initial configure events
    if (theWin.isCsdFrame) {
        // create the content subsurface hosting the GL window above the decoration frame
        theWin.hWlContentSub.reset(wl_subcompositor_get_subsurface(aDisplay->getWlSubCompositor(),
                                                                   theWin.hWindowContent.get(), aSurface),
                                   [](wl_subsurface* theSub) { theSub != nullptr ? wl_subsurface_destroy(theSub) : (void)theSub; });
        if (theWin.hWlContentSub == nullptr) {
            return; // EGL window is already bound to the content surface - CSD cannot be dropped here
        }
        // GL content should not be synchronized with the frame surface redraws
        wl_subsurface_set_desync(theWin.hWlContentSub.get());
        wlCsdDrawFrame(theWin, myRectNorm.width(), myRectNorm.height());
    }
    theWin.isMapped = true;
}

void StWindowImpl::wlUnmapWindow(StWinHandles& theWin) {
    if (!theWin.isMapped || theWin.hWlSurface == nullptr) {
        return;
    }

    // release the surface role first
    theWin.hXdgDecor.reset();
    theWin.hXdgTop.reset();
    theWin.hXdgSurface.reset();
    theWin.hWlContentSub.reset();
    theWin.hWlSubsurface.reset();

    // unmap the surface
    wl_surface_attach(theWin.hWlSurface.get(), nullptr, 0, 0);
    wl_surface_commit(theWin.hWlSurface.get());
    theWin.isMapped = false;
}

void StWindowImpl::wlRecreateSlaveSurface() {
    // a wl_surface role is permanent within the surface lifetime - destroying the
    // role object doesn't release it, so switching the slave between the subsurface
    // (windowed) and xdg_toplevel (dedicated fullscreen) roles requires creating
    // a brand new surface; the GL rendering context is not bound to the surface
    // and is re-used, while the EGL window and EGL surface are recreated
    if (mySlave.stWlDisplay.isNull()) {
        return;
    }
    wlUnmapWindow(mySlave);
    if (!mySlave.hRC.isNull() && mySlave.eglSurface != EGL_NO_SURFACE) {
        mySlave.hRC->makeCurrent(EGL_NO_SURFACE);
        eglDestroySurface(mySlave.hRC->getDisplay(), mySlave.eglSurface);
        mySlave.eglSurface = EGL_NO_SURFACE;
    }
    mySlave.hWlEglWindow.reset();
    mySlave.hWlSurface.reset();
    if (!wlCreateSurface(mySlave,
                         getSlaveWidth(), getSlaveHeight(),
                         (int32_t )mySlave.wlBufScale,
                         true)) {
        return;
    }
    mySlave.eglSurface = eglCreateWindowSurface(mySlave.hRC->getDisplay(), mySlave.hRC->getConfig(),
                                                (EGLNativeWindowType )mySlave.hWlEglWindow.get(), NULL);
    // restore bound OpenGL context
    myMaster.hRC->makeCurrent(myMaster.eglSurface);
}

void StWindowImpl::wlResizeSurface(StWinHandles& theWin,
                                   const int     theWidth,
                                   const int     theHeight,
                                   const int32_t theScale) {
    if (theWin.hWlEglWindow == nullptr || theWin.hWlSurface == nullptr) {
        return;
    }

    const int32_t aScale  = std::max(theScale, 1);
    const bool    toScale = (theWin.wlBufScale != aScale);
    const int     aBufW   = theWidth  * (int )aScale;
    const int     aBufH   = theHeight * (int )aScale;
    if (!toScale
     && theWin.wlBufW == aBufW
     && theWin.wlBufH == aBufH) {
        return; // nothing to resize
    }

    if (theWin.isCsdFrame) {
        // the EGL window lives on the content subsurface, the frame is drawn on hWlSurface
        wl_surface* aContentSurf = theWin.hWindowContent.get();
        theWin.wlBufScale = theWin.stWlDisplay->setWlSurfaceBufferScale(theWin.hWlSurface.get(), theScale);
        theWin.stWlDisplay->setWlSurfaceBufferScale(aContentSurf, aScale);
        wl_egl_window_resize(theWin.hWlEglWindow.get(), aBufW, aBufH, 0, 0);
        theWin.wlBufW = aBufW;
        theWin.wlBufH = aBufH;
        wl_surface_commit(aContentSurf);
        // redraw the decoration frame around the new content size (and commit the frame surface)
        wlCsdDrawFrame(theWin, theWidth, theHeight);
        return;
    }

    theWin.wlBufScale = theWin.stWlDisplay->setWlSurfaceBufferScale(theWin.hWlSurface.get(), aScale);
    wl_egl_window_resize(theWin.hWlEglWindow.get(), aBufW, aBufH, 0, 0);
    theWin.wlBufW = aBufW;
    theWin.wlBufH = aBufH;
    wl_surface_commit(theWin.hWlSurface.get());
}

/**
 * Find monitor having the largest intersection with the specified rectangle.
 */
static int stWlFindMonitorId(const StSearchMonitors& theMons,
                             const StRectI_t&        theRect) {
    int     aBestId   = -1;
    int64_t aBestArea = 0;
    for (size_t aMonIter = 0; aMonIter < theMons.size(); ++aMonIter) {
        const StRectI_t& aMonRect = theMons[aMonIter].getVRect();
        const int32_t anInterW = std::min(aMonRect.right(),  theRect.right())
                               - std::max(aMonRect.left(),   theRect.left());
        const int32_t anInterH = std::min(aMonRect.bottom(), theRect.bottom())
                               - std::max(aMonRect.top(),    theRect.top());
        if (anInterW > 0 && anInterH > 0) {
            const int64_t anArea = int64_t(anInterW) * int64_t(anInterH);
            if (anArea > aBestArea) {
                aBestArea = anArea;
                aBestId   = theMons[aMonIter].getId();
            }
        }
    }
    return aBestId;
}

void StWindowImpl::wlSetFullScreen(bool theFullscreen) {
    if (attribs.IsFullScreen != theFullscreen) {
        attribs.IsFullScreen = theFullscreen;
        if (attribs.IsFullScreen) {
            myFullScreenWinNb.increment();
        } else {
            myFullScreenWinNb.decrement();
        }
    }

    if (attribs.IsHidden) {
        // TODO (Kirill Gavrilov#9) parse correctly
        // do nothing, just set the flag
        return;
    } else if (myMaster.stWlDisplay.isNull() || myMaster.hWlEglWindow == nullptr) {
        return;
    }

    if (attribs.IsFullScreen) {
        // the compositor doesn't report the actual window position to the client,
        // so prefer the output the surface is currently displayed on (tracked via wl_surface.enter/leave)
        /// TODO this is wrong, myWlOutputs should be parsed somehow instead to check maximum overlapping
        wl_output* anOutTarget = (myMonMasterFull == -1) ? myWlActiveOutput : nullptr;
        StMonitor stMon = (myMonMasterFull == -1) ? myMonitors[myRectNorm.center()] : myMonitors[myMonMasterFull];
        if (anOutTarget != nullptr) {
            const StRectI_t anOutRect = myMaster.stWlDisplay->getOutputRect(anOutTarget);
            const int aMonId = stWlFindMonitorId(myMonitors, anOutRect);
            if (aMonId != -1) {
                stMon = myMonitors[aMonId];
            }
        }
        StRectI_t aRect = stMon.getVRect();
        myRectFull = aRect;

        // emit event when fullscreen target monitor differs from the current one
        if (stMon.getId() != myWinOnMonitorId) {
            myWinOnMonitorId = stMon.getId();
            myStEventAux.Size.init(getEventTime(), myRectNorm.width(), myRectNorm.height(), myForcedAspect);
            myStEventAux.Type = stEvent_NewMonitor;
            signals.onAnotherMonitor->emit(myStEventAux.Size);
        }

        // use tiled Master+Slave layout within single window if possible
        if (attribs.Slave != StWinSlave_slaveOff && isSlaveIndependent()) {
            const StMonitor& aMonSlave = myMonitors[myMonSlave.idSlave];
            if (aMonSlave.getId() == stMon.getId()) {
                myTiledCfg = TiledCfg_MasterSlaveX;
                myRectFull.right() -= myRectFull.width() / 2;
                aRect = myRectFull;
            } else {
                // cross-monitor tiling is not feasible on Wayland (no window positioning)
                myTiledCfg = TiledCfg_Separate;
            }
        }

        if (myTiledCfg != TiledCfg_Separate) {
            wlUnmapWindow(mySlave); // the slave view is tiled within the master window
            getTiledWinRect(aRect);
        } else if (attribs.Split == StWinSlave_splitHorizontal) {
            myTiledCfg = TiledCfg_MasterSlaveX;
            myRectFull.right() -= myRectFull.width() / 2;
        } else if (attribs.Split == StWinSlave_splitVertical) {
            myTiledCfg = TiledCfg_MasterSlaveY;
            myRectFull.bottom() -= myRectFull.height() / 2;
        }

        wlMapWindow(myMaster, myWindowTitle);
        if (myMaster.hXdgTop != nullptr) {
            ST_DEBUG_LOG("WL: request fullscreen on monitor #" + StString(stMon.getId())
                       + " " + StString(stMon.getVRect().width()) + "x" + StString(stMon.getVRect().height())
                       + " scale " + StString(int(stMon.getScale()))
                       + (anOutTarget != nullptr ? " (tracked surface output)" : " (fallback by position)"));
            xdg_toplevel_set_fullscreen(myMaster.hXdgTop.get(),
                                        anOutTarget != nullptr
                                      ? anOutTarget
                                      : myMaster.stWlDisplay->getOutputAt(stMon.getVRect().center()));
            wl_surface_commit(myMaster.hWlSurface.get());
        }
        if (myTiledCfg != TiledCfg_Separate
         || attribs.Split != StWinSlave_splitOff) {
            // tiled / split layouts compute the size client-side - resize immediately;
            // in the plain case the buffer is resized on the matching fullscreen configure event
            // to avoid committing the oversized buffer before the compositor applies the state
            wlResizeSurface(myMaster, aRect.width(), aRect.height(), (int32_t )stMon.getScale());
        }

        if (attribs.Slave != StWinSlave_slaveOff
         && myTiledCfg == TiledCfg_Separate
         && !attribs.IsSlaveHidden) {
            // dedicated fullscreen window on another monitor
            const StMonitor& aMonSlave = myMonitors[myMonSlave.idSlave];
            wlRecreateSlaveSurface(); // the old wl_surface keeps the subsurface role - a fresh one is required
            wlMapWindow(mySlave, StString());
            if (mySlave.hXdgTop != nullptr) {
                xdg_toplevel_set_fullscreen(mySlave.hXdgTop.get(),
                                            mySlave.stWlDisplay->getOutputAt(aMonSlave.getVRect().center()));
                wl_surface_commit(mySlave.hWlSurface.get());
            }
            wlResizeSurface(mySlave,
                            aMonSlave.getVRect().width(), aMonSlave.getVRect().height(),
                            (int32_t )aMonSlave.getScale());
        } else if (mySlave.isMapped) {
            wlUnmapWindow(mySlave); // the slave is tiled or hidden
        }
    } else {
        if (myMaster.hXdgTop != nullptr) {
            ST_DEBUG_LOG("WL: request leaving fullscreen");
            xdg_toplevel_unset_fullscreen(myMaster.hXdgTop.get());
            wl_surface_commit(myMaster.hWlSurface.get());
        }
        myTiledCfg = TiledCfg_Separate;
        // the buffer is resized and decorations restored by updateWindowPos() once the
        // matching configure event is acked - committing the windowed-size buffer before
        // the compositor applies the unfullscreen state breaks the window placement
        // (WSLg rdprail relocates the RAIL window into a screen corner)
        myWlUnfsPending = true;

        if (attribs.Slave != StWinSlave_slaveOff
        && !attribs.IsSlaveHidden) {
            wlRecreateSlaveSurface(); // the old wl_surface keeps the toplevel role - a fresh one is required
            wlMapWindow(mySlave, StString()); // remap as windowed subsurface
            wlResizeSurface(mySlave, getSlaveWidth(), getSlaveHeight(),
                            (int32_t )myMonitors[myRectNorm.center()].getScale());
        }
    }

    const StRectI_t& aRect = attribs.IsFullScreen ? myRectFull : myRectNorm;
    if (myMaster.isCsdFrame
     && myMaster.wlFrameFullscreen != attribs.IsFullScreen
     && !attribs.IsFullScreen
     && !myWlUnfsPending) {
        // restore the decorations on leaving fullscreen immediately; on entering fullscreen
        // the frame is redrawn on the matching configure event to avoid committing
        // the oversized buffer before the compositor applies the fullscreen state
        wlCsdDrawFrame(myMaster, aRect.width(), aRect.height());
    }
    myStEvent.Size.init(getEventTime(), aRect.width(), aRect.height(), myForcedAspect);
    signals.onResize->emit(myStEvent.Size);
}

void StWindowImpl::wlUpdateWindowPos() {
    if (myMaster.stWlDisplay.isNull() || myMaster.hWlEglWindow == nullptr) {
        return;
    }
    ST_DEBUG_LOG("WL: updateWindowPos appFs=" + StString(attribs.IsFullScreen ? 1 : 0)
              + " norm=" + StString(myRectNorm.width()) + "x" + StString(myRectNorm.height())
              + " full=" + StString(myRectFull.width()) + "x" + StString(myRectFull.height())
              + " tiled=" + StString(int(myTiledCfg))
              + " unfsPending=" + StString(myWlUnfsPending ? 1 : 0)
              + " unfsRestore=" + StString(myWlUnfsRestore ? 1 : 0));

    // detect when window moved to another monitor, so that the backing store scale
    // follows the scale of the output the surface is currently displayed on
    // (Wayland provides no window position, but tracks the surface's output)
    double aNewScale = 1.0;
    if (myMaster.stWlDisplay->isWlSurfaceBufferScalable(myMaster.hWlSurface.get())) {
        for (const wl_output* anOutIter : myWlOutputs) {
            aNewScale = std::max(aNewScale, (double)myMaster.stWlDisplay->getOutputScale(anOutIter));
        }
    }

    /// TODO this is wrong, myWlOutputs should be parsed somehow instead to check maximum overlapping
    if (!attribs.IsFullScreen && myWlActiveOutput != nullptr) {
        const StRectI_t anOutRect = myMaster.stWlDisplay->getOutputRect(myWlActiveOutput);
        const int aNewMonId = stWlFindMonitorId(myMonitors, anOutRect);
        if (aNewMonId != -1 && aNewMonId != myWinOnMonitorId) {
            myWinOnMonitorId = aNewMonId;
            ST_DEBUG_LOG("WL: window moved to monitor #" + StString(aNewMonId)
                      + " scale " + StString(int(myMonitors[aNewMonId].getScale())));
            myStEventAux.Size.init(getEventTime(), myRectNorm.width(), myRectNorm.height(), myForcedAspect);
            myStEventAux.Type = stEvent_NewMonitor;
            signals.onAnotherMonitor->emit(myStEventAux.Size);
        }
    }

    if (!attribs.IsFullScreen) {
        if (myWlUnfsRestore) {
            myWlUnfsRestore = false;
            if (myMaster.isCsdFrame
             && myMaster.wlFrameFullscreen != attribs.IsFullScreen) {
                // decorations restore deferred from setFullScreen(false)
                wlCsdDrawFrame(myMaster, myRectNorm.width(), myRectNorm.height());
            }
        }
        // position the windowed slave relative to the master surface
        if (mySlave.hWlSubsurface != nullptr) {
            const int aCsdOffX = (myMaster.isCsdFrame) ? THE_WL_CSD_BORDER : 0;
            const int aCsdOffY = (myMaster.isCsdFrame) ? THE_WL_CSD_TITLE_H : 0;
            wl_subsurface_set_position(mySlave.hWlSubsurface.get(),
                                       getSlaveLeft() - myRectNorm.left() + aCsdOffX,
                                       getSlaveTop()  - myRectNorm.top()  + aCsdOffY);
        }
        wlResizeSurface(myMaster, myRectNorm.width(), myRectNorm.height(),
                        (int32_t )myMonitors[myWinOnMonitorId].getScale());
        if (attribs.Slave != StWinSlave_slaveOff && mySlave.isMapped) {
            wlResizeSurface(mySlave, getSlaveWidth(), getSlaveHeight(),
                            (int32_t )myMonitors[myWinOnMonitorId].getScale());
        }
    } else if (myTiledCfg == TiledCfg_Separate
            && attribs.Split == StWinSlave_splitOff) {
        // resize the fullscreen surface only after the matching configure event
        // has been dispatched and acked (see the xdg_toplevel configure handler)
        wlResizeSurface(myMaster, myRectFull.width(), myRectFull.height(),
                        (int32_t )myMonitors[myWinOnMonitorId].getScale());
        if (myMaster.isCsdFrame
         && myMaster.wlFrameFullscreen != attribs.IsFullScreen) {
            // the decoration margins are toggled on fullscreen transitions
            // even when the surface size stays unchanged
            wlCsdDrawFrame(myMaster, myRectFull.width(), myRectFull.height());
        }
    }

    const StRectI_t& aRect = attribs.IsFullScreen ? myRectFull : myRectNorm;
    myStEvent.Size.init(getEventTime(), aRect.width(), aRect.height(), myForcedAspect);
    signals.onResize->emit(myStEvent.Size);
}

void StWindowImpl::wlProcessEvents() {
    if (myMaster.stWlDisplay.isNull() || myMaster.hWlEglWindow == nullptr) {
        // window is closed!
        return;
    }

    myIsMouseMoved = false;

    wl_display* aWlDisplay = myMaster.stWlDisplay->getWlDisplay();
    // dispatch all pending events without blocking
    while (wl_display_prepare_read(aWlDisplay) != 0) {
        wl_display_dispatch_pending(aWlDisplay);
    }
    wl_display_flush(aWlDisplay);
    pollfd aPfd = { wl_display_get_fd(aWlDisplay), POLLIN, 0 };
    if (::poll(&aPfd, 1, 0) > 0 && (aPfd.revents & POLLIN) != 0) {
        if (wl_display_read_events(aWlDisplay) >= 0) {
            wl_display_dispatch_pending(aWlDisplay);
        }
    } else {
        wl_display_cancel_read(aWlDisplay);
    }

    if (wl_display_get_error(aWlDisplay) != 0) {
        ST_ERROR_LOG("Wayland, display connection error");
        myStEvent.Type       = stEvent_Close;
        myStEvent.Close.Time = getEventTime();
        signals.onClose->emit(myStEvent.Close);
    }

    if (myIsUpdated) {
        // update position only when all messages are parsed
        wlUpdateWindowPos();
        myIsUpdated = false;
    }
    updateActiveState();
    wlKeyRepeatTick();
    swapEventsBuffers();
}

void StWindowImpl::wlInitInput(const uint32_t theSeatCaps) {
    if (myMaster.stWlDisplay.isNull()) {
        return;
    }
    wl_pointer* aPointer = myMaster.stWlDisplay->getWlPointer();
    if ((theSeatCaps & WL_SEAT_CAPABILITY_POINTER) == 0) {
        aPointer = nullptr;
        myWlInput.Pointer = nullptr;
    }
    if (aPointer != nullptr && aPointer != myWlInput.Pointer) {
        ST_DEBUG_LOG("WL: attach pointer listener");
        static const wl_pointer_listener aPointerListener = {
            .enter = [](void* theData, wl_pointer* thePointer, uint32_t theSerial, wl_surface* theSurface,
                        wl_fixed_t theX, wl_fixed_t theY) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                aThis->myWlSerial = theSerial;
                aThis->myWlPtrSurface = theSurface;
                if (aThis->myMaster.isCsdFrame
                 && theSurface == aThis->myMaster.hWlSurface.get()) {
                    // pointer over client-side decorations - show the zone-specific cursor
                    aThis->myWlCsd.FramePtX = wl_fixed_to_double(theX);
                    aThis->myWlCsd.FramePtY = wl_fixed_to_double(theY);
                    const StWlCsdZone aZone = stWlCsdHitTest(aThis, aThis->myWlCsd.FramePtX, aThis->myWlCsd.FramePtY);
                    aThis->myMaster.stWlDisplay->setCursor(thePointer, theSerial, aThis->myMaster.wlBufScale,
                                                           stWlCsdCursorName(aZone));
                    stWlCsdSetHover(aThis, aZone);
                    return;
                }
                if (theSurface == aThis->myMaster.hWlSurface.get()
                 || theSurface == aThis->myMaster.hWindowContent.get()) {
                    if (aThis->attribs.ToHideCursor) {
                        wl_pointer_set_cursor(thePointer, theSerial, nullptr, 0, 0);
                    } else {
                        aThis->myMaster.stWlDisplay->setCursor(thePointer, theSerial, aThis->myMaster.wlBufScale);
                    }
                }
                aThis->myIsPreciseCursor = true;
                stWlUpdateMousePos(aThis, wl_fixed_to_double(theX), wl_fixed_to_double(theY));
            },
            .leave = [](void* theData, wl_pointer* , uint32_t theSerial, wl_surface* ) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                aThis->myWlSerial = theSerial;
                if (aThis->myWlPtrSurface == aThis->myMaster.hWlSurface.get()) {
                    stWlCsdSetHover(aThis, ST_WL_CSD_NONE);
                }
                aThis->myWlPtrSurface = nullptr;
            },
            .motion = [](void* theData, wl_pointer* , uint32_t , wl_fixed_t theX, wl_fixed_t theY) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                aThis->myIsPreciseCursor = true;
                if (aThis->myMaster.isCsdFrame
                 && aThis->myWlPtrSurface == aThis->myMaster.hWlSurface.get()) {
                    // pointer over client-side decorations - update the hover cursor
                    aThis->myWlCsd.FramePtX = wl_fixed_to_double(theX);
                    aThis->myWlCsd.FramePtY = wl_fixed_to_double(theY);
                    if (aThis->myWlCsd.IsMovePending) {
                        // dragging the maximized window by the title unmaximizes it
                        // and starts the interactive move (KDE-like behavior)
                        const double aDx = std::abs(aThis->myWlCsd.FramePtX - aThis->myWlCsd.MovePtX);
                        const double aDy = std::abs(aThis->myWlCsd.FramePtY - aThis->myWlCsd.MovePtY);
                        if (aDx > THE_WL_CSD_DBLCLICK_DIST || aDy > THE_WL_CSD_DBLCLICK_DIST) {
                            aThis->myWlCsd.IsMovePending = false;
                            xdg_toplevel* aTop = aThis->myMaster.hXdgTop.get();
                            wl_seat* aSeat = aThis->myMaster.stWlDisplay->getWlSeat();
                            if (aTop != nullptr && aSeat != nullptr) {
                                if (aThis->myWlCsd.IsMaximized) {
                                    // restore the unmaximized window dimensions on the pending configure
                                    stWlCsdUnmaximize(aThis, aTop);
                                }
                                xdg_toplevel_move(aTop, aSeat, aThis->myWlCsd.MoveSerial);
                            }
                        }
                    }
                    const StWlCsdZone aZone = stWlCsdHitTest(aThis, aThis->myWlCsd.FramePtX, aThis->myWlCsd.FramePtY);
                    wl_pointer* aPointer = aThis->myMaster.stWlDisplay->getWlPointer();
                    if (aPointer != nullptr) {
                        aThis->myMaster.stWlDisplay->setCursor(aPointer, aThis->myWlSerial,
                                                               aThis->myMaster.wlBufScale,
                                                               stWlCsdCursorName(aZone));
                    }
                    stWlCsdSetHover(aThis, aZone);
                    return;
                }
                stWlUpdateMousePos(aThis, wl_fixed_to_double(theX), wl_fixed_to_double(theY));
            },
            .button = [](void* theData, wl_pointer* , uint32_t theSerial, uint32_t theTime,
                         uint32_t theButton, uint32_t theState) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                aThis->myWlSerial = theSerial;
                if (aThis->myMaster.isCsdFrame
                 && aThis->myWlPtrSurface == aThis->myMaster.hWlSurface.get()) {
                    // pointer over client-side decorations - handle move/resize/close
                    stWlCsdHandleButton(aThis, theSerial, theTime, theButton, theState);
                    return;
                }
                StVirtButton aMouseBtn = ST_NOMOUSE;
                switch (theButton) {
                    case BTN_LEFT:   aMouseBtn = ST_MOUSE_LEFT;   break;
                    case BTN_RIGHT:  aMouseBtn = ST_MOUSE_RIGHT;  break;
                    case BTN_MIDDLE: aMouseBtn = ST_MOUSE_MIDDLE; break;
                    default:         return;
                }
                aThis->myStEvent.Button.Time    = aThis->getEventTime(theTime);
                aThis->myStEvent.Button.Button  = aMouseBtn;
                aThis->myStEvent.Button.Buttons = 0;
                aThis->myStEvent.Button.PointX  = aThis->myMousePt.x();
                aThis->myStEvent.Button.PointY  = aThis->myMousePt.y();
                if (theState == WL_POINTER_BUTTON_STATE_PRESSED) {
                    aThis->myStEvent.Type = stEvent_MouseDown;
                    aThis->signals.onMouseDown->emit(aThis->myStEvent.Button);
                } else {
                    aThis->myStEvent.Type = stEvent_MouseUp;
                    aThis->signals.onMouseUp->emit(aThis->myStEvent.Button);
                }
                aThis->checkDoubleClick(aThis->myStEvent.Button);
            },
            .axis = [](void* theData, wl_pointer* , uint32_t theTime, uint32_t theAxis, wl_fixed_t theValue) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                if (theAxis != WL_POINTER_AXIS_VERTICAL_SCROLL) {
                    return;
                }
            #if defined(WL_POINTER_AXIS_VALUE120_SINCE_VERSION)
                // precise value120 events are handled by a dedicated listener on modern seats
                wl_pointer* aPointer = aThis->myMaster.stWlDisplay->getWlPointer();
                if (aPointer != nullptr && wl_pointer_get_version(aPointer) >= 8) {
                    return;
                }
            #endif
                // one wheel notch per event on legacy seats
                aThis->myStEvent.Type = stEvent_Scroll;
                aThis->myStEvent.Scroll.Time   = aThis->getEventTime(theTime);
                aThis->myStEvent.Scroll.PointX = aThis->myMousePt.x();
                aThis->myStEvent.Scroll.PointY = aThis->myMousePt.y();
                aThis->myStEvent.Scroll.StepsX = 0;
                aThis->myStEvent.Scroll.StepsY = wl_fixed_to_double(theValue) < 0.0 ? 1 : -1;
                aThis->myStEvent.Scroll.DeltaX = 0.0;
                aThis->myStEvent.Scroll.DeltaY = aThis->myStEvent.Scroll.StepsY;
                aThis->myStEvent.Scroll.IsFromMultiTouch = false;
                aThis->signals.onScroll->emit(aThis->myStEvent.Scroll);
            },
            .frame = [](void* , wl_pointer* ) {},
            .axis_source = [](void* , wl_pointer* , uint32_t ) {},
            .axis_stop = [](void* , wl_pointer* , uint32_t , uint32_t ) {},
            .axis_discrete = [](void* , wl_pointer* , uint32_t , int32_t ) {},
        #if defined(WL_POINTER_AXIS_VALUE120_SINCE_VERSION)
            .axis_value120 = [](void* theData, wl_pointer* , uint32_t theAxis, int32_t theValue120) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                if (theAxis != WL_POINTER_AXIS_VERTICAL_SCROLL || theValue120 == 0) {
                    return;
                }
                aThis->myStEvent.Type = stEvent_Scroll;
                aThis->myStEvent.Scroll.Time   = aThis->getEventTime(); // not time from event?
                aThis->myStEvent.Scroll.PointX = aThis->myMousePt.x();
                aThis->myStEvent.Scroll.PointY = aThis->myMousePt.y();
                aThis->myStEvent.Scroll.StepsX = 0;
                aThis->myStEvent.Scroll.StepsY = -(theValue120 / 120);
                aThis->myStEvent.Scroll.DeltaX = 0.0;
                aThis->myStEvent.Scroll.DeltaY = aThis->myStEvent.Scroll.StepsY;
                aThis->myStEvent.Scroll.IsFromMultiTouch = false;
                aThis->signals.onScroll->emit(aThis->myStEvent.Scroll);
            },
            .axis_relative_direction = [](void* , wl_pointer* , uint32_t , uint32_t ) {
                // to suppress warning
            },
        #endif
        };
        wl_pointer_add_listener(aPointer, &aPointerListener, this);
        myWlInput.Pointer = aPointer;
    }
    wl_keyboard* aKeyboard = myMaster.stWlDisplay->getWlKeyboard();
    if ((theSeatCaps & WL_SEAT_CAPABILITY_KEYBOARD) == 0) {
        aKeyboard = nullptr;
        myWlInput.Keyboard = nullptr;
    }
    if (aKeyboard != nullptr && aKeyboard != myWlInput.Keyboard) {
        ST_DEBUG_LOG("WL: attach keyboard listener");
        static const wl_keyboard_listener aKeyboardListener = {
            .keymap = [](void* theData, wl_keyboard* , uint32_t theFormat, int32_t theFd, uint32_t theSize) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                aThis->wlParseKeymap(theFormat, theFd, theSize);
            },
            .enter = [](void* theData, wl_keyboard* , uint32_t , wl_surface* , wl_array* theKeys) {
                StWindowImpl* aThis = (StWindowImpl* )theData;

                const uint32_t* aKeyIter = (const uint32_t* )theKeys->data;
                for (size_t aKeyNb = theKeys->size / sizeof(uint32_t); aKeyNb != 0; --aKeyNb, ++aKeyIter) {
                    // wl_keyboard.key values are evdev codes; xkb keycode = evdev + 8
                    const StVirtKey aVk = stWlKeymapKey2Vk(aThis->myXkbCommon.Keymap, aThis->myXkbCommon.State, xkb_keycode_t(*aKeyIter) + 8);
                    if (aVk != ST_VK_NULL) {
                        aThis->myKeysState.keyDown(aVk, aThis->getEventTime());
                    }
                }
            },
            .leave = [](void* theData, wl_keyboard* , uint32_t , wl_surface* ) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                aThis->wlKeyRepeatReset();
                aThis->handleFocusLost();
            },
            .key = [](void* theData, wl_keyboard* , uint32_t , uint32_t theTime,
                      uint32_t theKey, uint32_t theState) {
                ((StWindowImpl* )theData)->wlHandleKey(theTime, theKey, theState);
            },
            .modifiers = [](void* theData, wl_keyboard* , uint32_t ,
                            uint32_t theDepressed, uint32_t theLatched, uint32_t theLocked,
                            uint32_t theGroup) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                if (aThis->myXkbCommon.State != nullptr) {
                    xkb_state_update_mask(aThis->myXkbCommon.State,
                                          theDepressed, theLatched, theLocked,
                                          0, 0, theGroup);
                }
            },
            .repeat_info = [](void* theData, wl_keyboard* , int32_t theRate, int32_t theDelay) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                // the compositor does not auto-repeat keys itself - the client is expected to synthesize repeats
                ST_DEBUG_LOG("WL: keyboard repeat rate " + StString(theRate) + " Hz, delay " + StString(theDelay) + " ms");
                aThis->myWlKeyRepeat.RateHz  = theRate;
                aThis->myWlKeyRepeat.DelayMs = theDelay;
                if (theRate <= 0) {
                    aThis->wlKeyRepeatReset();
                } else if (aThis->myWlKeyRepeat.IsHeld) {
                    // a key is already held down - reschedule it with the new parameters
                    aThis->myWlKeyRepeat.DueTime = aThis->getEventTime() + double(theDelay) * 0.001;
                }
            },
        };
        wl_keyboard_add_listener(aKeyboard, &aKeyboardListener, this);
        myWlInput.Keyboard = aKeyboard;
    }
    wl_touch* aTouch = myMaster.stWlDisplay->getWlTouch();
    if ((theSeatCaps & WL_SEAT_CAPABILITY_TOUCH) == 0) {
        aTouch = nullptr;
        myWlInput.Touch = nullptr;
    }
    if (aTouch != nullptr && aTouch != myWlInput.Touch) {
        ST_DEBUG_LOG("WL: attach touch listener");
        static const wl_touch_listener aTouchListener = {
            .down = [](void* theData, wl_touch* , uint32_t , uint32_t theTime,
                       wl_surface* theSurface, int32_t theId, wl_fixed_t theX, wl_fixed_t theY) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                if (theSurface != aThis->myMaster.hWindowContent.get()) {
                    return;
                }
                aThis->myStEvent.Touch.Time = aThis->getEventTime(theTime);
                aThis->myStEvent.Touch.Type = stEvent_TouchDown;
                const StPointD_t aPos = stWlTouchNormalizedPos(aThis, wl_fixed_to_double(theX), wl_fixed_to_double(theY));
                StTouch aTouch;
                aTouch.Id       = size_t(theId);
                aTouch.DeviceId = 0;
                aTouch.OnScreen = true;
                aTouch.PointX = float(aPos.x());
                aTouch.PointY = float(aPos.y());
                aThis->myStEvent.Touch.removeTouchById(aTouch.Id);
                aThis->myStEvent.Touch.addTouch(aTouch);
                if (aThis->myStEvent.Touch.NbTouches == 1) {
                    // simulate mouse click on the single touch (like Android path)
                    aThis->myMousePt = aPos;
                    aThis->myIsPreciseCursor = false;
                    aThis->myStEvent.Type           = stEvent_MouseDown;
                    aThis->myStEvent.Button.Time    = aThis->myStEvent.Touch.Time;
                    aThis->myStEvent.Button.Button  = ST_MOUSE_LEFT;
                    aThis->myStEvent.Button.Buttons = 0;
                    aThis->myStEvent.Button.PointX  = aPos.x();
                    aThis->myStEvent.Button.PointY  = aPos.y();
                    aThis->signals.onMouseDown->emit(aThis->myStEvent.Button);
                } else if (aThis->myStEvent.Touch.NbTouches == 2) {
                    // emit special event to cancel previously simulated click (like Android path)
                    aThis->myStEvent.Type           = stEvent_MouseCancel;
                    aThis->myStEvent.Button.Time    = aThis->myStEvent.Touch.Time;
                    aThis->myStEvent.Button.Button  = ST_MOUSE_LEFT;
                    aThis->myStEvent.Button.Buttons = 0;
                    aThis->myStEvent.Button.PointX  = aThis->myMousePt.x();
                    aThis->myStEvent.Button.PointY  = aThis->myMousePt.y();
                    aThis->signals.onMouseUp->emit(aThis->myStEvent.Button);
                }
            },
            .up = [](void* theData, wl_touch* , uint32_t , uint32_t theTime, int32_t theId) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                const StTouch aLifted = aThis->myStEvent.Touch.findTouchById(size_t(theId));
                if (!aLifted.isDefined()
                 || !aThis->myStEvent.Touch.removeTouchById(size_t(theId))) {
                    return; // touch was not tracked (e.g. started on another surface)
                }
                aThis->myStEvent.Touch.Time = aThis->getEventTime(theTime);
                aThis->myStEvent.Touch.Type = stEvent_TouchUp;
                if (aThis->myStEvent.Touch.NbTouches == 0) {
                    // mouse unclick on the last touched point (like Android path)
                    const StPointD_t aPos(aLifted.PointX, aLifted.PointY);
                    aThis->myMousePt = aPos;
                    aThis->myIsPreciseCursor = false;
                    aThis->myStEvent.Type           = stEvent_MouseUp;
                    aThis->myStEvent.Button.Time    = aThis->myStEvent.Touch.Time;
                    aThis->myStEvent.Button.Button  = ST_MOUSE_LEFT;
                    aThis->myStEvent.Button.Buttons = 0;
                    aThis->myStEvent.Button.PointX  = aPos.x();
                    aThis->myStEvent.Button.PointY  = aPos.y();
                    aThis->signals.onMouseUp->emit(aThis->myStEvent.Button);
                }
            },
            .motion = [](void* theData, wl_touch* , uint32_t theTime, int32_t theId, wl_fixed_t theX, wl_fixed_t theY) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                StTouch aTouch = aThis->myStEvent.Touch.findTouchById(size_t(theId));
                if (!aTouch.isDefined()) {
                    return; // touch was not tracked (e.g. started on another surface)
                }
                aThis->myStEvent.Touch.Time = aThis->getEventTime(theTime);
                if (aThis->myStEvent.Touch.Type != stEvent_TouchDown) {
                    aThis->myStEvent.Touch.Type = stEvent_TouchMove;
                }
                const StPointD_t aPos = stWlTouchNormalizedPos(aThis, wl_fixed_to_double(theX), wl_fixed_to_double(theY));
                for (int aTouchIter = 0; aTouchIter < aThis->myStEvent.Touch.NbTouches; ++aTouchIter) {
                    if (aThis->myStEvent.Touch.Touches[aTouchIter].Id == aTouch.Id) {
                        aThis->myStEvent.Touch.Touches[aTouchIter].PointX = float(aPos.x());
                        aThis->myStEvent.Touch.Touches[aTouchIter].PointY = float(aPos.y());
                    }
                }
                if (aThis->myStEvent.Touch.NbTouches == 1) {
                    // single touch dragging is reported as the mouse move (like Android path)
                    aThis->myMousePt = aPos;
                    aThis->myIsPreciseCursor = false;
                }
            },
            .frame = [](void* theData, wl_touch* ) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                if (aThis->myStEvent.Touch.Type != stEvent_None) {
                    aThis->doTouch(aThis->myStEvent.Touch);
                    aThis->myStEvent.Touch.Type = stEvent_None;
                }
            },
            .cancel = [](void* theData, wl_touch* ) {
                StWindowImpl* aThis = (StWindowImpl* )theData;
                aThis->myStEvent.Touch.Time = aThis->getEventTime();
                aThis->myStEvent.Touch.Type = stEvent_TouchCancel;
                aThis->doTouch(aThis->myStEvent.Touch);
                aThis->myStEvent.Touch.clearTouches();
                aThis->myStEvent.Touch.Type = stEvent_None;
            },
            .shape = [](void* , wl_touch* , int32_t , wl_fixed_t , wl_fixed_t ) {},
            .orientation = [](void* , wl_touch* , int32_t , wl_fixed_t ) {},
        };
        wl_touch_add_listener(aTouch, &aTouchListener, this);
        myWlInput.Touch = aTouch;
    }
}

void StWindowImpl::wlInitDataDevice() {
    if (myMaster.stWlDisplay.isNull()) {
        return;
    }
    wl_data_device_manager* aDataMgr = myMaster.stWlDisplay->getWlDataDeviceManager();
    wl_seat* aSeat = myMaster.stWlDisplay->getWlSeat();
    if (aDataMgr == nullptr || aSeat == nullptr) {
        return;
    }

    myWlDataDevice = wl_data_device_manager_get_data_device(aDataMgr, aSeat);
    if (myWlDataDevice == nullptr) {
        return;
    }
    myWlDataDevVer = (int )wl_data_device_get_version(myWlDataDevice);
    wl_data_device_add_listener(myWlDataDevice, &THE_WL_DATA_DEVICE_LISTENER, this);
}

void StWindowImpl::wlCloseDataDevice() {
    if (myWlDataSource != nullptr) {
        wl_data_source_destroy(myWlDataSource);
        myWlDataSource = nullptr;
    }
    if (myWlSelOffer != nullptr) {
        wl_data_offer_destroy(myWlSelOffer);
        myWlSelOffer = nullptr;
    }
    if (myWlDndOffer != nullptr) {
        wl_data_offer_destroy(myWlDndOffer);
        myWlDndOffer = nullptr;
    }
    if (myWlDataDevice != nullptr) {
        if (wl_data_device_get_version(myWlDataDevice) >= 2) {
            wl_data_device_release(myWlDataDevice);
        }
        myWlDataDevice = nullptr;
    }
    myWlSelMime = "";
    myWlDndMime = "";
}

void StWindowImpl::wlParseKeymap(const uint32_t theFormat,
                                 const int32_t  theFd,
                                 const uint32_t theSize) {
    if (theFormat != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 || theSize == 0) {
        ::close(theFd);
        return;
    }
    // the protocol defines the keymap as a memory-mappable file - prefer mmap(),
    // since read() starts from the current file offset, which some compositors
    // (WSLg) leave at the end after writing the keymap into the descriptor
    std::string aKeyMap;
    void* aMapped = ::mmap(nullptr, theSize, PROT_READ, MAP_PRIVATE, theFd, 0);
    if (aMapped != MAP_FAILED) {
        aKeyMap.assign((const char* )aMapped, theSize);
        ::munmap(aMapped, theSize);
    } else {
        // fall back to reading the descriptor - it might be non-blocking,
        // so wait for readability before each read()
        aKeyMap.resize(theSize);
        size_t aRead = 0;
        while (aRead < theSize) {
            struct pollfd aPfd = {theFd, POLLIN, 0};
            const int aPollRes = ::poll(&aPfd, 1, 3000);
            if (aPollRes < 0) {
                if (errno == EINTR) {
                    continue;
                }
                break;
            } else if (aPollRes == 0) {
                break; // timeout - compositor never wrote the full keymap
            }
            const ssize_t aNbRead = ::read(theFd, &aKeyMap[aRead], theSize - aRead);
            if (aNbRead <= 0) {
                if (aNbRead < 0 && errno == EINTR) {
                    continue;
                }
                break;
            }
            aRead += (size_t )aNbRead;
        }
        if (aRead != theSize) {
            ::close(theFd);
            stError("Wayland, failed reading keyboard keymap");
            return;
        }
    }
    ::close(theFd);

    // keymap has been replaced - the held key meaning might have changed
    wlKeyRepeatReset();

    if (myXkbCommon.Context == nullptr) {
        myXkbCommon.Context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    }
    if (myXkbCommon.Keymap != nullptr) { xkb_keymap_unref(myXkbCommon.Keymap); myXkbCommon.Keymap = nullptr; }
    if (myXkbCommon.State  != nullptr) { xkb_state_unref(myXkbCommon.State);   myXkbCommon.State  = nullptr; }
    if (myXkbCommon.Context == nullptr) {
        stError("Wayland, failed creating xkb context");
        return;
    }
    myXkbCommon.Keymap = xkb_keymap_new_from_string(myXkbCommon.Context, aKeyMap.c_str(),
                                                    XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (myXkbCommon.Keymap == nullptr) {
        stError("Wayland, failed parsing keyboard keymap");
        return;
    }
    myXkbCommon.State = xkb_state_new(myXkbCommon.Keymap);
    if (myXkbCommon.State == nullptr) {
        xkb_keymap_unref(myXkbCommon.Keymap);
        myXkbCommon.Keymap = nullptr;
        stError("Wayland, failed creating xkb state");
    }
}

void StWindowImpl::wlCloseKeyboard() {
    wlKeyRepeatReset();
    if (myXkbCommon.State   != nullptr) { xkb_state_unref(myXkbCommon.State);     myXkbCommon.State   = nullptr; }
    if (myXkbCommon.Keymap  != nullptr) { xkb_keymap_unref(myXkbCommon.Keymap);   myXkbCommon.Keymap  = nullptr; }
    if (myXkbCommon.Context != nullptr) { xkb_context_unref(myXkbCommon.Context); myXkbCommon.Context = nullptr; }
}

void StWindowImpl::wlHandleKey(uint32_t theTime,
                               uint32_t theKey,
                               uint32_t theState) {
    // wl_keyboard.key values are evdev codes
    // (the X11-style offset of 8 is added by clients before xkb lookups - see wl_keyboard.key spec)
    const xkb_keycode_t aXkbKey = xkb_keycode_t(theKey) + 8;
    const uint32_t      aEvdev  = theKey;
    const StVirtKey aVk = stWlKeymapKey2Vk(myXkbCommon.Keymap, myXkbCommon.State, aXkbKey);
    if (aVk == ST_VK_NULL) {
        return;
    }
    myStEvent.Key.Time = getEventTime(theTime);
    myStEvent.Key.VKey = aVk;
    if (theState == WL_KEYBOARD_KEY_STATE_PRESSED) {
        if (myXkbCommon.State != nullptr) {
            // character basing on the actual keyboard layout and modifiers
            myStEvent.Key.Char = xkb_state_key_get_utf32(myXkbCommon.State, aXkbKey);
        } else {
            const bool toShift = myKeysState.isKeyDown(ST_VK_SHIFT);
            myStEvent.Key.Char = stWlKey2Char(aEvdev, toShift);
        }
        postKeyDown(myStEvent);
        wlKeyRepeatStart(aEvdev, aVk, myStEvent.Key.Char);
    } else {
        myStEvent.Key.Char = 0;
        postKeyUp(myStEvent);
        wlKeyRepeatStop(aEvdev);
    }
}

void StWindowImpl::wlKeyRepeatStart(uint32_t  theEvdev,
                                    StVirtKey theVKey,
                                    uint32_t  theChar) {
    if (myWlKeyRepeat.RateHz <= 0
        || theVKey == ST_VK_SHIFT
        || theVKey == ST_VK_CONTROL
        || theVKey == ST_VK_MENU) {
        return; // repeat is not configured by compositor or modifier key held down
    }
    myWlKeyRepeat.IsHeld  = true;
    myWlKeyRepeat.Evdev   = theEvdev;
    myWlKeyRepeat.VKey    = theVKey;
    myWlKeyRepeat.Char    = theChar;
    myWlKeyRepeat.DueTime = getEventTime() + double(myWlKeyRepeat.DelayMs) * 0.001;
}

void StWindowImpl::wlKeyRepeatStop(uint32_t theEvdev) {
    if (myWlKeyRepeat.IsHeld && myWlKeyRepeat.Evdev == theEvdev) {
        myWlKeyRepeat.IsHeld = false; // last pressed key wins
    }
}

void StWindowImpl::wlKeyRepeatReset() {
    myWlKeyRepeat.IsHeld = false;
}

void StWindowImpl::wlKeyRepeatTick() {
    if (!myWlKeyRepeat.IsHeld) {
        return;
    }
    const double aNow = getEventTime();
    for (; myWlKeyRepeat.DueTime <= aNow; ) {
        myWlKeyRepeat.DueTime += 1.0 / double(myWlKeyRepeat.RateHz);
        myStEvent.Key.Time = aNow;
        myStEvent.Key.VKey = myWlKeyRepeat.VKey;
        myStEvent.Key.Char = myWlKeyRepeat.Char;
        postKeyDown(myStEvent);
        //ST_DEBUG_LOG("WL: key repeat VK=" + StString(int(myWlKeyRepeat.VKey)));
    }
}

bool StWindowImpl::wlToClipboard(const StString& theText) {
    if (myMaster.stWlDisplay.isNull() || myMaster.hWlSurface == nullptr) {
        // window is closed!
        return false;
    }
    if (myWlDataDevice == nullptr) {
        // wl_seat global might appear after the initial registry enumeration (WSLg rdprail)
        wlInitDataDevice();
    }
    if (myWlDataDevice == nullptr) {
        return false;
    }

    wl_data_device_manager* aDataMgr = myMaster.stWlDisplay->getWlDataDeviceManager();
    if (aDataMgr == nullptr) {
        return false;
    }

    myTextToCopy = theText;

    if (myWlDataSource != nullptr) {
        wl_data_source_destroy(myWlDataSource);
    }
    myWlDataSource = wl_data_device_manager_create_data_source(aDataMgr);
    if (myWlDataSource == nullptr) {
        return false;
    }
    wl_data_source_add_listener(myWlDataSource, &THE_WL_DATA_SOURCE_LISTENER, this);
    wl_data_source_offer(myWlDataSource, "text/plain;charset=utf-8");
    wl_data_source_offer(myWlDataSource, "text/plain");
    wl_data_device_set_selection(myWlDataDevice, myWlDataSource, myWlSerial);
    wl_display_flush(myMaster.stWlDisplay->getWlDisplay());
    return true;
}

bool StWindowImpl::wlFromClipboard(StString& theText) {
    // Fast path for the selection owned by this client (mirroring X11 implementation):
    // the compositor is not involved. Besides missing .selection echo, reading own
    // selection through the compositor would deadlock - the .send callback for our
    // data source would be queued, but never dispatched from within this blocking call.
    if (myWlDataSource != nullptr
     && !myTextToCopy.isEmpty()) {
        theText = myTextToCopy;
        return true;
    }

    if (myMaster.stWlDisplay.isNull() || myMaster.hWlSurface == nullptr) {
        return false;
    }
    if (myWlDataDevice == nullptr) {
        // wl_seat global might appear after the initial registry enumeration (WSLg rdprail)
        wlInitDataDevice();
    }
    if (myWlSelOffer == nullptr
     || myWlSelMime.isEmpty()) {
        return false;
    }

    int aPipeFds[2] = { -1, -1 };
    if (::pipe(aPipeFds) != 0) {
        return false;
    }
    wl_data_offer_receive(myWlSelOffer, myWlSelMime.toCString(), aPipeFds[1]);
    wl_display_flush(myMaster.stWlDisplay->getWlDisplay());
    ::close(aPipeFds[1]);

    std::string aData;
    stWlReadPipe(aPipeFds[0], aData, 500);
    ::close(aPipeFds[0]);

    if (aData.empty()) {
        return false;
    }

    theText = StString(aData.c_str(), aData.size());
    // keep the offer alive for the repeated pastes of the same selection;
    // wl_data_offer_finish() is a drag-and-drop handshake request and should not
    // be sent for a clipboard selection - the offer will be replaced by .selection
    // event when the selection changes
    return true;
}

void StWindowImpl::wlHandleDrop() {
    if (myWlDndOffer == nullptr) {
        return;
    }
    // TODO - a drop landing on the CSD frame (title bar / resize borders)
    // is still forwarded to the application as a file drop

    wl_data_offer* anOffer = myWlDndOffer;
    myWlDndOffer = nullptr;
    if (myWlDndMime.isEmpty()) {
        wl_data_offer_destroy(anOffer);
        return;
    }

    int aPipeFds[2] = { -1, -1 };
    if (::pipe(aPipeFds) != 0) {
        wl_data_offer_destroy(anOffer);
        return;
    }
    wl_data_offer_receive(anOffer, myWlDndMime.toCString(), aPipeFds[1]);
    wl_display_flush(myMaster.stWlDisplay->getWlDisplay());
    ::close(aPipeFds[1]);

    std::string aData;
    stWlReadPipe(aPipeFds[0], aData, 1000);
    ::close(aPipeFds[0]);

    if (myWlDataDevVer >= 3) {
        wl_data_offer_finish(anOffer);
    }
    wl_data_offer_destroy(anOffer);
    myWlDndMime = "";

    if (!aData.empty()) {
        stWlEmitFileDrop(this, aData.c_str(), getEventTime());
    }
}

// generated from xdg-shell.xml by wayland-scanner 1.22.0
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wattributes"
#endif
#pragma GCC diagnostic ignored "-Wattributes"
#include "xdg-shell-client-protocol-impl.pxx"
// generated from xdg-decoration-unstable-v1.xml by wayland-scanner 1.20.0
#include "xdg-decoration-client-protocol-impl.pxx"

#endif // __linux__ && ST_HAVE_WAYLAND
