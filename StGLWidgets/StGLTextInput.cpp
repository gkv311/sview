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

namespace {

    static bool isSeparator(stUtf32_t theChar) {
        return theChar == ' ' || theChar == '\t'
            || theChar == '\x0D' || theChar == '\x0A'
            || theChar == '/' || theChar == '\\';
    }

}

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
    if (!myIsMultiline) {
        myTextWidth   = -1.0f; // single-line input - text is never wrapped
        myToRecompute = true;
    }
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

void StGLTextInput::charPosition(size_t theCharIndex,
                                 float& theX,
                                 float& theTop,
                                 float& theBottom) {
    theX = theTop = theBottom = 0.0f;
    const std::vector<StGLTile>& aRects = myFormatter.getRects();
    const std::vector<size_t>& aRectCharIds = myFormatter.getRectCharIds();
    const std::vector<StGLTextFormatter::StGLTextLine>& aLines = myFormatter.getLines();
    if (aRects.empty() || aRectCharIds.size() != aRects.size() || aLines.empty()) {
        return;
    }

    // first glyph at/after the requested character
    size_t aRectId = 0;
    while (aRectId < aRectCharIds.size() && aRectCharIds[aRectId] < theCharIndex) {
        ++aRectId;
    }
    if (aRectId >= aRectCharIds.size()) {
        aRectId = aRectCharIds.size() - 1; // end of the text - right edge of the last glyph
        theX = aRects[aRectId].px.right();
    } else {
        theX = aRects[aRectId].px.left();
    }

    // vertical bounds of the line containing the glyph
    for (size_t aLineIter = 0; aLineIter < aLines.size(); ++aLineIter) {
        const StGLTextFormatter::StGLTextLine& aLine = aLines[aLineIter];
        if (aRectId < aLine.RectFrom
        || aRectId > aLine.RectTo) {
            continue;
        }
        theTop    = aRects[aLine.RectFrom].px.top();
        theBottom = aRects[aLine.RectFrom].px.bottom();
        for (size_t aRectIter = aLine.RectFrom + 1; aRectIter <= aLine.RectTo; ++aRectIter) {
            theTop    = stMax(theTop,    aRects[aRectIter].px.top());
            theBottom = stMin(theBottom, aRects[aRectIter].px.bottom());
        }
        return;
    }
    theTop    = aRects[aRectId].px.top();
    theBottom = aRects[aRectId].px.bottom();
}

size_t StGLTextInput::charIndexAtPoint(const StPointD_t& thePointZo) {
    const StRectI_t aAbsRect = getRectPxAbsolute();
    const StPointI_t aPtPx(int(myRoot->getRectPx().width()  * thePointZo.x()),
                           int(myRoot->getRectPx().height() * thePointZo.y()));
    const GLfloat aLocalX = GLfloat(aPtPx.x() - aAbsRect.left() - myMargins.left);
    const GLfloat aLocalY = GLfloat(aPtPx.y() - aAbsRect.top()  - myMargins.top);

    const StString& aText = getText();
    const size_t aLen = aText.getLength();
    const std::vector<StGLTile>& aRects = myFormatter.getRects();
    const std::vector<size_t>& aRectCharIds = myFormatter.getRectCharIds();
    const std::vector<StGLTextFormatter::StGLTextLine>& aLines = myFormatter.getLines();
    if (aRects.empty()
    || aRectCharIds.size() != aRects.size()
    || aLines.empty()) {
        return aLen; // not yet formatted
    }

    // map the point onto a line
    const GLfloat aFirstTopPx = GLfloat(myTextBndBox.top()) - aRects[aLines.front().RectFrom].px.top();
    const GLfloat aSpacing    = stMax(myFormatter.getLineSpacing(), 1.0f);
    const GLfloat aLineFloat  = (aLocalY - aFirstTopPx) / aSpacing + 0.5f;
    const size_t  aLineId = (aLineFloat <= 0.0f)
                          ? 0
                          : stMin(size_t(aLineFloat), aLines.size() - 1);
    const StGLTextFormatter::StGLTextLine& aLine = aLines[aLineId];

    // map the point onto a character within the line
    if (aLocalX < aRects[aLine.RectFrom].px.left()) {
        return aRectCharIds[aLine.RectFrom];
    }
    for (size_t aRectId = aLine.RectFrom; aRectId <= aLine.RectTo; ++aRectId) {
        const StGLRect& aRect = aRects[aRectId].px;
        if (aLocalX >= aRect.right()) {
            continue;
        }
        if (aLocalX > aRect.left()
        && (aLocalX - aRect.left()) > 0.5f * (aRect.right() - aRect.left())) {
            return stMin(aRectCharIds[aRectId] + 1, aLen); // past the middle of the glyph
        }
        return aRectCharIds[aRectId];
    }
    return stMin(aRectCharIds[aLine.RectTo] + 1, aLen);
}

