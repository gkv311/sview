/**
 * StCore, window system independent C++ toolkit for writing OpenGL applications.
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details.
 */

#include "StDBusSession.h"

#include <StStrings/StLogger.h>

#include <array>

#if defined(ST_HAVE_DBUS)

namespace {

    // timeout for synchronous D-Bus calls, in milliseconds
    constexpr int ST_DBUS_CALL_TIMEOUT = 1000;

    struct StIface {
        const char* Name;
        const char* Path;
        const char* IFace;
        const char* Inhibit;
        const char* UnInhibit;
    };

    static constexpr StIface ST_IFACES[3] = {
        {
         "org.freedesktop.ScreenSaver",
         "/org/freedesktop/ScreenSaver",
         "org.freedesktop.ScreenSaver",
         "Inhibit",
         "UnInhibit"
        },
        {
         "org.gnome.SessionManager",
         "/org/gnome/SessionManager",
         "org.gnome.SessionManager",
         "Inhibit",
         "Uninhibit"
        },
        {
         "org.freedesktop.PowerManagement",
         "/org/freedesktop/PowerManagement",
         "org.freedesktop.PowerManagement.Inhibit",
         "Inhibit",
         "UnInhibit"
        }
    };

    /** DBusError wrapper. */
    struct StDBusError {
        DBusError Err = {};

        void reset() {
            dbus_error_free(&Err);
            dbus_error_init(&Err);
        }

        StDBusError() { dbus_error_init(&Err); }
        ~StDBusError() { dbus_error_free(&Err); }

        StDBusError(const StDBusError&) = delete;
        StDBusError& operator=(const StDBusError& ) = delete;
    };

    /** DBusMessage wrapper. */
    struct StDBusMessage {
        DBusMessage* Msg = nullptr;

        bool isNull() const { return Msg == nullptr; }

        /** Return name */
        static const char* getIName(StDBusSession::StIfaceId theIFace) {
            return theIFace != StDBusSession::StIfaceId_NONE && theIFace != StDBusSession::StIfaceId_NB
                 ? ST_IFACES[theIFace].Name
                 : "";
        }

        /** Main constructor */
        explicit StDBusMessage(StDBusSession::StIfaceId theIFace,
                               bool theToBlockSystem,
                               bool theToBlockDisplay,
                               dbus_uint32_t theCookie = 0) {
            if (theIFace == StDBusSession::StIfaceId_NONE || theIFace == StDBusSession::StIfaceId_NB) {
                return;
            }

            const StIface& anIFace = ST_IFACES[theIFace];
            const bool toInhibit = theToBlockSystem || theToBlockDisplay;
            this->Msg = dbus_message_new_method_call(anIFace.Name, anIFace.Path, anIFace.IFace,
                                                     toInhibit ? anIFace.Inhibit : anIFace.UnInhibit);
            if (this->Msg == nullptr) {
                return;
            }

            if (!toInhibit) {
                dbus_message_append_args(this->Msg, DBUS_TYPE_UINT32, &theCookie, DBUS_TYPE_INVALID);
                return;
            }

            /// TODO theToBlockSystem is not supported by "org.freedesktop.ScreenSaver", alternatives?
            const char* anAppName = "sView";
            const char* aReason   = theToBlockDisplay ? "Playing video" : "Playing audio";
            switch (theIFace) {
                case StDBusSession::StIfaceId_SCREENSAVER: {
                    // org.freedesktop.ScreenSaver, Inhibit(in s application_name, in s reason, out u cookie)
                    dbus_message_append_args(this->Msg,
                                             DBUS_TYPE_STRING, &anAppName,
                                             DBUS_TYPE_STRING, &aReason,
                                             DBUS_TYPE_INVALID);
                    break;
                }
                case StDBusSession::StIfaceId_GNOME_SESSION: {
                    // Inhibit(in s app_id, in u toplevel_window_xid, in s reason, in u flags, out u cookie)
                    constexpr dbus_uint32_t ST_DBUS_GN_INHIBIT_SUSPEND = 4;
                    constexpr dbus_uint32_t ST_DBUS_GN_INHIBIT_IDLE    = 8;

                    const dbus_uint32_t aFlags = (theToBlockSystem ? ST_DBUS_GN_INHIBIT_SUSPEND : 0)
                                               | (theToBlockDisplay ? ST_DBUS_GN_INHIBIT_IDLE : 0);
                    dbus_uint32_t anXid = 0; // no window XID on Wayland
                    dbus_message_append_args(this->Msg,
                                             DBUS_TYPE_STRING, &anAppName,
                                             DBUS_TYPE_UINT32, &anXid,
                                             DBUS_TYPE_STRING, &aReason,
                                             DBUS_TYPE_UINT32, &aFlags,
                                             DBUS_TYPE_INVALID);
                    break;
                }
                case StDBusSession::StIfaceId_POWER_MGMT: {
                    // Inhibit(in s application_name, in s reason, out u cookie)
                    dbus_message_append_args(this->Msg,
                                             DBUS_TYPE_STRING, &anAppName,
                                             DBUS_TYPE_STRING, &aReason,
                                             DBUS_TYPE_INVALID);
                    break;
                }
                default: break;
            }
        }

