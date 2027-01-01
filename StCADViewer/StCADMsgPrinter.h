/**
 * This source is a part of sView program.
 *
 * Copyright © Kirill Gavrilov, 2016-2026
 */

#ifndef __StCADMsgPrinter_h_
#define __StCADMsgPrinter_h_

#include <Message_Printer.hxx>
#include <StStrings/StMsgQueue.h>

#include <memory>

/**
 * Printer redirecting OCCT messages to GUI.
 */
class StCADMsgPrinter : public Message_Printer {

        public:

    /**
     * Main constructor.
     */
    ST_LOCAL StCADMsgPrinter(const std::shared_ptr<StMsgQueue>& theMsgQueue);

    /**
     * Send specified message - redirector.
     */
    ST_LOCAL virtual void Send(const TCollection_ExtendedString& theString,
                               const Message_Gravity             theGravity) const override;

    /**
     * Send specified message - redirector.
     */
    ST_LOCAL virtual void Send(const Standard_CString theString,
                               const Message_Gravity  theGravity) const override;

    /**
     * Send specified message - redirector.
     */
    ST_LOCAL virtual void Send(const TCollection_AsciiString& theString,
                               const Message_Gravity          theGravity) const override;

    /**
     * Send specified message - main implementation.
     */
    ST_LOCAL void send(const StCString&      theString,
                       const Message_Gravity theGravity) const;

    /**
     * Send a string message with specified trace level.
     */
    ST_LOCAL virtual void send(const TCollection_AsciiString& theString,
                               const Message_Gravity theGravity) const override;

        private:

    std::shared_ptr<StMsgQueue> myMsgQueue;

        public:

    DEFINE_STANDARD_RTTI_INLINE(StCADMsgPrinter, Message_Printer)

};

#endif // __StCADMsgPrinter_h_