void StGLTextInput::getWordRangeAt(size_t  theIndex,
                                   size_t& theRangeFrom,
                                   size_t& theRangeTo) {
    const StString& aText = getText();
    const size_t aLen = aText.getLength();
    theRangeFrom = 0;
    theRangeTo   = aLen;
    if (theIndex >= aLen) {
        return;
    }

    // find the character class (word / whitespace) at the requested index
    stUtf32_t aCharAt = 0;
    size_t aCharId = 0;
    for (StUtf8Iter anIter(aText.toCString()); *anIter != 0; ++anIter, ++aCharId) {
        if (aCharId == theIndex) {
            aCharAt = *anIter;
            break;
        }
    }
    const bool isWs = isSeparator(aCharAt);

    // expand the run boundaries within a single pass over the string
    bool isToSet = false;
    aCharId = 0;
    for (StUtf8Iter anIter(aText.toCString()); *anIter != 0; ++anIter, ++aCharId) {
        if (aCharId < theIndex) {
            if (isSeparator(*anIter) != isWs) {
                theRangeFrom = aCharId + 1;
            }
        } else if (!isToSet && isSeparator(*anIter) != isWs) {
            theRangeTo = aCharId;
            isToSet = true;
        }
    }
    if (!isToSet) {
        theRangeTo = aLen;
    }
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
    if (myIsReadOnly || !hasSelection()) {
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
    if (myIsReadOnly) {
        return;
    }
    // filter out line breaks in single-line mode
    StString aFiltered;
    for (StUtf8Iter anIter(theText.toCString()); *anIter != 0; ++anIter) {
        if (*anIter == '\x0D'
        || (*anIter == '\x0A' && !myIsMultiline)) {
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
    if (myIsReadOnly) {
        return;
    }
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

    // classify consecutive clicks at the same place
    // (double click selects the word, triple click selects the whole line)
    const StPointD_t aPointZo(theEvent.PointX, theEvent.PointY);
    if (myLastClickTime > 0.0
    && theEvent.Time >= myLastClickTime
    && (theEvent.Time - myLastClickTime) <= 0.4) {
        const StRectI_t aRootRectPx = myRoot->getRectPx();
        const double aDx = (theEvent.PointX - myLastClickPoint.x()) * double(aRootRectPx.width());
        const double aDy = (theEvent.PointY - myLastClickPoint.y()) * double(aRootRectPx.height());
        const double aGapPx = double(myRoot->scale(3));
        if ((aDx * aDx + aDy * aDy) <= aGapPx * aGapPx) {
            myClickCount += 1;
        } else {
            myClickCount = 1;
        }
    } else {
        myClickCount = 1;
    }
    myLastClickTime  = theEvent.Time;
    myLastClickPoint = aPointZo;

    myCursorPos    = charIndexAtPoint(aPointZo);
    mySelectAnchor = myCursorPos;
    if (myClickCount == 2) {
        // double click - select the word (or whitespace gap) under the cursor
        size_t aFrom = 0;
        size_t aTo   = 0;
        getWordRangeAt(myCursorPos, aFrom, aTo);
        mySelectAnchor = aFrom;
        myCursorPos    = aTo;
    } else if (myClickCount >= 3) {
        // triple click - select the entire line (the whole text for single-line input)
        selectAll();
    }
    myIsSelecting = (myClickCount <= 1); // drag selection is meaningful only for a single click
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
    if (myIsReadOnly) {
        // allow selection, copying and cursor navigation only
        switch (theEvent.VKey) {
            case ST_VK_ESCAPE: {
                getRoot()->setFocus(NULL);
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
            default: break;
        }
        if (isCtrl) {
            switch (theEvent.VKey) {
                case ST_VK_A:      selectAll();     return true;
                case ST_VK_C:      copySelection(); return true;
                case ST_VK_INSERT: copySelection(); return true;
                default: break;
            }
        }
        return false;
    }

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

    // draw selection quads under the text (one per covered line)
    if (hasSelection()) {
        const size_t aFrom = stMin(myCursorPos, mySelectAnchor);
        const size_t aTo   = stMax(myCursorPos, mySelectAnchor);
        const std::vector<StGLTile>& aRects = myFormatter.getRects();
        const std::vector<size_t>& aRectCharIds = myFormatter.getRectCharIds();
        const std::vector<StGLTextFormatter::StGLTextLine>& aLines = myFormatter.getLines();
        if (!aRects.empty()
        && aRectCharIds.size() == aRects.size()
        && !aLines.empty()) {
            std::vector<GLfloat> aQuadVerts;
            aQuadVerts.reserve(6 * 4 * aLines.size());
            const size_t aTextLen = getText().getLength();
            for (size_t aLineIter = 0; aLineIter < aLines.size(); ++aLineIter) {
                const StGLTextFormatter::StGLTextLine& aLine = aLines[aLineIter];
                const size_t aLineCharFrom = aRectCharIds[aLine.RectFrom];
                // characters without glyphs (spaces, line break) visually trail the line
                const size_t aLineCharTo = (aLineIter + 1 < aLines.size())
                                         ? aRectCharIds[aLines[aLineIter + 1].RectFrom]
                                         : aTextLen;
                if (aFrom >= aLineCharTo
                || aTo <= aLineCharFrom) {
                    continue; // the line is not covered by the selection
                }

                GLfloat aX0 = 0.0f;
                if (aFrom <= aLineCharFrom) {
                    aX0 = aRects[aLine.RectFrom].px.left();
                } else {
                    size_t aRectId = aLine.RectFrom;
                    while (aRectId <= aLine.RectTo && aRectCharIds[aRectId] < aFrom) {
                        ++aRectId;
                    }
                    aX0 = (aRectId <= aLine.RectTo)
                        ? aRects[aRectId].px.left()
                        : aRects[aLine.RectTo].px.right();
                }
                GLfloat aX1 = 0.0f;
                if (aTo >= aLineCharTo) {
                    aX1 = aRects[aLine.RectTo].px.right();
                } else {
                    size_t aRectId = aLine.RectTo;
                    while (aRectId > aLine.RectFrom && aRectCharIds[aRectId] >= aTo) {
                        --aRectId;
                    }
                    aX1 = aRects[aRectId].px.right();
                }
                GLfloat aTop    = aRects[aLine.RectFrom].px.top();
                GLfloat aBottom = aRects[aLine.RectFrom].px.bottom();
                for (size_t aRectId = aLine.RectFrom + 1; aRectId <= aLine.RectTo; ++aRectId) {
                    aTop    = stMax(aTop,    aRects[aRectId].px.top());
                    aBottom = stMin(aBottom, aRects[aRectId].px.bottom());
                }

                const GLfloat aQuad[6 * 4] = {
                    aX1, aTop,    0.0f, 1.0f, // top-right
                    aX1, aBottom, 0.0f, 1.0f, // bottom-right
                    aX0, aTop,    0.0f, 1.0f, // top-left
                    aX0, aTop,    0.0f, 1.0f, // top-left
                    aX1, aBottom, 0.0f, 1.0f, // bottom-right
                    aX0, aBottom, 0.0f, 1.0f  // bottom-left
                };
                aQuadVerts.insert(aQuadVerts.end(), aQuad, aQuad + 6 * 4);
            }

            if (!aQuadVerts.empty()) {
                mySelVertBuf.init(aCtx, 4, GLsizeiptr(aQuadVerts.size() / 4), aQuadVerts.data());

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
                aCtx.core20fwd->glDrawArrays(GL_TRIANGLES, 0, GLsizei(aQuadVerts.size() / 4));
                mySelVertBuf.unBindVertexAttrib(aCtx, aBorderProgram.getVVertexLoc());
                aBorderProgram.unuse(aCtx);
            }
        }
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
        GLfloat aCurX   = 0.0f;
        GLfloat aTop    = myTextBndBox.top();
        GLfloat aBottom = myTextBndBox.bottom();
        charPosition(myCursorPos, aCurX, aTop, aBottom);
        if (aTop - aBottom < 1.0f) {
            aTop    = myTextBndBox.top();
            aBottom = aTop - GLfloat(getRectPx().height()) * 0.5f;
        }
        if (aTop - aBottom >= 1.0f) {
            const GLfloat aCurW = GLfloat(myRoot->scale(2));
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
    }

    aCtx.core20fwd->glDisable(GL_BLEND);

    StGLWidget::stglDraw(theView);
}
