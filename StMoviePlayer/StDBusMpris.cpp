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

#include "StDBusMpris.h"

#include "StMoviePlayer.h"
#include "StVideo/StVideo.h"

#include <StFile/StFileNode.h>
#include <StGL/StPlayList.h>
#include <StStrings/StLogger.h>

#if defined(ST_HAVE_DBUS)

#include <unistd.h>
#include <cstring>

namespace {

    #define THE_MPRIS_ROOT_IFACE   "org.mpris.MediaPlayer2"
    #define THE_MPRIS_PLAYER_IFACE "org.mpris.MediaPlayer2.Player"
    const char* const THE_MPRIS_PATH      = "/org/mpris/MediaPlayer2";
    const char* const THE_BUS_NAME_BASE   = "org.mpris.MediaPlayer2.sView";
    const char* const THE_TRACK_PATH_BASE = "/org/sview/Track";
    const char* const THE_IDENTITY        = "sView";
    const char* const THE_DESKTOP_ENTRY   = "sViewMP";

    // serving thread poll/dispatch timeout, in milliseconds
    constexpr int ST_DBUS_POLL_TIMEOUT = 250;

    static const char* THE_SUPPORTED_URI_SCHEMES[] = {"file"};

    static const char* THE_SUPPORTED_MIME_TYPES[] = {
        "audio/mpeg",  "audio/ogg",   "audio/x-flac",     "audio/x-wav",
        "video/mp4",   "video/webm",  "video/x-matroska", "video/x-msvideo",
        "image/jpeg",  "image/png"
    };

    static const char* THE_ROOT_PROPS[] = {
        "CanQuit", "CanRaise", "HasTrackList", "Identity", "DesktopEntry",
        "SupportedUriSchemes", "SupportedMimeTypes"
    };

    static const char* THE_PLAYER_PROPS[] = {
        "PlaybackStatus", "LoopStatus", "Rate", "Shuffle", "Metadata", "Volume",
        "Position", "MinimumRate", "MaximumRate",
        "CanGoNext", "CanGoPrevious", "CanPlay", "CanPause", "CanSeek", "CanControl"
    };

    static const char* THE_INTROSPECT_XML =
R"(<!DOCTYPE node PUBLIC "-//freedesktop//DTD D-BUS Object Introspection 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd">
<node>
 <interface name="org.freedesktop.DBus.Introspectable">
  <method name="Introspect"><arg name="data" direction="out" type="s"/></method>
 </interface>
 <interface name="org.freedesktop.DBus.Properties">
  <method name="Get"><arg name="interface" direction="in" type="s"/><arg name="name" direction="in" type="s"/><arg name="value" direction="out" type="v"/></method>
  <method name="Set"><arg name="interface" direction="in" type="s"/><arg name="name" direction="in" type="s"/><arg name="value" direction="in" type="v"/></method>
  <method name="GetAll"><arg name="interface" direction="in" type="s"/><arg name="properties" direction="out" type="a{sv}"/></method>
 </interface>
 <interface name=")" THE_MPRIS_ROOT_IFACE R"(">
  <method name="Raise"/>
  <method name="Quit"/>
  <property name="CanQuit"             type="b"  access="read"/>
  <property name="CanRaise"            type="b"  access="read"/>
  <property name="HasTrackList"        type="b"  access="read"/>
  <property name="Identity"            type="s"  access="read"/>
  <property name="DesktopEntry"        type="s"  access="read"/>
  <property name="SupportedUriSchemes" type="as" access="read"/>
  <property name="SupportedMimeTypes"  type="as" access="read"/>
 </interface>
 <interface name=")" THE_MPRIS_PLAYER_IFACE R"(">
  <method name="Next"/>
  <method name="Previous"/>
  <method name="Pause"/>
  <method name="PlayPause"/>
  <method name="Stop"/>
  <method name="Play"/>
  <method name="Seek"><arg name="Offset" direction="in" type="x"/></method>
  <method name="SetPosition"><arg name="TrackId" direction="in" type="o"/><arg name="Position" direction="in" type="x"/></method>
  <property name="PlaybackStatus" type="s" access="read"/>
  <property name="LoopStatus"     type="s" access="readwrite"/>
  <property name="Rate"           type="d" access="read"/>
  <property name="Shuffle"        type="b" access="readwrite"/>
  <property name="Metadata"       type="a{sv}" access="read"/>
  <property name="Volume"         type="d" access="readwrite"/>
  <property name="Position"       type="x" access="read"/>
  <property name="MinimumRate"    type="d" access="read"/>
  <property name="MaximumRate"    type="d" access="read"/>
  <property name="CanGoNext"      type="b" access="read"/>
  <property name="CanGoPrevious"  type="b" access="read"/>
  <property name="CanPlay"        type="b" access="read"/>
  <property name="CanPause"       type="b" access="read"/>
  <property name="CanSeek"        type="b" access="read"/>
  <property name="CanControl"     type="b" access="read"/>
  <signal name="Seeked"><arg name="Position" type="x"/></signal>
 </interface>
</node>
)";

    /** Static vtable for the exported MPRIS object. */
    static DBusObjectPathVTable THE_MPRIS_VTABLE = {
        nullptr,
        &StDBusMpris::messageHandlerStub,
        nullptr, nullptr, nullptr, nullptr
    };

    /** Append array of strings as variant. */
    static void stAppendStringArrayVariant(DBusMessageIter& theParent,
                                           const char**     theStrings,
                                           size_t           theNbStrings) {
        DBusMessageIter aVarIter;
        if (!dbus_message_iter_open_container(&theParent, DBUS_TYPE_VARIANT, "as", &aVarIter)) {
            return;
        }
        DBusMessageIter anArrIter;
        if (dbus_message_iter_open_container(&aVarIter, DBUS_TYPE_ARRAY, "s", &anArrIter)) {
            for (size_t anIter = 0; anIter < theNbStrings; ++anIter) {
                dbus_message_iter_append_basic(&anArrIter, DBUS_TYPE_STRING, &theStrings[anIter]);
            }
            dbus_message_iter_close_container(&aVarIter, &anArrIter);
        }
        dbus_message_iter_close_container(&theParent, &aVarIter);
    }

    /** Typecode for dict entries expected by this libdbus build: standard D-Bus uses '{',
     * but Ubuntu 22.04 libdbus registers dict entries as 'e' and aborts in dbus_message_iter_open_container()
     * when given '{'. dbus_type_is_valid() detects the mismatch safely (returns FALSE, doesn't abort). */
    static int stDictEntryType() {
        return dbus_type_is_valid(DBUS_TYPE_DICT_ENTRY) == FALSE
             ? int('e') : DBUS_TYPE_DICT_ENTRY;
    }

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

} // namespace

