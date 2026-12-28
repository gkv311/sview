/**
 * StCore, window system independent C++ toolkit for writing OpenGL applications.
 * Copyright © 2007-2022 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __StWinHandles_h_
#define __StWinHandles_h_

#ifdef _WIN32
    #include <windows.h>   // header file for Windows
#elif defined(__ANDROID__)
    #include <EGL/egl.h>
    #include <android/native_window.h>
    #include <android/window.h>
#elif defined(ST_HAVE_WAYLAND)
    // EGL_NO_X11 should be defined before EGL headers
    // to get wl_egl_window as EGLNativeWindowType
    #ifndef EGL_NO_X11
        #define EGL_NO_X11
    #endif
    #include <EGL/egl.h>
  #if !defined(ST_HAVE_EGL) || defined(ST_WINDOW_BOTH)
    // exclude modern definitions and system-provided glext.h, should be defined before gl.h inclusion
    #ifndef GL_GLEXT_LEGACY
        #define GL_GLEXT_LEGACY
    #endif
    #ifndef GLX_GLXEXT_LEGACY
        #define GLX_GLXEXT_LEGACY
    #endif
    #include <GL/glx.h>
  #endif
#elif defined(ST_HAVE_EGL)
    #include <EGL/egl.h>
#elif defined(__APPLE__)
    #include "StCocoaView.h"
    #include "StCocoaWin.h"
#elif defined(__linux__)
    // exclude modern definitions and system-provided glext.h, should be defined before gl.h inclusion
    #ifndef GL_GLEXT_LEGACY
        #define GL_GLEXT_LEGACY
    #endif
    #ifndef GLX_GLXEXT_LEGACY
        #define GLX_GLXEXT_LEGACY
    #endif
    #include <GL/glx.h>
#endif

#if defined(ST_HAVE_WAYLAND)
#include "StWlDisplay.h"
#endif
#if !defined(ST_HAVE_WAYLAND) || defined(ST_WINDOW_BOTH)
#include "StXDisplay.h"
#endif
#include <StStrings/StString.h>
#include <StCore/StWinErrorCodes.h>
#include <StCore/StWindow.h>
#include <StThreads/StMutex.h>
#include <StThreads/StCondition.h>
#include <StTemplates/StRect.h>

#ifndef __APPLE__
/**
 * Wrapper over OpenGL rendering context.
 */
class StWinGlrc {

        public:

    /**
     * Create OpenGL Rendering Context for specified Device Context.
     */
#if defined(ST_HAVE_EGL) || defined(__ANDROID__)
    ST_LOCAL StWinGlrc(EGLDisplay theDisplay,
                       const bool theDebugCtx,
                       int8_t     theGlColorSize,
                       int8_t     theGlDepthSize,
                       int8_t     theGlStencilSize,
                       EGLContext theShareCtx      = EGL_NO_CONTEXT,
                       const bool theToOwnDisplay  = true);
#endif
#if defined(_WIN32)
    ST_LOCAL StWinGlrc(HDC theDC, HGLRC theRC);
#elif !defined(ST_HAVE_EGL) && !defined(__ANDROID__) || defined(ST_WINDOW_BOTH)
    ST_LOCAL StWinGlrc(StHandle<StXDisplay>& theDisplay,
                       const bool            theDebugCtx,
                       const GLXContext      theShareCtx = nullptr);
#endif

    /**
     * Destructor.
     */
    ST_LOCAL ~StWinGlrc();

    /**
     * @return true if handle is not NULL.
     */
    ST_LOCAL bool isValid() const {
#if defined(ST_WINDOW_BOTH)
        return myRC != NULL || myEglRC != EGL_NO_CONTEXT;
#elif defined(ST_HAVE_EGL) || defined(__ANDROID__)
        return myEglRC != EGL_NO_CONTEXT;
#else
        return myRC != NULL;
#endif
    }

    /**
     * Activate this OpenGL context within specified Device Context.
     * Device Context should have the one used on construction of this Rendering Context
     * or have the same Pixel Format.
     */
#if defined(ST_HAVE_EGL) || defined(__ANDROID__)
    ST_LOCAL bool makeCurrent(EGLSurface theSurface);
#endif
#if defined(_WIN32)
    ST_LOCAL bool makeCurrent(HDC theDC);
    ST_LOCAL bool isCurrent  (HDC theDC) const;
#elif !defined(ST_HAVE_EGL) && !defined(__ANDROID__) || defined(ST_WINDOW_BOTH)
    ST_LOCAL bool makeCurrent(GLXDrawable theDrawable);
#endif

#if defined(ST_HAVE_EGL) || defined(__ANDROID__)
    /**
     * EGL display connection
     */
    ST_LOCAL EGLDisplay getDisplay() const { return myEglDisplay; }

