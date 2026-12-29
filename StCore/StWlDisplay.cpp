/**
 * StCore, window system independent C++ toolkit for writing OpenGL applications.
 * Copyright © 2024-2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#include "StWlDisplay.h"

#if defined(__linux__) && defined(ST_HAVE_WAYLAND)

#include <StStrings/StLogger.h>

#include <algorithm>
#include <cstdarg>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>

#include <wayland-client.h>
#include <wayland-cursor.h>

// compatibility with libwayland-client headers older than 1.22 (Debian 11/12, Ubuntu 22.04):
// bind objects to the latest version these headers actually know about
#ifndef WL_SURFACE_PREFERRED_BUFFER_SCALE_SINCE_VERSION
    #define WL_SURFACE_PREFERRED_BUFFER_SCALE_SINCE_VERSION 5
#endif
#ifndef WL_POINTER_AXIS_VALUE120_SINCE_VERSION
    #define WL_POINTER_AXIS_VALUE120_SINCE_VERSION 7
#endif
#ifndef WL_DATA_DEVICE_MANAGER_VERSION
    #define WL_DATA_DEVICE_MANAGER_VERSION 3
#endif

// generated from xdg-shell.xml by wayland-scanner 1.22.0
#include "xdg-shell-client-protocol.pxx"
// generated from xdg-decoration-unstable-v1.xml by wayland-scanner 1.20.0
#include "xdg-decoration-client-protocol.pxx"

StWlDisplay::StWlDisplay() {
    //
}

StWlDisplay::~StWlDisplay() {
    close();
}

void StWlDisplay::close() {
    // destruct in reversed order, as some objects become invalid after deletion of parent
    myCursor.WlSurface.reset();
    myCursor.WlTheme.reset();

    myWlPointer.reset();
    myWlKeyboard.reset();
    myWlTouch.reset();
    mySeatCaps = 0;

    myWlCompositor = nullptr;
    myWlShm        = nullptr;
    myWlSeat       = nullptr;
    myWlXdgWmBase  = nullptr;
    myWlDecorMgr   = nullptr;
    myWlDataDevMgr = nullptr;
    myWlSubComp    = nullptr;
    myCursor.WlImage = nullptr;
    myCursor.Scale = 1;
    myCursor.SurfScale = 1;
    myWlOutputs.clear();

    myWlDisplay.reset();
}

void StWlDisplay::removeGlobal(const uint32_t theId) {
    if (myWlIdSeat == theId) {
        myWlIdSeat = 0;
        mySeatCaps = 0;
        // proxies created from the seat stay valid server-side and should be destroyed by the client
        myWlPointer.reset();
        myWlKeyboard.reset();
        myWlTouch.reset();
        myWlSeat = nullptr;
        signals.onSeatCapabilities.emit(0);
        return;
    }
    if (myWlIdCompositor == theId) {
        myWlIdCompositor = 0;
        myWlCompositor = nullptr;
        return;
    }
    if (myWlIdShm == theId) {
        myWlIdShm = 0;
        myWlShm = nullptr;
        return;
    }
    if (myWlIdXdgWmBase == theId) {
        myWlIdXdgWmBase = 0;
        myWlXdgWmBase = nullptr;
        return;
    }
    if (myWlIdDecorMgr == theId) {
        myWlIdDecorMgr = 0;
        myWlDecorMgr = nullptr;
        return;
    }
    if (myWlIdDataDevMgr == theId) {
        myWlIdDataDevMgr = 0;
        myWlDataDevMgr = nullptr;
        return;
    }
    if (myWlIdSubComp == theId) {
        myWlIdSubComp = 0;
        myWlSubComp = nullptr;
        return;
    }
    for (size_t anIter = 0; anIter < myWlOutputs.size(); ++anIter) {
        if (myWlOutputs[anIter].Id == theId) {
            myWlOutputs.erase(myWlOutputs.begin() + anIter);
            return;
        }
    }
}

int StWlDisplay::getFileDescriptor() const {
    return (myWlDisplay != nullptr) ? wl_display_get_fd(myWlDisplay.get()) : -1;
}

int StWlDisplay::flush() {
    if (myWlDisplay == nullptr) {
        return -1;
    }
    const int aNbEvents = wl_display_dispatch_pending(myWlDisplay.get());
    wl_display_flush(myWlDisplay.get());
    return aNbEvents;
}

int32_t StWlDisplay::getOutputScale(const wl_output* theOutput) const {
    for (const WlOutputInfo& anOutput : myWlOutputs) {
        if (anOutput.Output == theOutput) {
            return anOutput.Scale;
        }
    }
    return 1;
}

wl_output* StWlDisplay::getFirstOutput() const {
    return (!myWlOutputs.empty()) ? myWlOutputs[0].Output : nullptr;
}

wl_output* StWlDisplay::getOutputAt(const StPointI_t& thePoint) const {
    for (const WlOutputInfo& anOutput : myWlOutputs) {
        const int32_t aScale  = std::max(anOutput.Scale, 1);
        const int32_t aWidth  = anOutput.ModeW / aScale;
        const int32_t aHeight = anOutput.ModeH / aScale;
        if (aWidth > 0 && aHeight > 0
         && thePoint.x() >= anOutput.PosX && thePoint.x() < anOutput.PosX + aWidth
         && thePoint.y() >= anOutput.PosY && thePoint.y() < anOutput.PosY + aHeight) {
            return anOutput.Output;
        }
    }
    return getFirstOutput();
}

StRectI_t StWlDisplay::getOutputRect(const wl_output* theOutput) const {
    for (const WlOutputInfo& anOutput : myWlOutputs) {
        if (anOutput.Output == theOutput) {
            const int32_t aScale  = std::max(anOutput.Scale, 1);
            const int32_t aWidth  = anOutput.ModeW / aScale;
            const int32_t aHeight = anOutput.ModeH / aScale;
            if (aWidth > 0 && aHeight > 0) {
                return StRectI_t(anOutput.PosY, anOutput.PosY + aHeight,
                                 anOutput.PosX, anOutput.PosX + aWidth);
            }
            break;
        }
    }
    return StRectI_t();
}

bool StWlDisplay::probeServer(bool& theHasDecorations) {
    theHasDecorations = false;
    wl_display* aDisplay = wl_display_connect(nullptr);
    if (aDisplay == nullptr) {
        return false;
    }

    static const wl_registry_listener THE_WL_REGISTRY_LISTENER = {
        .global =
            [](void* theData, wl_registry* , uint32_t, const char* theInterface, uint32_t) {
                if (::strcmp(theInterface, "zxdg_decoration_manager_v1") == 0) {
                    *(bool *)theData = true;
                }
            },
        .global_remove = [](void *, wl_registry *, uint32_t) {},
    };

    wl_registry* aRegistry = wl_display_get_registry(aDisplay);
    wl_registry_add_listener(aRegistry, &THE_WL_REGISTRY_LISTENER, &theHasDecorations);
    wl_display_roundtrip(aDisplay);
    wl_registry_destroy(aRegistry);
    wl_display_disconnect(aDisplay);
    return true;
}

bool StWlDisplay::open() {
    close();

    // clipboard data is served via pipes - the requesting client might die before
    // reading the whole content; ignore SIGPIPE so that ::write() just returns EPIPE
    ::signal(SIGPIPE, SIG_IGN);

    wl_log_set_handler_client([](const char* theFormat, va_list theArgList) {
        char aBuffer[1024] = {};
        vsnprintf(aBuffer, sizeof(aBuffer), theFormat, theArgList);
        ST_ERROR_LOG("Wayland: " + StString(aBuffer));
    });

    myWlDisplay.reset(wl_display_connect(nullptr),
                      [](wl_display* theDisp) { theDisp != nullptr ? wl_display_disconnect(theDisp) : (void)theDisp; });
    if (myWlDisplay == nullptr) {
        ST_ERROR_LOG("StWlDisplay, could not connect to Wayland server");
        return false;
    }

    static const wl_registry_listener aWlListener = {
        .global = [](void* theData,
                     wl_registry* theRegistry,
                     uint32_t     theId,
                     const char*  theInterface,
                     uint32_t     theVersion) {
            StWlDisplay* aThis = (StWlDisplay* )theData;
            ST_DEBUG_LOG("WL global #" + StString(theId) + " '" + StString(theInterface) + "' v" + StString(theVersion));
            if (::strcmp(theInterface, "wl_compositor") == 0) {
                // version of compositor interface defines version of created wl_surface from it
                static const uint32_t aTopCompVer = WL_SURFACE_PREFERRED_BUFFER_SCALE_SINCE_VERSION;
                aThis->myWlCompositor = (wl_compositor* )wl_registry_bind(theRegistry, theId, &wl_compositor_interface,
                                                                          std::min(theVersion, aTopCompVer));
                aThis->myWlIdCompositor = theId;
                return;
            }
            if (::strcmp(theInterface, "wl_shm") == 0) {
                aThis->myWlShm = (wl_shm* )wl_registry_bind(theRegistry, theId, &wl_shm_interface, 1);
                aThis->myWlIdShm = theId;
                return;
            }
            if (::strcmp(theInterface, "wl_output") == 0) {
                // we need at least WL_OUTPUT_SCALE_SINCE_VERSION
                WlOutputInfo anOutput = {};
                anOutput.Id     = theId;
                anOutput.Output = (wl_output* )wl_registry_bind(theRegistry, theId, &wl_output_interface,
                                                                std::min(theVersion, (uint32_t )WL_OUTPUT_NAME_SINCE_VERSION));
                anOutput.Scale  = 1;
                aThis->myWlOutputs.push_back(anOutput);

                static const wl_output_listener anOutListener = {
                    .geometry = [](void* theData, wl_output* theOutput, int32_t theX, int32_t theY,
                                   int32_t , int32_t , int32_t ,
                                   const char* , const char* , int32_t ) {
                        StWlDisplay* aThis = (StWlDisplay* )theData;
                        for (WlOutputInfo& anOutIter : aThis->myWlOutputs) {
                            if (anOutIter.Output == theOutput) {
                                anOutIter.PosX = theX;
                                anOutIter.PosY = theY;
                                break;
                            }
                        }
                    },
                    .mode = [](void* theData, wl_output* theOutput, uint32_t theFlags, int32_t theW, int32_t theH, int32_t ) {
                        StWlDisplay* aThis = (StWlDisplay* )theData;
                        if ((theFlags & WL_OUTPUT_MODE_CURRENT) == 0) {
                            return;
                        }
                        for (WlOutputInfo& anOutIter : aThis->myWlOutputs) {
                            if (anOutIter.Output == theOutput) {
                                anOutIter.ModeW = theW;
                                anOutIter.ModeH = theH;
                                break;
                            }
                        }
                    },
                    .done  = [](void* , wl_output* ) {},
                    .scale = [](void* theData, wl_output* theOutput, int32_t theFactor) {
                        StWlDisplay* aThis = (StWlDisplay* )theData;
                        for (WlOutputInfo& anOutIter : aThis->myWlOutputs) {
                            if (anOutIter.Output == theOutput) {
                                anOutIter.Scale = theFactor;
                                break;
                            }
                        }
                    },
                    .name = [](void* , wl_output* , const char* ) {
                        //
                    },
                    .description = [](void* , wl_output* , const char* ) {
                        //
                    }
                };
                wl_output_add_listener(anOutput.Output, &anOutListener, aThis);
                return;
            }
            if (::strcmp(theInterface, "wl_data_device_manager") == 0) {
                aThis->myWlDataDevMgr = (wl_data_device_manager* )wl_registry_bind(theRegistry, theId, &wl_data_device_manager_interface,
                                                                                   std::min(theVersion, (uint32_t )WL_DATA_DEVICE_MANAGER_VERSION));
                aThis->myWlIdDataDevMgr = theId;
                return;
            }
            if (::strcmp(theInterface, "wl_subcompositor") == 0) {
                aThis->myWlSubComp = (wl_subcompositor* )wl_registry_bind(theRegistry, theId, &wl_subcompositor_interface, 1);
                aThis->myWlIdSubComp = theId;
                return;
            }
            if (::strcmp(theInterface, "wl_seat") == 0) {
                if (aThis->myWlSeat != nullptr) {
                    // seat removal is handled in removeGlobal() - avoid leaking the old proxy on duplicates
                    return;
                }
                aThis->myWlSeat = (wl_seat* )wl_registry_bind(theRegistry, theId, &wl_seat_interface,
                                                              std::min(theVersion, (uint32_t )WL_POINTER_AXIS_VALUE120_SINCE_VERSION));
                aThis->myWlIdSeat = theId;

                static const wl_seat_listener aSeatListener = {
                    .capabilities = [](void* theData, wl_seat* theSeat, uint32_t theCaps) {
                        StWlDisplay* aThis = (StWlDisplay* )theData;
                        if (aThis->mySeatCaps == theCaps) {
                            return; // compositor may re-emit the same mask
                        }
                        aThis->mySeatCaps = theCaps;
                        if ((theCaps & WL_SEAT_CAPABILITY_POINTER) != 0 && aThis->myWlPointer == nullptr) {
                            aThis->myWlPointer.reset(wl_seat_get_pointer(theSeat),
                                                     [](wl_pointer* theObj) { theObj != nullptr ? wl_pointer_destroy(theObj) : (void)theObj; });
                        } else if ((theCaps & WL_SEAT_CAPABILITY_POINTER) == 0 && aThis->myWlPointer != nullptr) {
                            aThis->myWlPointer.reset();
                        }
                        if ((theCaps & WL_SEAT_CAPABILITY_KEYBOARD) != 0 && aThis->myWlKeyboard == nullptr) {
                            aThis->myWlKeyboard.reset(wl_seat_get_keyboard(theSeat),
                                                      [](wl_keyboard* theObj) { theObj != nullptr ? wl_keyboard_destroy(theObj) : (void)theObj; });
                        } else if ((theCaps & WL_SEAT_CAPABILITY_KEYBOARD) == 0 && aThis->myWlKeyboard != nullptr) {
                            aThis->myWlKeyboard.reset();
                        }
                        if ((theCaps & WL_SEAT_CAPABILITY_TOUCH) != 0 && aThis->myWlTouch == nullptr) {
                            aThis->myWlTouch.reset(wl_seat_get_touch(theSeat),
                                                   [](wl_touch* theObj) { theObj != nullptr ? wl_touch_destroy(theObj) : (void)theObj; });
                        } else if ((theCaps & WL_SEAT_CAPABILITY_TOUCH) == 0 && aThis->myWlTouch != nullptr) {
                            aThis->myWlTouch.reset();
                        }
                        // objects created from the seat might appear after the window is opened -
                        // let the listeners (re-)attach to the new input devices
                        aThis->signals.onSeatCapabilities.emit(theCaps);
                    },
                    .name = [](void* , wl_seat* , const char* ) {}
                };
                wl_seat_add_listener(aThis->myWlSeat, &aSeatListener, aThis);
                return;
            }
            if (::strcmp(theInterface, xdg_wm_base_interface.name) == 0) {
                static const xdg_wm_base_listener anXdgBaseListener = {
                    .ping = [](void* , xdg_wm_base* theXdgWmBase, uint32_t theSerial) {
                        xdg_wm_base_pong(theXdgWmBase, theSerial);
                    }
                };

                aThis->myWlXdgWmBase = (xdg_wm_base* )wl_registry_bind(theRegistry, theId, &xdg_wm_base_interface, 1);
                aThis->myWlIdXdgWmBase = theId;
                xdg_wm_base_add_listener(aThis->myWlXdgWmBase, &anXdgBaseListener, aThis);
                return;
            }
            if (::strcmp(theInterface, zxdg_decoration_manager_v1_interface.name) == 0) {
                aThis->myWlDecorMgr = (zxdg_decoration_manager_v1* )wl_registry_bind(theRegistry, theId, &zxdg_decoration_manager_v1_interface, 1);
                aThis->myWlIdDecorMgr = theId;
                return;
            }
        },
        .global_remove = [](void* theData, wl_registry* , uint32_t theId) {
            ((StWlDisplay* )theData)->removeGlobal(theId);
        }
    };

    wl_registry* aWlRegistry = wl_display_get_registry(myWlDisplay.get());
    wl_registry_add_listener(aWlRegistry, &aWlListener, this);
    // call attached listeners
    wl_display_dispatch(myWlDisplay.get());
    wl_display_roundtrip(myWlDisplay.get());

    // summary of Wayland server capabilities
    constexpr char const* THE_CHECKBOX[2] = {"\xe2\x98\x90", "\xe2\x98\x91"};
    (void)THE_CHECKBOX;
    ST_DEBUG_LOG("WL: " + THE_CHECKBOX[myWlSeat != nullptr] + " wl_seat");
    ST_DEBUG_LOG("WL: " + THE_CHECKBOX[myWlDecorMgr != nullptr] + " zxdg_decoration_manager_v1");
    if (myWlDecorMgr == nullptr && myWlSubComp == nullptr) {
        ST_DEBUG_LOG("WL: " + THE_CHECKBOX[myWlDecorMgr != nullptr] + " wl_subcompositor (for CSD)");
    }

    // duplicates StSearchMonitors output
    /*size_t anOutId = 0;
    for (const WlOutputInfo& anOutIter : myWlOutputs) {
        ST_DEBUG_LOG("WL output #" + StString(int(anOutId++)) + ": "
                   + StString(anOutIter.ModeW) + "x" + StString(anOutIter.ModeH)
                   + " scale " + StString(anOutIter.Scale)
                   + " at (" + StString(anOutIter.PosX) + ";" + StString(anOutIter.PosY) + ")");
    }*/

    if (myWlCompositor == nullptr || myWlXdgWmBase == nullptr) {
        ST_ERROR_LOG("StWlDisplay, Wayland server has no compositor or XDG shell support");
        close();
        return false;
    }
    return true;
}