StDBusMpris::StDBusMpris(StMoviePlayer* thePlayer)
: myPlayer(thePlayer) {
    //
}

StDBusMpris::~StDBusMpris() {
    stop();
}

bool StDBusMpris::start() {
    if (myConn != nullptr) {
        return true; // already serving
    }

    StDBusError anErr;
    myConn = dbus_bus_get_private(DBUS_BUS_SESSION, &anErr.Err);
    if (myConn == nullptr) {
        ST_DEBUG_LOG("D-Bus MPRIS, FAILED to connect to session bus: " + StString(anErr.Err.message));
        return false;
    }
    anErr.reset();

    // the application should never exit when the session bus connection lost
    dbus_connection_set_exit_on_disconnect(myConn, FALSE);

    // claim the well-known name; secondary instances claim name with instance suffix
    myBusName = THE_BUS_NAME_BASE;
    dbus_uint32_t aNameRes = dbus_bus_request_name(myConn, myBusName.toCString(), 0, &anErr.Err);
    if (aNameRes != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER) {
        myBusName = StString(THE_BUS_NAME_BASE) + ".instance" + int(getpid());
        anErr.reset();
        aNameRes = dbus_bus_request_name(myConn, myBusName.toCString(), DBUS_NAME_FLAG_REPLACE_EXISTING, &anErr.Err);
        if (aNameRes != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER) {
            ST_DEBUG_LOG("D-Bus MPRIS, FAILED to claim bus name '" + myBusName + "': " + StString(anErr.Err.message));
            dbus_connection_unref(myConn);
            myConn = NULL;
            myBusName.clear();
            return false;
        }
    }
    anErr.reset();

    if (!dbus_connection_register_object_path(myConn, THE_MPRIS_PATH, &THE_MPRIS_VTABLE, this)) {
        ST_DEBUG_LOG("D-Bus MPRIS, FAILED to register object path '" + StString(THE_MPRIS_PATH) + "'");
        dbus_connection_close(myConn);
        dbus_connection_unref(myConn);
        myConn = nullptr;
        myBusName.clear();
        return false;
    }

    myLastState = fetchState();
    myToQuit.store(false);
    myThread = new StThread(&StDBusMpris::threadFunction, this, "StDBusMpris");
    ST_DEBUG_LOG("D-Bus MPRIS, serving playback controls as '" + myBusName + "'");
    return true;
}