    /**
     * EGL configuration
     */
    ST_LOCAL EGLConfig  getConfig()  const { return myEglConfig;  }

    /**
     * EGL rendering context.
     */
    ST_LOCAL EGLContext getEglContext() const { return myEglRC; }

    /**
     * Return true if the EGL display supports EGL_KHR_gl_colorspace
     * together with EGL_EXT_gl_colorspace_display_p3.
     */
    ST_LOCAL bool hasP3ColorspaceExt() const;

    /**
     * Return EGL surface attribute list applying the requested output colorspace,
     * or NULL when no special attributes are needed (standard sRGB drawable).
     */
    ST_LOCAL const EGLint* colorspaceAttribs(StWinColorSpace theColorSpace) const;
#endif
#if defined(_WIN32)
    /**
     * WinAPI Rendering Context handle.
     */
    ST_LOCAL HGLRC getRenderContext() const { return myRC; }
#elif !defined(ST_HAVE_EGL) && !defined(__ANDROID__) || defined(ST_WINDOW_BOTH)
    /**
     * X-GLX rendering context.
     */
    ST_LOCAL GLXContext getRenderContext() const { return myRC; }
#endif

        private:

#if defined(ST_HAVE_EGL) || defined(__ANDROID__)
    EGLDisplay myEglDisplay = EGL_NO_DISPLAY;  //!< EGL display connection
    EGLConfig  myEglConfig  = nullptr;         //!< EGL configuration
    EGLContext myEglRC      = EGL_NO_CONTEXT;  //!< EGL rendering context
    bool       myOwnDisplay = true;            //!< display ownership (shared context uses the display of the master one)
#endif
#if defined(_WIN32)
    HGLRC      myRC = NULL; //!< WinAPI Rendering Context handle
#elif !defined(ST_HAVE_EGL) && !defined(__ANDROID__) || defined(ST_WINDOW_BOTH)
    Display*   myDisplay = nullptr; //!< display connection
    GLXContext myRC      = 0;       //!< X-GLX rendering context
#endif
};

// just short typedef for handle
typedef StHandle<StWinGlrc> StWinGlrcH;

#endif

/**
 * This class represent cumulative system-dependent
 * windows' and GL rendering contexts' handles.
 * Class DO NOT represents methods for creating
 * those handles, but give full access for them.
 */
class StWinHandles {

        public:

    /**
     * Creates NULL-handles.
     */
    ST_LOCAL StWinHandles();

    ST_LOCAL ~StWinHandles();

    /**
     * Do swap GL frame buffers (quad-buffer / double-buffer).
     */
    ST_LOCAL void glSwap();

    /**
     * Make active this GL rendering context.
     * @return true on success.
     */
    ST_LOCAL bool glMakeCurrent();

    /**
     * Create 1 or 2 GL rendering contexts (and share them)
     * for opened windows handles.
     */
    ST_LOCAL int glCreateContext(StWinHandles*      theSlave,
                                 const StRectI_t&   theRect,
                                 const int          theColorSize,
                                 const int          theDepthSize,
                                 const int          theStencilSize,
                                 const bool         theIsQuadStereo,
                                 const bool         theDebugCtx,
                                 StWinColorSpace    theColorSpace = ST_WIN_COLORSPACE_SRGB);

    /**
     * Close all handles.
     */
    ST_LOCAL bool close();

#ifdef _WIN32
    /**
     * Got the unique class name.
     */
    ST_LOCAL static StStringUtfWide getNewClassName();

    /**
     * Register window class with specified name.
     * @param theName class name
     * @param theProc callback function
     * @return true on success
     */
    ST_LOCAL static bool registerClass(const StStringUtfWide& theName,
                                       WNDPROC                theProc);

    /**
     * Register window classes.
     */
    ST_LOCAL bool registerClasses(StWinHandles* theSlave,
                                  WNDPROC       theProc);

    /**
     * Unregister window class with specified name.
     * @param theName class name, will be cleared on success
     * @return true on success
     */
    ST_LOCAL static bool unregisterClass(StStringUtfWide& theName);

    /**
     * Destroy window.
     */
    ST_LOCAL static bool destroyWindow(HWND& theWindow);

#elif defined(__ANDROID__)
    //
#elif defined(__linux__)
  #if !defined(ST_HAVE_WAYLAND) || defined(ST_WINDOW_BOTH)
    /**
     * Fast link
     */
    ST_LOCAL Display* getDisplay() const {
        return stXDisplay.isNull() ? NULL : stXDisplay->hDisplay;
    }

