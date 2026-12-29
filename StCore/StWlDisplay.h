/**
 * StCore, window system independent C++ toolkit for writing OpenGL applications.
 * Copyright © 2024-2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __StWlDisplay_h_
#define __StWlDisplay_h_

#if defined(__linux__) && defined(ST_HAVE_WAYLAND)

#include <StStrings/StString.h>
#include <StSlots/StSignal.h>
#include <StTemplates/StHandle.h>
#include <StTemplates/StRect.h>

#include <memory>
#include <vector>

struct wl_buffer;
struct wl_compositor;
struct wl_cursor_image;
struct wl_cursor_theme;
struct wl_data_device;
struct wl_data_device_manager;
struct wl_data_offer;
struct wl_data_source;
struct wl_display;
struct wl_egl_window;
struct wl_keyboard;
struct wl_output;
struct wl_pointer;
struct wl_seat;
struct wl_shm;
struct wl_shm_pool;
struct wl_subcompositor;
struct wl_subsurface;
struct wl_surface;
struct wl_touch;
struct xdg_surface;
struct xdg_toplevel;
struct xdg_wm_base;
struct zxdg_decoration_manager_v1;
struct zxdg_toplevel_decoration_v1;

/**
 * Connection to the Wayland server holding global registry objects
 * (compositor, shm, seat, XDG shell) and cached outputs' scale.
 */
class StWlDisplay {

        public:

    /**
     * Probe the default Wayland server; returns true when the server is reachable.
     * @p theHasDecorations tells whether the xdg-decoration extension is provided.
     */
    ST_LOCAL static bool probeServer(bool& theHasDecorations);

        public:

    ST_LOCAL static std::shared_ptr<wl_shm_pool> wlCreateShmPool(wl_shm*   theShm,
                                                                 const int theSize,
                                                                 void*&    theMMap);

        public:

    /** Empty constructor. */
    ST_LOCAL StWlDisplay();

    /** Close the connection to the Wayland server. */
    ST_LOCAL ~StWlDisplay();

    /**
     * Open connection to the Wayland server (WAYLAND_DISPLAY environment variable)
     * and bind global registry objects.
     * @return true on success.
     */
    ST_LOCAL bool open();

    /** Close the connection to the Wayland server. */
    ST_LOCAL void close();

    /** Return true if the Wayland server is connected. */
    ST_LOCAL bool isOpened() const { return myWlDisplay != nullptr; }

    /** Return pointer to wl_display structure that serves as the connection to the Wayland server. */
    ST_LOCAL wl_display* getWlDisplay() const { return myWlDisplay.get(); }

    /** Return file descriptor of the connection or -1. */
    ST_LOCAL int getFileDescriptor() const;

    /**
     * Dispatch already queued events without blocking and flush requests queue.
     * @return number of dispatched events.
     */
    ST_LOCAL int flush();

    ST_LOCAL wl_compositor* getWlCompositor() const { return myWlCompositor; }

    ST_LOCAL wl_shm* getWlShm() const { return myWlShm; }

    ST_LOCAL wl_seat* getWlSeat() const { return myWlSeat; }

    /** Return the current wl_seat capability mask (0 when the seat is unknown). */
    ST_LOCAL uint32_t getSeatCaps() const { return mySeatCaps; }

    ST_LOCAL xdg_wm_base* getXdgWmBase() const { return myWlXdgWmBase; }

    /** Return decoration manager or NULL when unsupported by the compositor. */
    ST_LOCAL zxdg_decoration_manager_v1* getWlDecorMgr() const { return myWlDecorMgr; }

    ST_LOCAL wl_pointer* getWlPointer() const { return myWlPointer.get(); }

    ST_LOCAL wl_keyboard* getWlKeyboard() const { return myWlKeyboard.get(); }

    ST_LOCAL wl_touch* getWlTouch() const { return myWlTouch.get(); }

    ST_LOCAL wl_data_device_manager* getWlDataDeviceManager() const { return myWlDataDevMgr; }

    ST_LOCAL wl_subcompositor* getWlSubCompositor() const { return myWlSubComp; }

    /** Return cached scale of the specified output (1 when unknown). */
    ST_LOCAL int32_t getOutputScale(const wl_output* theOutput) const;

