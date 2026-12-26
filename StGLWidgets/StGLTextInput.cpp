/**
 * StGLWidgets, small C++ toolkit for writing GUI using OpenGL.
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#include <StGLWidgets/StGLTextInput.h>

#include <StGLWidgets/StGLRootWidget.h>
#include <StGLWidgets/StGLTextProgram.h>
#include <StGLWidgets/StGLTextBorderProgram.h>

#include <StGL/StGLContext.h>
#include <StGLCore/StGLCore20.h>

#include <StCore/StEvent.h>

StGLTextInput::StGLTextInput(StGLWidget* theParent,
                             const int theLeft, const int theTop,
                             const StGLCorner theCorner,
                             const int theWidth, const int theHeight,
                             const FontSize theSize)
: StGLTextArea(theParent, theLeft, theTop, theCorner, theWidth, theHeight, theSize),
  mySelectionColor(0.29f, 0.56f, 0.86f, 0.40f) {
    setBorder(true);
    setupAlignment(StGLTextFormatter::ST_ALIGN_X_LEFT,
                   StGLTextFormatter::ST_ALIGN_Y_TOP);
}

StGLTextInput::~StGLTextInput() {
    if (myRoot->getFocus() == this) {
        myRoot->setFocus(NULL);
    }

    StGLContext& aCtx = getContext();
    mySelVertBuf.release(aCtx);
    myCursorVertBuf.release(aCtx);
}

bool StGLTextInput::setText(const StString& theText) {
    const bool isChanged = StGLTextArea::setText(theText);
    const size_t aLen = getText().getLength();
    myCursorPos    = aLen;
    mySelectAnchor = aLen;
    myIsSelecting  = false;
    return isChanged;
}

bool StGLTextInput::stglInit() {
    if (!StGLTextArea::stglInit()) {
        return false;
    }
    myTextWidth   = -1.0f; // single-line input - text is never wrapped
    myToRecompute = true;
    StGLContext& aCtx = getContext();
    mySelVertBuf.init(aCtx);
    myCursorVertBuf.init(aCtx);
    return true;
}

void StGLTextInput::setCursorPos(size_t thePos,
                                 const bool theToExtendSelection) {
    const size_t aLen = getText().getLength();
    if (thePos > aLen) {
        thePos = aLen;
    }
    myCursorPos = thePos;
    if (!theToExtendSelection) {
        mySelectAnchor = thePos;
    }
}

GLfloat StGLTextInput::cursorOffsetX(size_t theCharIndex) {
    if (myFont.get() == nullptr) {
        return 0.0f;
    }
    std::shared_ptr<StGLFontEntry>& aFontGenEntry = myFont->changeFont();
    if (aFontGenEntry.get() == nullptr) {
        return 0.0f;
    }
    std::shared_ptr<StFTFont>& aFontGen = aFontGenEntry->getFont();
    if (aFontGen.get() == nullptr || !aFontGen->isValid()) {
        return 0.0f;
    }
    aFontGen->setActiveStyle(myFormatter.getDefaultStyle());

    GLfloat aWidth = 0.0f;
    size_t  aCharId = 0;
    for(StUtf8Iter anIter = getText().iterator(); *anIter != 0 && aCharId < theCharIndex; ++anIter, ++aCharId) {
        const stUtf32_t aCharThis = *anIter;
        StUtf8Iter      aNextIter = anIter;
        const stUtf32_t aCharNext = *++aNextIter;
        if(aCharThis == '\x0D'
        || aCharThis == '\x0A') {
            continue;
        }
        const StFTFont::Subset          aSubset = StFTFont::subset(aCharThis);
        std::shared_ptr<StGLFontEntry>& anEntry = myFont->changeFont(aSubset);
        if (anEntry.get() != nullptr && anEntry->getFont().get() != nullptr) {
            aWidth += anEntry->getFont()->getAdvanceX(aCharThis, aCharNext);
        } else {
            aWidth += aFontGen->getAdvanceX(aCharThis, aCharNext);
        }
    }
    return aWidth;
}

size_t StGLTextInput::charIndexAtPoint(const StPointD_t& thePointZo) {
    const StRectI_t aAbsRect = getRectPxAbsolute();
    const StPointI_t aPtPx(int(myRoot->getRectPx().width()  * thePointZo.x()),
                           int(myRoot->getRectPx().height() * thePointZo.y()));
    const GLfloat aLocalX = GLfloat(aPtPx.x() - aAbsRect.left() - myMargins.left);

    const StString& aText = getText();
    const size_t aLen = aText.getLength();
    size_t aCharId = 0;
    GLfloat aOffset = 0.0f;
    for (StUtf8Iter anIter = aText.iterator(); *anIter != 0; ++anIter, ++aCharId) {
        const stUtf32_t aCharThis = *anIter;
        StUtf8Iter      aNextIter = anIter;
        const stUtf32_t aCharNext = *++aNextIter;
        GLfloat anAdvance = 0.0f;
        if (aCharThis != '\x0D' && aCharThis != '\x0A') {
            const StFTFont::Subset          aSubset = StFTFont::subset(aCharThis);
            std::shared_ptr<StGLFontEntry>& anEntry = myFont->changeFont(aSubset);
            anAdvance = (anEntry.get() != nullptr && anEntry->getFont().get() != nullptr)
                      ? anEntry->getFont()->getAdvanceX(aCharThis, aCharNext)
                      : 0.0f;
        }
        if (aLocalX <= aOffset + anAdvance * 0.5f) {
            return aCharId;
        }
        aOffset += anAdvance;
    }
    return aLen;
}

StString StGLTextInput::getSelectedText() const {
    const size_t aFrom = stMin(myCursorPos, mySelectAnchor);
    const size_t aTo   = stMax(myCursorPos, mySelectAnchor);
    return getText().subString(aFrom, aTo);
}

void StGLTextInput::selectAll() {
    mySelectAnchor = 0;
    myCursorPos    = getText().getLength();
}

void StGLTextInput::eraseSelection() {
    if (!hasSelection()) {
        return;
    }
    const size_t aFrom = stMin(myCursorPos, mySelectAnchor);
    const size_t aTo   = stMax(myCursorPos, mySelectAnchor);
    const StString& aText = getText();
    const StString aNewText = aText.subString(0, aFrom)
                            + aText.subString(aTo, aText.getLength());
    StGLTextArea::setText(aNewText);
    myCursorPos    = aFrom;
    mySelectAnchor = aFrom;
}

void StGLTextInput::insertText(const StString& theText) {
    // single-line input - filter out line breaks
    StString aFiltered;
    for (StUtf8Iter anIter(theText.toCString()); *anIter != 0; ++anIter) {
        if (*anIter == '\x0D' || *anIter == '\x0A') {
            continue;
        }
        const stUtf32_t aBuf[2] = {*anIter, stUtf32_t(0)};
        aFiltered += StString(aBuf, 1);
    }

    eraseSelection();
    const StString& aText = getText();
    const StString aNewText = aText.subString(0, myCursorPos)
                            + aFiltered
                            + aText.subString(myCursorPos, aText.getLength());
    StGLTextArea::setText(aNewText);
    myCursorPos    += aFiltered.getLength();
    mySelectAnchor  = myCursorPos;
}

void StGLTextInput::copySelection() {
    if (!hasSelection()) {
        return;
    }
    StString aText = getSelectedText();
    bool isConsumed = false;
    signals.onClipboardCopy(aText, isConsumed);
}

void StGLTextInput::pasteClipboard() {
    StString aText;
    bool isConsumed = false;
    signals.onClipboardPaste(aText, isConsumed);
    if (isConsumed) {
        insertText(aText);
    }
}

bool StGLTextInput::tryClick(const StClickEvent& theEvent,
                             bool&               theIsItemClicked) {
    if (!isVisible()) {
        return false;
    }
    StGLTextArea::tryClick(theEvent, theIsItemClicked); // process children
    if (theIsItemClicked
    || !isPointIn(StPointD_t(theEvent.PointX, theEvent.PointY))) {
        return theIsItemClicked;
    }

    getRoot()->setFocus(this);
    myIsSelecting = true;
    myCursorPos    = charIndexAtPoint(StPointD_t(theEvent.PointX, theEvent.PointY));
    mySelectAnchor = myCursorPos;
    setClicked(theEvent.Button, true);
    theIsItemClicked = true;
    return true;
}

bool StGLTextInput::tryUnClick(const StClickEvent& theEvent,
                               bool&               theIsItemUnclicked) {
    if (!isVisible()) {
        return false;
    }
    const bool selfClicked = isClicked(theEvent.Button)
                          && isPointIn(StPointD_t(theEvent.PointX, theEvent.PointY));
    setClicked(theEvent.Button, false);
    myIsSelecting = false;
    if (selfClicked) {
        theIsItemUnclicked = true;
        return true;
    }
    return false;
}

void StGLTextInput::stglUpdate(const StPointD_t& theCursorZo,
                               bool              theIsPreciseInput) {
    StGLTextArea::stglUpdate(theCursorZo, theIsPreciseInput);
    if (myIsSelecting && isClicked(ST_MOUSE_LEFT)) {
        const size_t aCharId = charIndexAtPoint(getRoot()->getCursorZo());
        if (aCharId != myCursorPos) {
            myCursorPos = aCharId;
        }
    }
}

bool StGLTextInput::doKeyDown(const StKeyEvent& theEvent) {
    const bool isCtrl  = (theEvent.Flags & ST_VF_CONTROL) != 0;
    const bool isShift = (theEvent.Flags & ST_VF_SHIFT) != 0;
    switch (theEvent.VKey) {
        case ST_VK_RETURN: {
            signals.onTextEntered(getText());
            return true;
        }
        case ST_VK_ESCAPE: {
            getRoot()->setFocus(NULL);
            return true;
        }
        default: break;
    }

    if (isCtrl) {
        switch(theEvent.VKey) {
            case ST_VK_A: selectAll(); return true;
            case ST_VK_C: copySelection(); return true;
            case ST_VK_X: copySelection(); eraseSelection(); return true;
            case ST_VK_V: pasteClipboard(); return true;
            default: break;
        }
    }

    if (theEvent.Char >= 0x20 && theEvent.Char != 0x7F) {
        const stUtf32_t aBuf[2] = {theEvent.Char, stUtf32_t(0)};
        insertText(StString(aBuf, 1));
        return true;
    }

    switch(theEvent.VKey) {
        case ST_VK_BACK: {
            if (hasSelection()) {
                eraseSelection();
            } else if (myCursorPos > 0) {
                const StString& aText = getText();
                const StString aNewText = aText.subString(0, myCursorPos - 1)
                                        + aText.subString(myCursorPos, aText.getLength());
                StGLTextArea::setText(aNewText);
                myCursorPos   -= 1;
                mySelectAnchor = myCursorPos;
            }
            return true;
        }
        case ST_VK_DELETE: {
            if (hasSelection()) {
                eraseSelection();
            } else if (myCursorPos < getText().getLength()) {
                const StString& aText = getText();
                const StString aNewText = aText.subString(0, myCursorPos)
                                        + aText.subString(myCursorPos + 1, aText.getLength());
                StGLTextArea::setText(aNewText);
                mySelectAnchor = myCursorPos;
            }
            return true;
        }
        case ST_VK_LEFT: {
            if (myCursorPos > 0) {
                setCursorPos(hasSelection() && !isShift
                             ? stMin(myCursorPos, mySelectAnchor)
                             : myCursorPos - 1, isShift);
            }
            return true;
        }
        case ST_VK_RIGHT: {
            if (myCursorPos < getText().getLength()) {
                setCursorPos(hasSelection() && !isShift
                             ? stMax(myCursorPos, mySelectAnchor)
                             : myCursorPos + 1, isShift);
            }
            return true;
        }
        case ST_VK_HOME: {
            setCursorPos(0, isShift);
            return true;
        }
        case ST_VK_END: {
            setCursorPos(getText().getLength(), isShift);
            return true;
        }
        default:
            return false;
    }
}

void StGLTextInput::stglDraw(unsigned int theView) {
    if (!myIsInitialized || !isVisible()) {
        return;
    }

    StGLContext& aCtx = getContext();
    StGLVec4 aTextColor = myTextColor;
    aTextColor.a()   *= myOpacity;
    myShadowColor.a() = myBackColor.a() = myBorderColor.a() = myOpacity;
    formatText(aCtx);

    StRectI_t aTextRectPx = getRectPx();
    aTextRectPx.left()   += myMargins.left;
    aTextRectPx.right()  -= myMargins.right;
    aTextRectPx.top()    += myMargins.top;
    aTextRectPx.bottom() -= myMargins.bottom;
    StRectD_t aTextRectGl = getRoot()->getRectGl(getAbsolute(aTextRectPx));

    StRectD_t aZParams; getCamera()->getZParams(aZParams);
    const GLfloat aSizeOut = 2.0f * GLfloat(aZParams.top()) / GLfloat(getRoot()->getRootFullSizeY());

    aCtx.core20fwd->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    aCtx.core20fwd->glEnable(GL_BLEND);

    // draw background + border
    if (myToShowBorder) {
        if (myBorderOVertBuf.getElemsCount() == 0) {
            recomputeBorder(aCtx);
        }

        StGLTextBorderProgram& aBorderProgram = myRoot->getTextBorderProgram();
        aBorderProgram.use(aCtx);
        aBorderProgram.setDisplacement(aCtx,
                                       StGLVec3(GLfloat(aTextRectGl.left()) + getRoot()->getScreenDispX() + myTextDX,
                                                GLfloat(aTextRectGl.top()), 0.0f),
                                       aSizeOut);

        aBorderProgram.setColor(aCtx, myBorderColor);
        myBorderOVertBuf.bindVertexAttrib(aCtx, aBorderProgram.getVVertexLoc());
        aCtx.core20fwd->glDrawArrays(GL_TRIANGLE_STRIP, 0, GLsizei(myBorderOVertBuf.getElemsCount()));
        myBorderOVertBuf.unBindVertexAttrib(aCtx, aBorderProgram.getVVertexLoc());

        aBorderProgram.setColor(aCtx, myBackColor);
        myBorderIVertBuf.bindVertexAttrib(aCtx, aBorderProgram.getVVertexLoc());
        aCtx.core20fwd->glDrawArrays(GL_TRIANGLE_STRIP, 0, GLsizei(myBorderIVertBuf.getElemsCount()));
        myBorderIVertBuf.unBindVertexAttrib(aCtx, aBorderProgram.getVVertexLoc());
        aBorderProgram.unuse(aCtx);
    }

    // draw selection quad under the text
    if (hasSelection()) {
        const size_t aFrom = stMin(myCursorPos, mySelectAnchor);
        const size_t aTo   = stMax(myCursorPos, mySelectAnchor);
        const GLfloat aX0 = cursorOffsetX(aFrom);
        const GLfloat aX1 = cursorOffsetX(aTo);
        GLfloat aTop = myTextBndBox.top();
        GLfloat aBottom = myTextBndBox.bottom();
        if (aTop - aBottom < 1.0f) {
            aBottom = aTop - GLfloat(getRectPx().height()) * 0.5f;
        }
        const GLfloat aQuad[4 * 4] = {
            aX1, aTop,    0.0f, 1.0f, // top-right
            aX1, aBottom, 0.0f, 1.0f, // bottom-right
            aX0, aTop,    0.0f, 1.0f, // top-left
            aX0, aBottom, 0.0f, 1.0f  // bottom-left
        };
        mySelVertBuf.init(aCtx, 4, 4, aQuad);

        StGLTextBorderProgram& aBorderProgram = myRoot->getTextBorderProgram();
        aBorderProgram.use(aCtx);
        aBorderProgram.setDisplacement(aCtx,
                                       StGLVec3(GLfloat(aTextRectGl.left()) + getRoot()->getScreenDispX() + myTextDX,
                                                GLfloat(aTextRectGl.top()), 0.0f),
                                       aSizeOut);
        StGLVec4 aSelColor = mySelectionColor;
        aSelColor.a() *= myOpacity;
        aBorderProgram.setColor(aCtx, aSelColor);
        mySelVertBuf.bindVertexAttrib(aCtx, aBorderProgram.getVVertexLoc());
        aCtx.core20fwd->glDrawArrays(GL_TRIANGLE_STRIP, 0, GLsizei(mySelVertBuf.getElemsCount()));
        mySelVertBuf.unBindVertexAttrib(aCtx, aBorderProgram.getVVertexLoc());
        aBorderProgram.unuse(aCtx);
    }

    // draw text
    aCtx.core20fwd->glActiveTexture(GL_TEXTURE0);
    StGLTextProgram& aTextProgram = myRoot->getTextProgram();
    aTextProgram.use(aCtx);
    aTextProgram.setDisplacement(aCtx,
                                 StGLVec3(GLfloat(aTextRectGl.left()) + getRoot()->getScreenDispX() + myTextDX,
                                          GLfloat(aTextRectGl.top()), 0.0f),
                                 aSizeOut);
    aTextProgram.setColor(aCtx, aTextColor);
    drawText(aCtx);
    aTextProgram.unuse(aCtx);

    // draw cursor line when widget has input focus
    if (myHasFocus) {
        const GLfloat aCurX = cursorOffsetX(myCursorPos);
        const GLfloat aCurW = GLfloat(myRoot->scale(2));
        GLfloat aTop = myTextBndBox.top();
        GLfloat aBottom = myTextBndBox.bottom();
        if (aTop - aBottom < 1.0f) {
            aBottom = aTop - GLfloat(getRectPx().height()) * 0.5f;
        }
        const GLfloat aQuad[4 * 4] = {
            aCurX + aCurW, aTop,    0.0f, 1.0f, // top-right
            aCurX + aCurW, aBottom, 0.0f, 1.0f, // bottom-right
            aCurX,         aTop,    0.0f, 1.0f, // top-left
            aCurX,         aBottom, 0.0f, 1.0f  // bottom-left
        };
        myCursorVertBuf.init(aCtx, 4, 4, aQuad);

        StGLTextBorderProgram& aBorderProgram = myRoot->getTextBorderProgram();
        aBorderProgram.use(aCtx);
        aBorderProgram.setDisplacement(aCtx,
                                       StGLVec3(GLfloat(aTextRectGl.left()) + getRoot()->getScreenDispX() + myTextDX,
                                                GLfloat(aTextRectGl.top()), 0.0f),
                                       aSizeOut);
        aBorderProgram.setColor(aCtx, aTextColor);
        myCursorVertBuf.bindVertexAttrib(aCtx, aBorderProgram.getVVertexLoc());
        aCtx.core20fwd->glDrawArrays(GL_TRIANGLE_STRIP, 0, GLsizei(myCursorVertBuf.getElemsCount()));
        myCursorVertBuf.unBindVertexAttrib(aCtx, aBorderProgram.getVVertexLoc());
        aBorderProgram.unuse(aCtx);
    }

    aCtx.core20fwd->glDisable(GL_BLEND);

    StGLWidget::stglDraw(theView);
}
