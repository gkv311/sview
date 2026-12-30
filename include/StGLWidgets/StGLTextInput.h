/**
 * StGLWidgets, small C++ toolkit for writing GUI using OpenGL.
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __StGLTextInput_h_
#define __StGLTextInput_h_

#include <StGL/StGLVertexBuffer.h>

#include <StGLWidgets/StGLTextArea.h>

/**
 * Single-line text input widget supporting text cursor,
 * selection by mouse, keyboard input and clipboard copy/paste.
 */
class StGLTextInput : public StGLTextArea {

        public:

    /** Main constructor. */
    ST_CPPEXPORT StGLTextInput(StGLWidget* theParent,
                               const int theLeft = 32, const int theTop = 32,
                               const StGLCorner theCorner = StGLCorner(ST_VCORNER_TOP, ST_HCORNER_LEFT),
                               const int theWidth = 256, const int theHeight = 32,
                               const FontSize theSize = StGLTextArea::SIZE_NORMAL);

    /** Destructor. */
    ST_CPPEXPORT virtual ~StGLTextInput();

    /** Setup new text and reset the cursor / selection state (cursor at end). */
    ST_CPPEXPORT virtual bool setText(const StString& theText) ST_ATTR_OVERRIDE;

    /** Return current cursor position as character index. */
    ST_LOCAL size_t getCursorPos() const { return myCursorPos; }

    /** Setup read-only mode - text can be selected and copied, but not edited. */
    ST_LOCAL void setReadOnly(const bool theIsReadOnly) { myIsReadOnly = theIsReadOnly; }

    /** Setup multi-line mode - text wrapping is preserved and line breaks are allowed. */
    ST_LOCAL void setMultiline(const bool theIsMultiline) { myIsMultiline = theIsMultiline; }

        public:

    ST_CPPEXPORT virtual bool tryClick(const StClickEvent& theEvent,
                                       bool&               theIsItemClicked) ST_ATTR_OVERRIDE;
    ST_CPPEXPORT virtual bool tryUnClick(const StClickEvent& theEvent,
                                         bool&               theIsItemUnclicked) ST_ATTR_OVERRIDE;
    ST_CPPEXPORT virtual bool doKeyDown(const StKeyEvent& theEvent) ST_ATTR_OVERRIDE;
    ST_CPPEXPORT virtual void stglUpdate(const StPointD_t& theCursorZo,
                                         bool              theIsPreciseInput) ST_ATTR_OVERRIDE;
    ST_CPPEXPORT virtual bool stglInit() ST_ATTR_OVERRIDE;
    ST_CPPEXPORT virtual void stglDraw(unsigned int theView) ST_ATTR_OVERRIDE;

        public: //! @name signals

    struct {
        /**
         * Emit callback Slot on RETURN key press within the widget.
         * @param theText (const StString& ) - current text.
         */
        StSignal<void (const StString& )> onTextEntered;

        /**
         * Offer selected text for copying into the system clipboard.
         * @param theText      (StString& ) - selected text to copy.
         * @param theToConsume (bool& ) - set to true by the owner if clipboard is available.
         */
        StSignal<void (StString&, bool& )> onClipboardCopy;

        /**
         * Request text from the system clipboard.
         * @param theText      (StString& ) - fill with clipboard text.
         * @param theToConsume (bool& ) - set to true by the owner on success.
         */
        StSignal<void (StString&, bool& )> onClipboardPaste;
    } signals;

        protected:

    ST_LOCAL bool hasSelection() const { return myCursorPos != mySelectAnchor; }

    ST_LOCAL void insertText(const StString& theText);
    ST_LOCAL void eraseSelection();
    ST_LOCAL StString getSelectedText() const;
    ST_LOCAL void selectAll();
    ST_LOCAL void copySelection();
    ST_LOCAL void pasteClipboard();

    /**
     * Move cursor to specified character index (clamped to text length),
     * extending selection or collapsing it to the new position.
     */
    ST_LOCAL void setCursorPos(size_t     thePos,
                               const bool theToExtendSelection);

    /**
     * Map point (Zero2One coordinates) onto character index.
     */
    ST_LOCAL size_t charIndexAtPoint(const StPointD_t& thePointZo);

    /**
     * Compute boundaries of the run of similar characters (word or whitespace gap)
     * containing the character at specified index.
     */
    ST_LOCAL void getWordRangeAt(size_t  theIndex,
                                 size_t& theRangeFrom,
                                 size_t& theRangeTo);

    /**
     * Compute position (X offset and line vertical bounds in text-local coordinates)
     * of specified character index basing on the formatted glyph rectangles.
     */
    ST_LOCAL void charPosition(size_t theCharIndex,
                               float& theX,
                               float& theTop,
                               float& theBottom);

        private:

    size_t myCursorPos    = 0;    //!< cursor position as character index
    size_t mySelectAnchor = 0;    //!< selection anchor as character index
    bool   myIsSelecting  = false; //!< mouse selection drag in progress
    bool   myIsReadOnly   = false; //!< read-only mode - selection and copy without editing
    bool   myIsMultiline  = false; //!< multi-line mode - wrapped text with line breaks

    double     myLastClickTime  = 0.0; //!< time of the previous click for multi-click detection
    StPointD_t myLastClickPoint;       //!< position of the previous click
    size_t     myClickCount     = 0;   //!< consecutive clicks at the same place counter

    StGLVec4         mySelectionColor; //!< selection quad color
    StGLVertexBuffer mySelVertBuf;     //!< vertex buffer for selection quad
    StGLVertexBuffer myCursorVertBuf;  //!< vertex buffer for cursor line

};

#endif // __StGLTextInput_h_