    /**
     * Find the output covering specified point in the global compositor space.
     * @return the output or NULL when unknown.
     */
    ST_LOCAL wl_output* getOutputAt(const StPointI_t& thePoint) const;

    /**
     * @return logical rectangle of the specified output in the global compositor space
     * or empty rectangle when the output is unknown.
     */
    ST_LOCAL StRectI_t getOutputRect(const wl_output* theOutput) const;

    /** Return first connected output or NULL. */
    ST_LOCAL wl_output* getFirstOutput() const;

    /**
     * Setup cursor on the specified pointer using system cursor theme.
     * @param theCursorName name of the cursor within the theme (default arrow when NULL).
     */
    ST_LOCAL void setCursor(wl_pointer* thePointer,
                            uint32_t    theSerial,
                            double      theScale,
                            const char* theCursorName = nullptr);

    /** Check surface version for WL_SURFACE_SET_BUFFER_SCALE_SINCE_VERSION. */
    ST_LOCAL bool isWlSurfaceBufferScalable(wl_surface* theSurf) const;

    /** Wrapper over wl_surface_set_buffer_scale. */
    ST_LOCAL int32_t setWlSurfaceBufferScale(wl_surface* theSurf, int32_t theScale);

        public: //! @name signals

    struct {
        StSignal<void (uint32_t )> onSeatCapabilities; //!< new wl_seat capability mask after input devices appear/disappear
    } signals;

        private:

    /** Invalidate cached proxies bound under the specified registry name (wl_registry.global_remove). */
    ST_LOCAL void removeGlobal(uint32_t theId);

    struct WlOutputInfo {
        wl_output* Output = nullptr;
        uint32_t   Id     = 0;    //!< registry name of the output
        int32_t    Scale  = 0;
        int32_t    PosX   = 0; //!< output position in global compositor space (logical)
        int32_t    PosY   = 0;
        int32_t    ModeW  = 0; //!< current mode size in buffer pixels (logical = Mode / Scale)
        int32_t    ModeH  = 0;
    };

    std::shared_ptr<wl_display>  myWlDisplay;
    std::shared_ptr<wl_pointer>  myWlPointer;
    std::shared_ptr<wl_keyboard> myWlKeyboard;
    std::shared_ptr<wl_touch>    myWlTouch;

    struct {
        std::shared_ptr<wl_cursor_theme> WlTheme;
        std::shared_ptr<wl_surface>      WlSurface;

        wl_cursor_image* WlImage = nullptr;
        const char*      Name  = nullptr; //!< name of the currently attached cursor image
        int32_t          Scale = 1;       //!< requested cursor scale
        int32_t          SurfScale = 1;   //!< buffer scale actually applied to the cursor surface
    } myCursor;

    wl_compositor* myWlCompositor = nullptr;
    wl_shm*        myWlShm = nullptr;
    wl_seat*       myWlSeat = nullptr;
    xdg_wm_base*   myWlXdgWmBase = nullptr;

    zxdg_decoration_manager_v1* myWlDecorMgr = nullptr;
    wl_data_device_manager*     myWlDataDevMgr = nullptr;
    wl_subcompositor*           myWlSubComp = nullptr;

    uint32_t myWlIdCompositor = 0; //!< registry name of the bound wl_compositor
    uint32_t myWlIdShm        = 0; //!< registry name of the bound wl_shm
    uint32_t myWlIdSeat       = 0; //!< registry name of the bound wl_seat
    uint32_t myWlIdXdgWmBase  = 0; //!< registry name of the bound xdg_wm_base
    uint32_t myWlIdDecorMgr   = 0; //!< registry name of the bound zxdg_decoration_manager_v1
    uint32_t myWlIdDataDevMgr = 0; //!< registry name of the bound wl_data_device_manager
    uint32_t myWlIdSubComp    = 0; //!< registry name of the bound wl_subcompositor
    uint32_t mySeatCaps       = 0; //!< last reported wl_seat capability mask

    std::vector<WlOutputInfo> myWlOutputs;

};

// just short typedef for handle
typedef StHandle<StWlDisplay> StWlDisplayH;

#endif // __linux__ && ST_HAVE_WAYLAND
#endif // __StWlDisplay_h_