void StDBusMpris::stop() {
    if (myThread != nullptr) {
        myToQuit.store(true);
        myThread->wait();
        delete myThread;
        myThread = nullptr;
    }
    if (myConn != nullptr) {
        dbus_connection_close(myConn);
        dbus_connection_unref(myConn);
        myConn = nullptr;
    }
    myBusName.clear();
}

StDBusMpris::StMprisState StDBusMpris::fetchState() {
    StMprisState aState;
    StVideo* aVideo = myPlayer->myVideo.get();
    if (aVideo != nullptr) {
        bool isVideoPlayed = false, isAudioPlayed = false;
        aState.isPlaying = aVideo->getPlaybackState(aState.duration, aState.position, isVideoPlayed, isAudioPlayed);
        if (aState.duration < 0.0) {
            aState.duration = 0.0;
        }
        if (aState.position < 0.0) {
            aState.position = 0.0;
        }
    }
    aState.volume       = myPlayer->gainToVolume(myPlayer->params.AudioGain);
    aState.isShuffle    = myPlayer->params.IsShuffle->getValue();
    aState.toLoopSingle = myPlayer->params.ToLoopSingle->getValue();
    aState.isLoopList   = myPlayer->myPlayList->isLoop();
    aState.itemId       = myPlayer->myPlayList->getCurrentId();
    aState.title        = myPlayer->myPlayList->getCurrentTitle();
    std::shared_ptr<StFileNode> aFile = myPlayer->myPlayList->getCurrentFile();
    if (aFile.get() != nullptr) {
        aState.path = aFile->getPath();
    }
    return aState;
}

SV_THREAD_FUNCTION StDBusMpris::threadFunction(void* theInstance) {
    ((StDBusMpris* )theInstance)->threadFunc();
    return 0;
}

void StDBusMpris::threadFunc() {
    while (!myToQuit.load()) {
        if (!dbus_connection_read_write_dispatch(myConn, ST_DBUS_POLL_TIMEOUT)) {
            break; // connection has been disconnected
        }

        // notify about state changes (Position is intentionally not reported here)
        const StMprisState aState = fetchState();
        if (aState != myLastState) {
            myLastState = aState;
            emitPropertiesChanged();
        } else {
            //StThread::sleep(10);
        }
    }
}

DBusHandlerResult StDBusMpris::messageHandlerStub(DBusConnection* ,
                                                  DBusMessage* theMsg,
                                                  void*        theUser) {
    StDBusMpris* anInstance = (StDBusMpris* )theUser;
    return anInstance->messageHandler(theMsg);
}