    /**
     * Announce XDND support.
     */
    ST_LOCAL void setupXDND();

    /**
     * Setup empty cursor (hide cursor).
     * Call XUndefineCursor to revert changes.
     */
    ST_LOCAL void setupNoCursor();
  #endif
#endif

        public:

#ifdef _WIN32
    size_t          ThreadWnd = 0;  //!< id of the thread, in wich window was created
    StCondition     EventMsgThread; //!< special event to check message thread active state
    HWND            hWindow = 0;    // WinAPI windows' handles
    HWND            hWindowGl = 0;
    HWND            hWinTmp = 0;    // temporary window
    StStringUtfWide ClassBase;      //!< WinAPI classes' names
    StStringUtfWide ClassGL;
    StStringUtfWide ClassTmp;
    ATOM            myMKeyStop = 0;
    ATOM            myMKeyPlay = 0;
    ATOM            myMKeyPrev = 0;
    ATOM            myMKeyNext = 0;

    StMutex         myMutex;
    size_t          ThreadGL = 0; //!< id of the thread, in which rendering contexts were created
    HDC             hDC = 0;      //!< WinAPI Device Descriptor handle
    StWinGlrcH      hRC;          //!< WinAPI Rendering Context handle
#elif defined(__APPLE__)
    StCocoaWin*     hWindow = nullptr;
    StCocoaView*    hViewGl = nullptr;
#elif defined(__ANDROID__)
    ANativeWindow*  hWindowGl = nullptr;
    StWinGlrcH      hRC;
#elif defined(__linux__)
  #if defined(ST_HAVE_WAYLAND)
    std::shared_ptr<wl_surface>    hWlSurface;    //!< main surface (receives input events)
    std::shared_ptr<wl_surface>    hWindowContent;//!< content surface for client-side decorations (CSD)
    std::shared_ptr<wl_egl_window> hWlEglWindow;  //!< EGL native window (wl_egl_window)
    StWlDisplayH                   stWlDisplay;   //!< Wayland server connection
    std::shared_ptr<xdg_surface>   hXdgSurface;   //!< XDG surface role
    std::shared_ptr<xdg_toplevel>  hXdgTop;       //!< XDG toplevel
    std::shared_ptr<zxdg_toplevel_decoration_v1> hXdgDecor; //!< server-side window decorations
    std::shared_ptr<wl_subsurface> hWlSubsurface; //!< subsurface role for embedded mode
    std::shared_ptr<wl_subsurface> hWlContentSub; //!< subsurface role of the CSD content surface
    std::shared_ptr<wl_shm_pool>   hWlFramePool;  //!< SHM pool for the CSD frame buffer
    std::shared_ptr<wl_buffer>     hWlFrameBuf;   //!< SHM buffer with the CSD frame image
    uint8_t*        wlFrameMap = nullptr;        //!< mapped SHM frame data (ARGB8888, premultiplied)
    int             wlFrameSize = 0;             //!< size of the mapped SHM frame data in bytes
    int32_t         wlBufScale = 1;              //!< current buffer scale applied to the surface
    int             wlBufW = 0;                  //!< requested EGL window width in buffer pixels
    int             wlBufH = 0;                  //!< requested EGL window height in buffer pixels
    bool            isMapped = false;            //!< window is mapped (roles assigned)
    bool            isCsdFrame = false;          //!< client-side decorations are drawn on hWlSurface
    bool            wlFrameFullscreen = false;   //!< CSD frame drawn for fullscreen (margins hidden)
  #endif
  #if !defined(ST_HAVE_WAYLAND) || defined(ST_WINDOW_BOTH)
    Window          hWindow = 0;   // X-window handle
    Window          hWindowGl = 0; // X-window handle for undecorated GL window
    StXDisplayH     stXDisplay;    // X-server display connection
  #endif
    StWinGlrcH      hRC;           //!< GL rendering context
  #if !defined(ST_HAVE_WAYLAND) || defined(ST_WINDOW_BOTH)
    Pixmap          iconImage = 0; // icon stuff
    Pixmap          iconShape = 0;

    Atom            xDNDRequestType = None; // X Drag & Drop stuff
    Window          xDNDSrcWindow = 0;
    int             xDNDVersion = 0;
    int             xrandrEventBase = 0;
    bool            isRecXRandrEvents = false;
  #endif
#endif

#if defined(ST_HAVE_EGL) || defined(__ANDROID__)
    EGLSurface eglSurface = EGL_NO_SURFACE; //!< EGL surface (window)
#endif

};

#endif // __StWinHandles_h_