void StWlDisplay::setCursor(wl_pointer* thePointer,
                            uint32_t    theSerial,
                            double      theScale,
                            const char* theCursorName) {
    const char* aName = (theCursorName != nullptr) ? theCursorName : "left_ptr";
    const int32_t aCursorScale = (int32_t )(theScale + 0.5);
    if (myCursor.Scale != aCursorScale) {
        myCursor.WlSurface.reset();
        myCursor.WlTheme.reset();
        myCursor.Name = nullptr;
    }
    myCursor.Scale = aCursorScale;

    if (myCursor.WlTheme == nullptr && myWlShm != nullptr) {
        myCursor.WlTheme.reset(wl_cursor_theme_load(nullptr, 24 * aCursorScale, myWlShm),
                               [](wl_cursor_theme* theObj) { theObj != nullptr ? wl_cursor_theme_destroy(theObj) : (void)theObj; });
    }
    if (myCursor.WlTheme == nullptr) {
        return;
    }

    if (myCursor.WlSurface == nullptr) {
        myCursor.WlSurface.reset(wl_compositor_create_surface(myWlCompositor),
                                 [](wl_surface* theSurf) { theSurf != nullptr ? wl_surface_destroy(theSurf) : (void)theSurf; });
        if (myCursor.WlSurface == nullptr) {
            return;
        }

        myCursor.SurfScale = setWlSurfaceBufferScale(myCursor.WlSurface.get(), aCursorScale);
        myCursor.Name = nullptr; // the new surface has no buffer attached yet
    }

    if (myCursor.WlImage == nullptr
     || myCursor.Name == nullptr
     || ::strcmp(myCursor.Name, aName) != 0) {
        wl_cursor* aCursor = wl_cursor_theme_get_cursor(myCursor.WlTheme.get(), aName);
        if (aCursor == nullptr) {
            aCursor = wl_cursor_theme_get_cursor(myCursor.WlTheme.get(), "left_ptr");
        }
        if (aCursor == nullptr || aCursor->images[0] == nullptr) {
            return;
        }
        myCursor.WlImage = aCursor->images[0];
        wl_surface_attach(myCursor.WlSurface.get(), wl_cursor_image_get_buffer(myCursor.WlImage), 0, 0);
        // a commit without damage leaves the previous buffer content unchanged,
        // so the compositor would keep displaying the old cursor image
        if (wl_surface_get_version(myCursor.WlSurface.get()) >= WL_SURFACE_DAMAGE_BUFFER_SINCE_VERSION) {
            wl_surface_damage_buffer(myCursor.WlSurface.get(), 0, 0,
                                     myCursor.WlImage->width, myCursor.WlImage->height);
        } else {
            wl_surface_damage(myCursor.WlSurface.get(), 0, 0,
                              myCursor.WlImage->width / myCursor.SurfScale,
                              myCursor.WlImage->height / myCursor.SurfScale);
        }
        wl_surface_commit(myCursor.WlSurface.get());
        myCursor.Name = aName;
    }

    // hotspot is expected in surface-local units, while the cursor image
    // holds it in buffer pixels scaled by wl_surface_set_buffer_scale()
    wl_pointer_set_cursor(thePointer, theSerial, myCursor.WlSurface.get(),
                          myCursor.WlImage->hotspot_x / myCursor.SurfScale,
                          myCursor.WlImage->hotspot_y / myCursor.SurfScale);
}