DBusHandlerResult StDBusMpris::messageHandler(DBusMessage* theMsg) {
    const char* anIface = dbus_message_get_interface(theMsg);
    const char* aMember = dbus_message_get_member(theMsg);
    if (anIface == nullptr || aMember == nullptr) {
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }

    if (std::strcmp(anIface, DBUS_INTERFACE_PROPERTIES) == 0) {
        if (std::strcmp(aMember, "Get") == 0) {
            return doPropertyGet(theMsg);
        } else if (std::strcmp(aMember, "Set") == 0) {
            return doPropertySet(theMsg);
        } else if (std::strcmp(aMember, "GetAll") == 0) {
            return doPropertyGetAll(theMsg);
        }
    } else if (std::strcmp(anIface, DBUS_INTERFACE_INTROSPECTABLE) == 0) {
        if (std::strcmp(aMember, "Introspect") == 0) {
            return doIntrospect(theMsg);
        }
    } else if (std::strcmp(anIface, THE_MPRIS_ROOT_IFACE) == 0) {
        return doRootMethod(theMsg);
    } else if (std::strcmp(anIface, THE_MPRIS_PLAYER_IFACE) == 0) {
        return doPlayerMethod(theMsg);
    }
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

void StDBusMpris::sendReply(DBusMessage* theMsg) {
    if (theMsg == nullptr) {
        return;
    }
    dbus_connection_send(myConn, theMsg, nullptr);
    dbus_connection_flush(myConn);
    dbus_message_unref(theMsg);
}

void StDBusMpris::sendError(DBusMessage* theMsgIn,
                            const char*  theErrorName) {
    if (theMsgIn == nullptr) {
        return;
    }
    DBusMessage* anErrMsg = dbus_message_new_error(theMsgIn, theErrorName, "Invalid arguments");
    sendReply(anErrMsg);
}

/** Append variant; theValue addresses the value storage, like dbus_message_iter_append_basic(). */
void StDBusMpris::appendVariant(DBusMessageIter& theParentIter,
                                const int        theValueType,
                                const void*      theValue) {
    char aSig[2] = {char(theValueType), '\0'};
    DBusMessageIter aVarIter;
    if (!dbus_message_iter_open_container(&theParentIter, DBUS_TYPE_VARIANT, aSig, &aVarIter)) {
        return;
    }
    dbus_message_iter_append_basic(&aVarIter, theValueType, theValue);
    dbus_message_iter_close_container(&theParentIter, &aVarIter);
}

void StDBusMpris::appendDictEntry(DBusMessageIter& theDictIter,
                                  const char*      theKey,
                                  const int         theValueType,
                                  const void*       theValue) {
    DBusMessageIter anEntryIter;
    if (!dbus_message_iter_open_container(&theDictIter, stDictEntryType(), nullptr, &anEntryIter)) {
        return;
    }
    dbus_message_iter_append_basic(&anEntryIter, DBUS_TYPE_STRING, &theKey);
    appendVariant(anEntryIter, theValueType, theValue);
    dbus_message_iter_close_container(&theDictIter, &anEntryIter);
}

void StDBusMpris::appendMetadata(DBusMessageIter& theDictIter,
                                 const StMprisState& theState) {
    const StString aTrackId = StString(THE_TRACK_PATH_BASE) + theState.itemId;
    const char* aTrackIdStr = aTrackId.toCString();
    appendDictEntry(theDictIter, "mpris:trackid", DBUS_TYPE_OBJECT_PATH, &aTrackIdStr);

    if (theState.duration > 0.0) {
        const dbus_int64_t aLengthUs = dbus_int64_t(theState.duration * 1000000.0 + 0.5);
        appendDictEntry(theDictIter, "mpris:length", DBUS_TYPE_INT64, &aLengthUs);
    }
    if (!theState.title.isEmpty()) {
        const char* aTitleStr = theState.title.toCString();
        appendDictEntry(theDictIter, "xesam:title", DBUS_TYPE_STRING, &aTitleStr);
    }
    if (!theState.path.isEmpty()) {
        const StString anUrl = StString("file://") + theState.path;
        const char* anUrlStr = anUrl.toCString();
        appendDictEntry(theDictIter, "xesam:url", DBUS_TYPE_STRING, &anUrlStr);
    }
}

bool StDBusMpris::appendPropertyVariant(DBusMessageIter& theIter,
                                        const char* theIface,
                                        const char* theProp,
                                        const StMprisState& theState) {
    if (std::strcmp(theIface, THE_MPRIS_ROOT_IFACE) == 0) {
        if (std::strcmp(theProp, "CanQuit") == 0
         || std::strcmp(theProp, "CanRaise") == 0) {
            const dbus_bool_t aValue = TRUE;
            appendVariant(theIter, DBUS_TYPE_BOOLEAN, &aValue);
            return true;
        } else if (std::strcmp(theProp, "HasTrackList") == 0) {
            const dbus_bool_t aValue = FALSE;
            appendVariant(theIter, DBUS_TYPE_BOOLEAN, &aValue);
            return true;
        } else if (std::strcmp(theProp, "Identity") == 0) {
            appendVariant(theIter, DBUS_TYPE_STRING, &THE_IDENTITY);
            return true;
        } else if (std::strcmp(theProp, "DesktopEntry") == 0) {
            appendVariant(theIter, DBUS_TYPE_STRING, &THE_DESKTOP_ENTRY);
            return true;
        } else if (std::strcmp(theProp, "SupportedUriSchemes") == 0) {
            stAppendStringArrayVariant(theIter, THE_SUPPORTED_URI_SCHEMES, sizeof(THE_SUPPORTED_URI_SCHEMES) / sizeof(THE_SUPPORTED_URI_SCHEMES[0]));
            return true;
        } else if (std::strcmp(theProp, "SupportedMimeTypes") == 0) {
            stAppendStringArrayVariant(theIter, THE_SUPPORTED_MIME_TYPES, sizeof(THE_SUPPORTED_MIME_TYPES) / sizeof(THE_SUPPORTED_MIME_TYPES[0]));
            return true;
        }
        return false;
    }

    if (std::strcmp(theIface, THE_MPRIS_PLAYER_IFACE) != 0) {
        return false;
    }

    if (std::strcmp(theProp, "PlaybackStatus") == 0) {
        const char* aValue = theState.isPlaying
                           ? "Playing"
                           : (theState.duration > 0.0 ? "Paused" : "Stopped");
        appendVariant(theIter, DBUS_TYPE_STRING, &aValue);
        return true;
    } else if (std::strcmp(theProp, "LoopStatus") == 0) {
        const char* aValue = theState.toLoopSingle
                           ? "Track"
                           : (theState.isLoopList ? "Playlist" : "None");
        appendVariant(theIter, DBUS_TYPE_STRING, &aValue);
        return true;
    } else if (std::strcmp(theProp, "Rate") == 0
            || std::strcmp(theProp, "MinimumRate") == 0
            || std::strcmp(theProp, "MaximumRate") == 0) {
        const double aValue = 1.0;
        appendVariant(theIter, DBUS_TYPE_DOUBLE, &aValue);
        return true;
    } else if (std::strcmp(theProp, "Shuffle") == 0) {
        const dbus_bool_t aValue = theState.isShuffle ? TRUE : FALSE;
        appendVariant(theIter, DBUS_TYPE_BOOLEAN, &aValue);
        return true;
    } else if (std::strcmp(theProp, "Metadata") == 0) {
        DBusMessageIter aVarIter;
        if (!dbus_message_iter_open_container(&theIter, DBUS_TYPE_VARIANT, "a{sv}", &aVarIter)) {
            return true;
        }
        DBusMessageIter aDictIter;
        if (dbus_message_iter_open_container(&aVarIter, DBUS_TYPE_ARRAY, "{sv}", &aDictIter)) {
            appendMetadata(aDictIter, theState);
            dbus_message_iter_close_container(&aVarIter, &aDictIter);
        }
        dbus_message_iter_close_container(&theIter, &aVarIter);
        return true;
    } else if (std::strcmp(theProp, "Volume") == 0) {
        appendVariant(theIter, DBUS_TYPE_DOUBLE, &theState.volume);
        return true;
    } else if (std::strcmp(theProp, "Position") == 0) {
        const dbus_int64_t aPosUs = dbus_int64_t(theState.position * 1000000.0 + 0.5);
        appendVariant(theIter, DBUS_TYPE_INT64, &aPosUs);
        return true;
    } else if (std::strcmp(theProp, "CanGoNext") == 0
            || std::strcmp(theProp, "CanGoPrevious") == 0
            || std::strcmp(theProp, "CanPlay") == 0
            || std::strcmp(theProp, "CanPause") == 0
            || std::strcmp(theProp, "CanSeek") == 0
            || std::strcmp(theProp, "CanControl") == 0) {
        const dbus_bool_t aValue = TRUE;
        appendVariant(theIter, DBUS_TYPE_BOOLEAN, &aValue);
        return true;
    }
    return false;
}

DBusHandlerResult StDBusMpris::doPropertyGet(DBusMessage* theMsg) {
    StDBusError anErr;
    char* anIface = nullptr;
    char* aProp   = nullptr;
    const bool isOk = dbus_message_get_args(theMsg, &anErr.Err,
                                            DBUS_TYPE_STRING, &anIface,
                                            DBUS_TYPE_STRING, &aProp,
                                            DBUS_TYPE_INVALID) != 0;
    if (!isOk) {
        sendError(theMsg, DBUS_ERROR_INVALID_ARGS);
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    DBusMessage* aReply = dbus_message_new_method_return(theMsg);
    DBusMessageIter anIter;
    dbus_message_iter_init_append(aReply, &anIter);
    if (!appendPropertyVariant(anIter, anIface, aProp, fetchState())) {
        dbus_message_unref(aReply);
        sendError(theMsg, DBUS_ERROR_INVALID_ARGS);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    sendReply(aReply);
    return DBUS_HANDLER_RESULT_HANDLED;
}

DBusHandlerResult StDBusMpris::doPropertyGetAll(DBusMessage* theMsg) {
    StDBusError anErr;
    char* anIface = nullptr;
    const bool isOk = dbus_message_get_args(theMsg, &anErr.Err,
                                            DBUS_TYPE_STRING, &anIface,
                                            DBUS_TYPE_INVALID) != 0;
    if (!isOk) {
        sendError(theMsg, DBUS_ERROR_INVALID_ARGS);
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    const char** aProps = nullptr;
    size_t aPropsNb = 0;
    if (std::strcmp(anIface, THE_MPRIS_ROOT_IFACE) == 0) {
        aProps   = THE_ROOT_PROPS;
        aPropsNb = sizeof(THE_ROOT_PROPS) / sizeof(THE_ROOT_PROPS[0]);
    } else if (std::strcmp(anIface, THE_MPRIS_PLAYER_IFACE) == 0) {
        aProps   = THE_PLAYER_PROPS;
        aPropsNb = sizeof(THE_PLAYER_PROPS) / sizeof(THE_PLAYER_PROPS[0]);
    } else {
        sendError(theMsg, DBUS_ERROR_INVALID_ARGS);
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    DBusMessage* aReply = dbus_message_new_method_return(theMsg);
    DBusMessageIter anIter;
    dbus_message_iter_init_append(aReply, &anIter);
    DBusMessageIter aDictIter;
    dbus_message_iter_open_container(&anIter, DBUS_TYPE_ARRAY, "{sv}", &aDictIter);
    const StMprisState aState = fetchState();
    for (size_t anIter = 0; anIter < aPropsNb; ++anIter) {
        DBusMessageIter anEntryIter;
        if (!dbus_message_iter_open_container(&aDictIter, stDictEntryType(), nullptr, &anEntryIter)) {
            continue;
        }
        const char* aPropName = aProps[anIter];
        dbus_message_iter_append_basic(&anEntryIter, DBUS_TYPE_STRING, &aPropName);
        appendPropertyVariant(anEntryIter, anIface, aPropName, aState);
        dbus_message_iter_close_container(&aDictIter, &anEntryIter);
    }
    dbus_message_iter_close_container(&anIter, &aDictIter);
    sendReply(aReply);
    return DBUS_HANDLER_RESULT_HANDLED;
}

void StDBusMpris::applyPropertySet(const StString& thePropName,
                                   const int       theValueType,
                                   const void*     theValue) {
    if (theValueType == DBUS_TYPE_DOUBLE && thePropName.isEquals(stCString("Volume"))) {
        double aVolume = *(const double* )theValue;
        if (aVolume < 0.0) {
            aVolume = 0.0;
        } else if (aVolume > 1.0) {
            aVolume = 1.0;
        }
        myPlayer->params.AudioGain->setValue(myPlayer->volumeToGain(myPlayer->params.AudioGain, GLfloat(aVolume)));
    } else if (theValueType == DBUS_TYPE_BOOLEAN && thePropName.isEquals(stCString("Shuffle"))) {
        myPlayer->params.IsShuffle->setValue(*(const bool* )theValue);
    } else if (theValueType == DBUS_TYPE_STRING && thePropName.isEquals(stCString("LoopStatus"))) {
        const StString aLoopStatus((const char* )theValue);
        if (aLoopStatus.isEquals(stCString("Track"))) {
            myPlayer->params.ToLoopSingle->setValue(true);
        } else {
            myPlayer->params.ToLoopSingle->setValue(false);
            myPlayer->myPlayList->setLoop(aLoopStatus.isEquals(stCString("Playlist")));
        }
    }
}

DBusHandlerResult StDBusMpris::doPropertySet(DBusMessage* theMsg) {
    DBusMessageIter anIter;
    if (!dbus_message_iter_init(theMsg, &anIter) || dbus_message_iter_get_arg_type(&anIter) != DBUS_TYPE_STRING) {
        sendError(theMsg, DBUS_ERROR_INVALID_ARGS);
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    char* anIface = nullptr;
    dbus_message_iter_get_basic(&anIter, &anIface);
    if (!dbus_message_iter_next(&anIter) || dbus_message_iter_get_arg_type(&anIter) != DBUS_TYPE_STRING) {
        sendError(theMsg, DBUS_ERROR_INVALID_ARGS);
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    char* aProp = nullptr;
    dbus_message_iter_get_basic(&anIter, &aProp);
    if (!dbus_message_iter_next(&anIter) || dbus_message_iter_get_arg_type(&anIter) != DBUS_TYPE_VARIANT) {
        sendError(theMsg, DBUS_ERROR_INVALID_ARGS);
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    DBusMessageIter aVarIter;
    dbus_message_iter_recurse(&anIter, &aVarIter);
    const int aValueType = dbus_message_iter_get_arg_type(&aVarIter);
    if (aValueType == DBUS_TYPE_STRING) {
        char* aStrValue = nullptr;
        dbus_message_iter_get_basic(&aVarIter, &aStrValue);
        applyPropertySet(StString(aProp), aValueType, aStrValue);
    } else if (aValueType == DBUS_TYPE_DOUBLE) {
        double aNumValue = 0.0;
        dbus_message_iter_get_basic(&aVarIter, &aNumValue);
        applyPropertySet(StString(aProp), aValueType, &aNumValue);
    } else if (aValueType == DBUS_TYPE_BOOLEAN) {
        dbus_bool_t aDbusValue = FALSE;
        dbus_message_iter_get_basic(&aVarIter, &aDbusValue);
        const bool aValue = (aDbusValue != FALSE);
        applyPropertySet(StString(aProp), aValueType, &aValue);
    } else {
        sendError(theMsg, DBUS_ERROR_INVALID_ARGS);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    sendReply(dbus_message_new_method_return(theMsg));
    return DBUS_HANDLER_RESULT_HANDLED;
}

DBusHandlerResult StDBusMpris::doIntrospect(DBusMessage* theMsg) {
    DBusMessage* aReply = dbus_message_new_method_return(theMsg);
    DBusMessageIter anIter;
    dbus_message_iter_init_append(aReply, &anIter);
    dbus_message_iter_append_basic(&anIter, DBUS_TYPE_STRING, &THE_INTROSPECT_XML);
    sendReply(aReply);
    return DBUS_HANDLER_RESULT_HANDLED;
}

DBusHandlerResult StDBusMpris::doRootMethod(DBusMessage* theMsg) {
    const char* aMember = dbus_message_get_member(theMsg);
    if (std::strcmp(aMember, "Raise") == 0) {
        if (myPlayer->myWindow.get() != nullptr) {
            myPlayer->myWindow->show();
        }
    } else if (std::strcmp(aMember, "Quit") == 0) {
        myPlayer->invokeAction(StMoviePlayer::Action_Quit);
    } else {
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }
    sendReply(dbus_message_new_method_return(theMsg));
    return DBUS_HANDLER_RESULT_HANDLED;
}

DBusHandlerResult StDBusMpris::doPlayerMethod(DBusMessage* theMsg) {
    const char* aMember = dbus_message_get_member(theMsg);
    StVideo* aVideo = myPlayer->myVideo.get();
    if (aVideo == nullptr) {
        sendError(theMsg, DBUS_ERROR_FAILED);
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    if (std::strcmp(aMember, "Next") == 0) {
        myPlayer->invokeAction(StMoviePlayer::Action_ListNextExt);
    } else if (std::strcmp(aMember, "Previous") == 0) {
        myPlayer->invokeAction(StMoviePlayer::Action_ListPrevExt);
    } else if (std::strcmp(aMember, "PlayPause") == 0) {
        myPlayer->invokeAction(StMoviePlayer::Action_PlayPause);
    } else if (std::strcmp(aMember, "Stop") == 0) {
        myPlayer->invokeAction(StMoviePlayer::Action_Stop);
    } else if (std::strcmp(aMember, "Play") == 0) {
        double aDuration = 0.0, aPos = 0.0;
        bool isVideoPlayed = false, isAudioPlayed = false;
        if(!aVideo->getPlaybackState(aDuration, aPos, isVideoPlayed, isAudioPlayed)) {
            aVideo->pushPlayEvent(ST_PLAYEVENT_RESUME);
        }
    } else if (std::strcmp(aMember, "Pause") == 0) {
        double aDuration = 0.0, aPos = 0.0;
        bool isVideoPlayed = false, isAudioPlayed = false;
        if(aVideo->getPlaybackState(aDuration, aPos, isVideoPlayed, isAudioPlayed)) {
            aVideo->pushPlayEvent(ST_PLAYEVENT_PAUSE);
        }
    } else if (std::strcmp(aMember, "Seek") == 0
            || std::strcmp(aMember, "SetPosition") == 0) {
        StDBusError anErr;
        char* aTrackId = nullptr;
        dbus_int64_t aPosUs = 0;
        bool isOk = false;
        if (std::strcmp(aMember, "Seek") == 0) {
            dbus_int64_t anOffsetUs = 0;
            isOk = dbus_message_get_args(theMsg, &anErr.Err,
                                         DBUS_TYPE_INT64, &anOffsetUs,
                                         DBUS_TYPE_INVALID) != 0;
            if (isOk) {
                const StMprisState aState = fetchState();
                double aNewPos = aState.position + double(anOffsetUs) / 1000000.0;
                if (aNewPos < 0.0) {
                    aNewPos = 0.0;
                } else if (aState.duration > 0.0 && aNewPos > aState.duration) {
                    aNewPos = aState.duration;
                }
                aPosUs = dbus_int64_t(aNewPos * 1000000.0 + 0.5);
            }
        } else {
            isOk = dbus_message_get_args(theMsg, &anErr.Err,
                                         DBUS_TYPE_OBJECT_PATH, &aTrackId,
                                         DBUS_TYPE_INT64, &aPosUs,
                                         DBUS_TYPE_INVALID) != 0;
        }
        if (!isOk) {
            sendError(theMsg, DBUS_ERROR_INVALID_ARGS);
            return DBUS_HANDLER_RESULT_HANDLED;
        }

        double aNewPos = double(aPosUs) / 1000000.0;
        if (aNewPos < 0.0) {
            aNewPos = 0.0;
        }
        aVideo->pushPlayEvent(ST_PLAYEVENT_SEEK, aNewPos);
        emitSeeked(aNewPos);
    } else {
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }
    sendReply(dbus_message_new_method_return(theMsg));
    return DBUS_HANDLER_RESULT_HANDLED;
}

void StDBusMpris::emitSeeked(double thePositionSec) {
    DBusMessage* aSigMsg = dbus_message_new_signal(THE_MPRIS_PATH, THE_MPRIS_PLAYER_IFACE, "Seeked");
    if (aSigMsg == nullptr) {
        return;
    }
    const dbus_int64_t aPosUs = dbus_int64_t(thePositionSec * 1000000.0 + 0.5);
    DBusMessageIter anIter;
    dbus_message_iter_init_append(aSigMsg, &anIter);
    dbus_message_iter_append_basic(&anIter, DBUS_TYPE_INT64, &aPosUs);
    dbus_connection_send(myConn, aSigMsg, nullptr);
    dbus_connection_flush(myConn);
    dbus_message_unref(aSigMsg);
}

void StDBusMpris::emitPropertiesChanged() {
    DBusMessage* aSigMsg = dbus_message_new_signal(THE_MPRIS_PATH, DBUS_INTERFACE_PROPERTIES, "PropertiesChanged");
    if (aSigMsg == nullptr) {
        return;
    }
    DBusMessageIter anIter;
    dbus_message_iter_init_append(aSigMsg, &anIter);

    const char* anIfaceName = THE_MPRIS_PLAYER_IFACE;
    dbus_message_iter_append_basic(&anIter, DBUS_TYPE_STRING, &anIfaceName);

    DBusMessageIter aDictIter;
    dbus_message_iter_open_container(&anIter, DBUS_TYPE_ARRAY, "{sv}", &aDictIter);
    {
        DBusMessageIter anEntryIter;
        if (dbus_message_iter_open_container(&aDictIter, stDictEntryType(), nullptr, &anEntryIter)) {
            const char* aPropName = "PlaybackStatus";
            dbus_message_iter_append_basic(&anEntryIter, DBUS_TYPE_STRING, &aPropName);
            appendPropertyVariant(anEntryIter, THE_MPRIS_PLAYER_IFACE, "PlaybackStatus", myLastState);
            dbus_message_iter_close_container(&aDictIter, &anEntryIter);
        }
        if (dbus_message_iter_open_container(&aDictIter, stDictEntryType(), nullptr, &anEntryIter)) {
            const char* aPropName = "Metadata";
            dbus_message_iter_append_basic(&anEntryIter, DBUS_TYPE_STRING, &aPropName);
            appendPropertyVariant(anEntryIter, THE_MPRIS_PLAYER_IFACE, "Metadata", myLastState);
            dbus_message_iter_close_container(&aDictIter, &anEntryIter);
        }
        if (dbus_message_iter_open_container(&aDictIter, stDictEntryType(), nullptr, &anEntryIter)) {
            const char* aPropName = "Volume";
            dbus_message_iter_append_basic(&anEntryIter, DBUS_TYPE_STRING, &aPropName);
            appendPropertyVariant(anEntryIter, THE_MPRIS_PLAYER_IFACE, "Volume", myLastState);
            dbus_message_iter_close_container(&aDictIter, &anEntryIter);
        }
        if (dbus_message_iter_open_container(&aDictIter, stDictEntryType(), nullptr, &anEntryIter)) {
            const char* aPropName = "Shuffle";
            dbus_message_iter_append_basic(&anEntryIter, DBUS_TYPE_STRING, &aPropName);
            appendPropertyVariant(anEntryIter, THE_MPRIS_PLAYER_IFACE, "Shuffle", myLastState);
            dbus_message_iter_close_container(&aDictIter, &anEntryIter);
        }
        if (dbus_message_iter_open_container(&aDictIter, stDictEntryType(), nullptr, &anEntryIter)) {
            const char* aPropName = "LoopStatus";
            dbus_message_iter_append_basic(&anEntryIter, DBUS_TYPE_STRING, &aPropName);
            appendPropertyVariant(anEntryIter, THE_MPRIS_PLAYER_IFACE, "LoopStatus", myLastState);
            dbus_message_iter_close_container(&aDictIter, &anEntryIter);
        }
    }
    dbus_message_iter_close_container(&anIter, &aDictIter);

    DBusMessageIter anArrIter;
    dbus_message_iter_open_container(&anIter, DBUS_TYPE_ARRAY, "s", &anArrIter);
    dbus_message_iter_close_container(&anIter, &anArrIter);

    dbus_connection_send(myConn, aSigMsg, nullptr);
    dbus_connection_flush(myConn);
    dbus_message_unref(aSigMsg);
}

#endif // ST_HAVE_DBUS