        /** Empty constructor */
        StDBusMessage() {}

        /** Destructor */
        ~StDBusMessage() { reset(); }

        /** Reset message */
        void reset() {
            if (Msg != nullptr) {
                dbus_message_unref(Msg);
                Msg = nullptr;
            }
        }

        StDBusMessage(const StDBusMessage&) = delete;
        StDBusMessage& operator=(const StDBusMessage& ) = delete;
    };

    /** DBusMessage+StDBusError wrapper. */
    struct StDBusReply {
        StDBusError   Err;
        StDBusMessage Msg;
    };

    /** Perform synchronous method call and release the request message. */
    bool stDbusCall(DBusConnection* theConn,
                    const StDBusMessage& theMsg,
                    StDBusReply& theReply) {
        if (theMsg.isNull()) {
            return false;
        }

        theReply.Msg.Msg = dbus_connection_send_with_reply_and_block(theConn, theMsg.Msg, ST_DBUS_CALL_TIMEOUT, &theReply.Err.Err);
        return !theReply.Msg.isNull();
    }

}

StDBusSession::StDBusSession() {
    //
}

StDBusSession::~StDBusSession() {
    close();
}

bool StDBusSession::open() {
    if (myConn != nullptr) {
        return true;
    }

    StDBusError anErr;
    myConn = dbus_bus_get_private(DBUS_BUS_SESSION, &anErr.Err);
    if (myConn == nullptr) {
        ST_DEBUG_LOG("D-Bus, FAILED to connect to session bus: " + StString(anErr.Err.message));
        return false;
    }
    // the application should never exit when the session bus connection lost
    dbus_connection_set_exit_on_disconnect(myConn, FALSE);
    return true;
}

bool StDBusSession::inhibit(bool theToBlockSystem,
                            bool theToBlockDisplay) {
    if (myCookie != 0) {
        return true; // already inhibited
    }
    if (!open()) {
        return false;
    }

    myIfaceId = StIfaceId_NONE;

    std::array<StDBusReply, StIfaceId_NB> aReplies;
    for (size_t anIter = 0; anIter < aReplies.size(); ++anIter) {
        const StIfaceId anIFaceId = StIfaceId(anIter);
        StDBusMessage aMsg(anIFaceId, theToBlockSystem, theToBlockDisplay);
        if (stDbusCall(myConn, aMsg, aReplies[anIFaceId])) {
            myIfaceId = anIFaceId;
            break;
        }
    }
    if (myIfaceId == StIfaceId_NONE) {
        for (const StDBusReply& aReplyIter : aReplies) {
            if (aReplyIter.Err.Err.name != nullptr) {
                ST_DEBUG_LOG("D-Bus, FAILED to inhibit screensaver: " + StString(aReplyIter.Err.Err.message));
            }
        }
        return false;
    }

    StDBusError anErr;
    dbus_uint32_t aCookie = 0;
    const bool isOk = dbus_message_get_args(aReplies[myIfaceId].Msg.Msg, &anErr.Err, DBUS_TYPE_UINT32, &aCookie, DBUS_TYPE_INVALID) != 0
                   && aCookie != 0;
    if (isOk) {
        myCookie = aCookie;
        ST_DEBUG_LOG("D-Bus, screensaver inhibited by " + StDBusMessage::getIName(myIfaceId));
    } else {
        myIfaceId = StIfaceId_NONE;
    }
    return isOk;
}

void StDBusSession::uninhibit() {
    if (myCookie == 0) {
        return;
    }

    const dbus_uint32_t aCookie   = myCookie;
    const StIfaceId     anIfaceId = myIfaceId;
    myCookie  = 0;
    myIfaceId = StIfaceId_NONE;
    if (myConn == nullptr || anIfaceId == StIfaceId_NONE) {
        return;
    }

    StDBusMessage aMsg(anIfaceId, false, false, aCookie);
    StDBusReply aReply;
    if (stDbusCall(myConn, aMsg, aReply)) {
        ST_DEBUG_LOG("D-Bus, screensaver uninhibited by " + StDBusMessage::getIName(anIfaceId));
    }
}

void StDBusSession::close() {
    uninhibit();
    if (myConn == nullptr) {
        return;
    }
    dbus_connection_close(myConn);
    dbus_connection_unref(myConn);
    myConn = nullptr;
}

#endif // ST_HAVE_DBUS
