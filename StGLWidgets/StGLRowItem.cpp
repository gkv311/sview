/**
 * StGLWidgets, small C++ toolkit for writing GUI using OpenGL.
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#include <StGLWidgets/StGLRowItem.h>

#include <StGLWidgets/StGLMenuProgram.h>
#include <StGLWidgets/StGLRootWidget.h>

#include <StCore/StEvent.h>
#include <StGL/StGLContext.h>
#include <StGLCore/StGLCore20.h>

StGLRowItem::StGLRowItem(StGLMenu* theParent)
: StGLPassiveMenuItem(theParent) {
    //
}

void StGLRowItem::stglDraw(unsigned int theView) {
    if(!myIsInitialized || !isVisible()) {
        return;
    }
    if(myIsResized) {
        stglResize();
    }
    if(isPointIn(getRoot()->getCursorZo()) || myHasFocus) {
        stglDrawArea(myBackColor[StGLMenuItem::HIGHLIGHT]);
    }
    StGLTextArea::stglDraw(theView);
}

void StGLRowItem::stglDrawArea(const StGLVec4& theColor) {
    StGLContext& aCtx = getContext();
    aCtx.core20fwd->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    aCtx.core20fwd->glEnable(GL_BLEND);

    StGLMenuProgram& aProgram = myRoot->getMenuProgram();
    aProgram.use(aCtx, theColor, myOpacity, getRoot()->getScreenDispX());
    myBackVertexBuf.bindVertexAttrib(aCtx, aProgram.getVVertexLoc());
    aCtx.core20fwd->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    myBackVertexBuf.unBindVertexAttrib(aCtx, aProgram.getVVertexLoc());

    aProgram.unuse(aCtx);
    aCtx.core20fwd->glDisable(GL_BLEND);
}

bool StGLRowItem::tryClick(const StClickEvent& theEvent,
                           bool&               theIsItemClicked) {
    return StGLWidget::tryClick(theEvent, theIsItemClicked);
}

bool StGLRowItem::tryUnClick(const StClickEvent& theEvent,
                             bool&               theIsItemUnclicked) {
    return StGLWidget::tryUnClick(theEvent, theIsItemUnclicked);
}
