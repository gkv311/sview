/**
 * This source is a part of sView program.
 *
 * Copyright © Kirill Gavrilov, 2016-2026
 */

#include "StCADMsgPrinter.h"

#include <TCollection_AsciiString.hxx>
#include <TCollection_ExtendedString.hxx>

StCADMsgPrinter::StCADMsgPrinter(const std::shared_ptr<StMsgQueue>& theMsgQueue)
: myMsgQueue(theMsgQueue) {}

void StCADMsgPrinter::Send(const TCollection_ExtendedString& theString,
                           const Message_Gravity             theGravity) const {
    send(StString((const stUtf16_t* )theString.ToExtString()), theGravity);
}

void StCADMsgPrinter::Send(const Standard_CString theString,
                           const Message_Gravity  theGravity) const {
    StCString aCString = {};
    aCString.String = theString;
    StString::strGetAdvance(aCString.String, size_t(-1), aCString.Size, aCString.Length);
    send(aCString, theGravity);
}

void StCADMsgPrinter::Send(const TCollection_AsciiString& theString,
                           const Message_Gravity          theGravity) const {
    StCString aCString = {};
    aCString.String = theString.ToCString();
    StString::strGetAdvance(aCString.String, size_t(-1), aCString.Size, aCString.Length);
    send(aCString, theGravity);
}

void StCADMsgPrinter::send(const TCollection_AsciiString& theString,
                           const Message_Gravity          theGravity) const {
    StCString aCString = {};
    aCString.String = theString.ToCString();
    StString::strGetAdvance(aCString.String, size_t(-1), aCString.Size, aCString.Length);
    send(aCString, theGravity);
}

void StCADMsgPrinter::send(const StCString&      theString,
                           const Message_Gravity theGravity) const {
    if (theGravity < myTraceLevel) {
        ST_DEBUG_LOG(theString);
        return;
    }

    switch (theGravity) {
        case Message_Trace:
        case Message_Info: {
            ST_DEBUG_LOG(theString);
            break;
        }
        case Message_Warning: {
            myMsgQueue->pushInfo(theString);
            break;
        }
        case Message_Alarm:
        case Message_Fail: {
            myMsgQueue->pushError(theString);
            break;
        }
    }
}
