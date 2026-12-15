/**
 * StCore, window system independent C++ toolkit for writing OpenGL applications.
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details.
 */

#ifndef __StDBus_h_
#define __StDBus_h_

#include <StStrings/StString.h>

#ifdef ST_HAVE_DBUS

#include <dbus/dbus.h>

/**
 * Inhibition of screensaver via D-Bus session bus.
 * The following interfaces are probed (in this order):
 *  - org.freedesktop.ScreenSaver (GNOME Shell, KDE PowerDevil, XFCE, MATE, ...);
 *  - org.gnome.SessionManager (allows separate suspend / idle inhibition flags);
 *  - org.freedesktop.PowerManagement (legacy interface, e.g. XFCE power manager).
 * Notice that session managers drop inhibitions when the client disconnects
 * from the session bus (thus the connection is kept while inhibited).
 */
class StDBusSession {

        public:

    /**
     * Empty constructor.
     */
    ST_LOCAL StDBusSession();

    /**
     * Destructor releases inhibition (if any) and disconnects the session bus.
     */
    ST_LOCAL ~StDBusSession();

    /**
     * @return true if inhibition is currently registered.
     */
    ST_LOCAL bool isInhibited() const { return myCookie != 0; }

    /**
     * Register inhibition on the session bus (does nothing when already inhibited).
     * @param[in] theToBlockSystem  request blocking of system suspend
     * @param[in] theToBlockDisplay request blocking of display blanking / screensaver
     * @return true when inhibition has been registered.
     */
    ST_LOCAL bool inhibit(bool theToBlockSystem,
                          bool theToBlockDisplay);

    /**
     * Release inhibition registered by inhibit().
     */
    ST_LOCAL void uninhibit();

    /**
     * Release inhibition (if any) and disconnect from the session bus.
     */
    ST_LOCAL void close();

        public:

    enum StIfaceId {
        StIfaceId_NONE = -1,
        StIfaceId_SCREENSAVER = 0, //!< org.freedesktop.ScreenSaver
        StIfaceId_GNOME_SESSION,   //!< org.gnome.SessionManager
        StIfaceId_POWER_MGMT,      //!< org.freedesktop.PowerManagement
        StIfaceId_NB
    };

        private:

    /**
     * Open connection to the session bus (DBUS_SESSION_BUS_ADDRESS).
     * @return true on success.
     */
    ST_LOCAL bool open();

        private:

    DBusConnection* myConn = nullptr;
    dbus_uint32_t   myCookie = 0;
    StIfaceId       myIfaceId = StIfaceId_NONE;

};

#else //! ST_HAVE_DBUS

/**
 * Stub implementation when libdbus is not available at build time.
 */
class StDBusSession {

        public:

    ST_LOCAL bool isInhibited() const { return false; }
    ST_LOCAL bool inhibit(bool, bool) { return false; }
    ST_LOCAL void uninhibit() {}
    ST_LOCAL void close() {}

};

#endif // ST_HAVE_DBUS

#endif // __StDBus_h_