bool StWlDisplay::isWlSurfaceBufferScalable(wl_surface* theSurf) const {
    return wl_surface_get_version(theSurf) >= WL_SURFACE_SET_BUFFER_SCALE_SINCE_VERSION;
}

int32_t StWlDisplay::setWlSurfaceBufferScale(wl_surface* theSurf, int32_t theScale) {
    if (isWlSurfaceBufferScalable(theSurf)) {
        wl_surface_set_buffer_scale(theSurf, theScale);
        return theScale;
    }
    return 1;
}

std::shared_ptr<wl_shm_pool> StWlDisplay::wlCreateShmPool(wl_shm*   theShm,
                                                          const int theSize,
                                                          void*&    theMMap) {
    char aPath[] = "/tmp/sview-wl-XXXXXX";
    int aFd = ::mkstemp(aPath);
    if (aFd < 0) {
        return nullptr;
    }

    ::unlink(aPath);
    if (::ftruncate(aFd, theSize) != 0) {
        ::close(aFd);
        return nullptr;
    }

    void* aMap = ::mmap(nullptr, (size_t )theSize, PROT_READ | PROT_WRITE, MAP_SHARED, aFd, 0);
    if (aMap == MAP_FAILED) {
        ::close(aFd);
        return nullptr;
    }

    std::shared_ptr<wl_shm_pool> aPool;
    aPool.reset(wl_shm_create_pool(theShm, aFd, theSize),
                [](wl_shm_pool* theP) { theP != nullptr ? wl_shm_pool_destroy(theP) : (void)theP; });

    ::close(aFd); // the compositor has duplicated the descriptor
    if (aPool.get() == nullptr) {
        ::munmap(aMap, (size_t )theSize);
        return nullptr;
    }

    theMMap = aMap;
    return aPool;
}

#endif // __linux__ && ST_HAVE_WAYLAND
