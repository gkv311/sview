/**
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * StMoviePlayer program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * StMoviePlayer program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public
 * License along with this program.
 * If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef __StDBusMpris_h_
#define __StDBusMpris_h_

#include <StStrings/StString.h>

class StMoviePlayer;

#ifdef ST_HAVE_DBUS

#include <StThreads/StThread.h>

#include <atomic>

#include <dbus/dbus.h>

/**
 * Implementation of MPRIS2 D-Bus interface (org.mpris.MediaPlayer2.sView)
 * allowing to control playback externally - by desktop environment media
 * applets / lock screen and command line tools like playerctl.
 * Requests are served within a dedicated thread; all public methods are thread-safe.
 */
class StDBusMpris {

        public:

    /**
     * Main constructor.
     */
    ST_CPPEXPORT StDBusMpris(StMoviePlayer* thePlayer);

    /**
     * Destructor stops the serving thread and disconnects from the session bus.
     */
    ST_CPPEXPORT ~StDBusMpris();

    /**
     * Connect to the session bus, claim well-known name and start serving thread.
     * @return true when the service has been registered.
     */
    ST_CPPEXPORT bool start();

    /**
     * Stop serving thread and disconnect from the session bus.
     * Safe to call multiple times.
     */
    ST_CPPEXPORT void stop();

        public: //! @name D-Bus entry point

    /**
     * Static message handler - addressed by file-scope object vtable initializer.
     */
    ST_LOCAL static DBusHandlerResult messageHandlerStub(DBusConnection* theConn,
                                                         DBusMessage*      theMsg,
                                                         void*             theUser);

        private: //! @name playback state snapshot

    /**
     * Playback state snapshot (fetched within serving thread).
     */
    struct StMprisState {
        bool     isPlaying    = false; //!< playback is currently active
        double   duration     = 0.0;   //!< media duration in seconds
        double   position     = 0.0;   //!< playback position in seconds
        double   volume       = 0.0;   //!< output volume within [0..1] range
        bool     isShuffle    = false; //!< shuffle playback order
        bool     toLoopSingle = false; //!< single item is played in loop
        bool     isLoopList   = false; //!< whole playlist is played in loop
        StString title;                //!< current item title
        StString path;                 //!< current item path
        size_t   itemId = 0;           //!< current item index in playlist

        bool operator!=(const StMprisState& theOther) const {
            return isPlaying    != theOther.isPlaying
                || duration     != theOther.duration
                || volume       != theOther.volume
                || isShuffle    != theOther.isShuffle
                || toLoopSingle != theOther.toLoopSingle
                || isLoopList   != theOther.isLoopList
                || title        != theOther.title
                || path         != theOther.path
                || itemId       != theOther.itemId;
        }
    };

    /** Fetch current playback state from the player (thread-safe). */
    ST_LOCAL StMprisState fetchState();

        private: //! @name serving thread

    ST_LOCAL static SV_THREAD_FUNCTION threadFunction(void* theInstance);
    ST_LOCAL void threadFunc();

        private: //! @name D-Bus message handling

    ST_LOCAL DBusHandlerResult messageHandler(DBusMessage* theMsg);
    ST_LOCAL DBusHandlerResult doPropertyGet(DBusMessage* theMsg);
    ST_LOCAL DBusHandlerResult doPropertySet(DBusMessage* theMsg);
    ST_LOCAL DBusHandlerResult doPropertyGetAll(DBusMessage* theMsg);
    ST_LOCAL DBusHandlerResult doIntrospect(DBusMessage* theMsg);
    ST_LOCAL DBusHandlerResult doPlayerMethod(DBusMessage* theMsg);
    ST_LOCAL DBusHandlerResult doRootMethod(DBusMessage* theMsg);

    ST_LOCAL void sendReply(DBusMessage* theMsg);
    ST_LOCAL void sendError(DBusMessage* theMsgIn,
                            const char*  theErrorName);
    ST_LOCAL void appendVariant(DBusMessageIter& theParentIter,
                                const int        theValueType,
                                const void*      theValue);
    ST_LOCAL void appendDictEntry(DBusMessageIter& theDictIter,
                                  const char*      theKey,
                                  const int        theValueType,
                                  const void*      theValue);
    ST_LOCAL void appendMetadata(DBusMessageIter& theDictIter,
                                 const StMprisState& theState);
    ST_LOCAL bool appendPropertyVariant(DBusMessageIter&    theIter,
                                        const char*         theIface,
                                        const char*         theProp,
                                        const StMprisState& theState);
    ST_LOCAL void applyPropertySet(const StString& thePropName,
                                   const int       theValueType,
                                   const void*     theValue);
    ST_LOCAL void emitPropertiesChanged();
    ST_LOCAL void emitSeeked(double thePositionSec);

        private:

    StMoviePlayer*    myPlayer = nullptr;  //!< handled player (not owned)
    DBusConnection*   myConn   = nullptr;  //!< session bus connection (not shared)
    StThread*         myThread = nullptr;  //!< serving thread
    std::atomic<bool> myToQuit{false};     //!< flag to stop the serving thread
    StMprisState      myLastState;         //!< state snapshot for change tracking
    StString          myBusName;           //!< claimed well-known name (or empty)

};

#else //! ST_HAVE_DBUS

/**
 * Stub implementation when libdbus is not available at build time.
 */
class StDBusMpris {

        public:

    ST_LOCAL StDBusMpris(StMoviePlayer* ) {}
    ST_LOCAL ~StDBusMpris() {}
    ST_LOCAL bool start() { return false; }
    ST_LOCAL void stop() {}

};

#endif // ST_HAVE_DBUS

#endif // __StDBusMpris_h_
