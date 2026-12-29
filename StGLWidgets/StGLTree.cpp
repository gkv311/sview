/**
 * StGLWidgets, small C++ toolkit for writing GUI using OpenGL.
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#include <StGLWidgets/StGLTree.h>

#include <StGLWidgets/StGLRowItem.h>
#include <StGLWidgets/StGLMenuProgram.h>
#include <StGLWidgets/StGLRootWidget.h>

#include <StCore/StEvent.h>
#include <StGL/StGLContext.h>
#include <StGLCore/StGLCore20.h>

StGLTree::StGLTree(StGLWidget* theParent,
                   const std::shared_ptr<StGLTreeModel>& theModel)
: StGLWidget(theParent, -theParent->getRoot()->scale(32), 0),
  myBarColor(getRoot()->getColorForElement(StGLRootWidget::Color_ScrollBar)),
  myModel(theModel),
  myFlingAccel((double )myRoot->scale(200)) {
    myIndentWidth = myRoot->scale(16);
    myMenu = new StGLMenu(this, 0, 0, StGLMenu::MENU_VERTICAL_COMPACT, false, true);

    myMenu->setItemWidth(myRoot->scale(250));
    myMenu->setColor(StGLVec4(0.2f, 0.2f, 0.2f, 0.5f));

    StGLWidget::signals.onMouseUnclick = stSlot(this, &StGLTree::doMouseUnclick);
    myModel->signals.onTreeChange += stSlot(this, &StGLTree::doModelChange);

    changeRectPx().right()  = getRectPx().left() + myMenu->getRectPx().width();
    changeRectPx().bottom() = getRectPx().top()  + myMenu->getRectPx().height();

    // fill the list on the first drawn frame
    myToResetRows = true;
}

StGLTree::~StGLTree() {
    myBarVertBuf.release(getContext());
    myExpanderVertBuf.release(getContext());
    myModel->signals.onTreeChange -= stSlot(this, &StGLTree::doModelChange);
}

StGLRowItem* StGLTree::addItem() {
    StGLRowItem* aNewItem = new StGLRowItem(myMenu);
    return aNewItem;
}

void StGLTree::doModelChange() {
    myToResetRows = true;
}

void StGLTree::setExpanded(const std::vector<size_t>& thePath,
                           const bool                 theToExpand) {
    if(theToExpand) {
        myExpandedMap[thePath] = true;
    } else {
        std::map<std::vector<size_t>, bool>::iterator aFound = myExpandedMap.find(thePath);
        if(aFound != myExpandedMap.end()) {
            aFound->second = false;
        }
    }
    rebuildRows();
}

void StGLTree::rebuildRows() {
    myRows.clear();
    const std::vector<size_t> aRootPath;
    walkRows(aRootPath, 0);
    if(myFromId >= myRows.size()) {
        myFromId = myRows.isEmpty() ? 0 : myRows.size() - 1;
    }
    myToUpdateList = true;
}

void StGLTree::walkRows(const std::vector<size_t>& thePath,
                        const int theDepth) {
    const size_t aNbChildren = myModel->getNbChildren(thePath);
    std::vector<size_t> aChildPath = thePath;
    aChildPath.push_back(0);
    for(size_t aChildId = 0; aChildId < aNbChildren; ++aChildId) {
        aChildPath.back() = aChildId;
        StTreeRow aRow;
        aRow.path = aChildPath;
        aRow.depth = theDepth;
        aRow.hasChildren = myModel->hasChildNodes(aChildPath);
        std::map<std::vector<size_t>, bool>::const_iterator aFound = myExpandedMap.find(aChildPath);
        aRow.isExpanded = aFound != myExpandedMap.end() && aFound->second;
        myRows.add(aRow);
        if(aRow.isExpanded) {
            walkRows(aChildPath, theDepth + 1);
        }
    }
}

void StGLTree::updateList() {
    const size_t anUpperLimit = myRows.size();
    int anIter = 0;
    for(StGLWidget* aChild = myMenu->getChildren()->getStart();
        aChild != NULL && anIter < myItemsNb; ++anIter, aChild = aChild->getNext()) {
        StGLRowItem* anItem = dynamic_cast<StGLRowItem*>(aChild);
        anItem->setClicked(ST_MOUSE_LEFT, false);
        const size_t aRowId = myFromId + size_t(anIter);
        if(aRowId < anUpperLimit) {
            const StTreeRow& aRow = myRows.getValue(aRowId);
            anItem->setText(myModel->getNodeLabel(aRow.path));
            anItem->changeMargins().left  = myRoot->scale(16) + aRow.depth * myIndentWidth;
            anItem->changeMargins().right = myRoot->scale(16);
            anItem->setOpacity(1.0f, false);
            anItem->setUserData(size_t(anIter));
            anItem->changeRectPx().right() = anItem->getRectPx().left() + myMenu->getItemWidth();
        } else {
            anItem->setText("");
            anItem->setOpacity(0.0f, false);
        }
    }
    stglInitMenu();
}

void StGLTree::doItemClick(const size_t theItem) {
    if(myDragDone != 0) {
        // dragging gesture has been performed - not a click
        return;
    }
    const size_t aRowId = myFromId + theItem;
    if(aRowId >= myRows.size()) {
        return;
    }

    const StTreeRow aRow = myRows.getValue(aRowId);
    if(aRow.hasChildren) {
        StGLWidget* aChild = myMenu->getChildren()->getStart();
        for(size_t anIter = 0; aChild != NULL && anIter < theItem; ++anIter, aChild = aChild->getNext());
        if(aChild != NULL) {
            const StRectI_t aRowRectPx = aChild->getRectPxAbsolute();
            const StRectI_t anExpRect  = getRowExpanderRect(aRowRectPx, aRow.depth);
            const StRectI_t& aRootRect = myRoot->getRectPx();
            const int aCurX = int(myRoot->getCursorZo().x() * double(aRootRect.width()))  + aRootRect.left();
            const int aCurY = int(myRoot->getCursorZo().y() * double(aRootRect.height())) + aRootRect.top();
            if(aCurX >= anExpRect.left() && aCurX < anExpRect.right()
            && aCurY >= anExpRect.top()  && aCurY < anExpRect.bottom()) {
                // toggle expansion state of the row
                myExpandedMap[aRow.path] = !aRow.isExpanded;
                rebuildRows();
                return;
            }
        }
    }
    signals.onRowClick(aRow.path);
}

StRectI_t StGLTree::getRowExpanderRect(const StRectI_t& theRowRectPx,
                                       const int theDepth) const {
    const int anExpLeft = theRowRectPx.left() + myRoot->scale(2) + theDepth * myIndentWidth;
    const int anExpSize = myRoot->scale(10);
    const int aHeight   = theRowRectPx.height();
    StRectI_t aRect;
    aRect.left()   = anExpLeft;
    aRect.right()  = anExpLeft + anExpSize;
    aRect.top()    = theRowRectPx.top() + aHeight / 2 - anExpSize / 2;
    aRect.bottom() = aRect.top() + anExpSize;
    return aRect;
}

void StGLTree::doMouseClick(const int theBtnId) {
    const bool toAbort = myFlingTimer.isOn();
    myDragTimer .stop();
    myFlingTimer.stop();
    myClickPntZo = myRoot->getCursorZo();
    myFlingPntZo = myRoot->getCursorZo();
    myDragDone   = 0;
    if(theBtnId != ST_MOUSE_LEFT) {
        myIsLeftClick = false;
        return;
    }

    myIsLeftClick = true;
    for(StGLWidget* aChild = myMenu->getChildren()->getStart(); aChild != NULL; aChild = aChild->getNext()) {
        StGLRowItem* anItem = dynamic_cast<StGLRowItem*>(aChild);
        if(anItem != NULL
        && anItem->isPointIn(myClickPntZo)) {
            // stick to the center
            const StRectI_t aRect = anItem->getRectPxAbsolute();
            myClickPntZo.y() = double(aRect.top() + aRect.height() / 2 - myRoot->getRectPx().top()) / double(myRoot->getRectPx().height());
            if(toAbort) {
                anItem->setClicked(theBtnId, false);
            }
            break;
        }
    }
}

void StGLTree::doMouseUnclick(const int theBtnId) {
    if(theBtnId == ST_MOUSE_LEFT) {
        myIsLeftClick = false;
    }
}

bool StGLTree::doScroll(const StScrollEvent& theEvent) {
    if(theEvent.StepsY >= 1) {
        if(myFromId == 0) {
            return true;
        }
        --myFromId;
        updateList();
    } else if(theEvent.StepsY <= -1) {
        if(myFromId + myItemsNb >= myRows.size()) {
            return true;
        }
        ++myFromId;
        updateList();
    }
    return true;
}

void StGLTree::stglResize() {
    const int aNewHeight = myParent->getRectPx().height() - myFitMargins.top - myFitMargins.bottom - myMargins.top - myMargins.bottom;
    const int anItemsOld = myItemsNb;
    myItemsNb = stMax(aNewHeight / myMenu->getItemHeight(), 0);

    const size_t anUpperLimit = myRows.size();
    for(int anIter = anItemsOld; anIter > myItemsNb; --anIter) {
        StGLWidget* aChild = myMenu->getChildren()->getLast();
        if(aChild != NULL) {
            delete aChild;
        }
    }

    for(int anIter = anItemsOld; anIter < myItemsNb; ++anIter) {
        StGLRowItem* anItem = addItem();
        anItem->setUserData(size_t(anIter));
        anItem->signals.onItemClick = stSlot(this, &StGLTree::doItemClick);
        anItem->StGLWidget::signals.onMouseClick   += stSlot(this, &StGLTree::doMouseClick);
        anItem->StGLWidget::signals.onMouseUnclick += stSlot(this, &StGLTree::doMouseUnclick);

        anItem->setHilightColor(StGLVec4(0.5f, 0.5f, 0.5f, 1.0f));
        anItem->setTextColor(StGLVec4(0.8f, 0.8f, 0.8f, 1.0f));
        anItem->setText("");
        anItem->setOpacity(0.0f, false);
        if(size_t(anIter) < anUpperLimit) {
            const StTreeRow& aRow = myRows.getValue(size_t(anIter));
            anItem->setText(myModel->getNodeLabel(aRow.path));
            anItem->changeMargins().left = myRoot->scale(16) + aRow.depth * myIndentWidth;
            anItem->setOpacity(1.0f, false);
        }
    }

    if(myItemsNb != anItemsOld) {
        stglInitMenu();
    }

    int anItemWidth = myRoot->getRectPx().width() / 4;
    anItemWidth = stMin(anItemWidth, myRoot->scale(400));
    anItemWidth = stMax(anItemWidth, myRoot->scale(250));
    myMenu->setItemWidth(anItemWidth);
    resizeWidth();

    StGLWidget::stglResize();
}

void StGLTree::resizeWidth() {
    changeRectPx().top()    = myFitMargins.top;
    changeRectPx().bottom() = myParent->getRectPx().height() - myFitMargins.bottom;
    for(StGLWidget* aChild = myMenu->getChildren()->getStart(); aChild != NULL; aChild = aChild->getNext()) {
        StGLRowItem* anItem = dynamic_cast<StGLRowItem*>(aChild);
        if(anItem != NULL) {
            anItem->setTextWidth(-1);
            anItem->changeRectPx().right() = anItem->getRectPx().left() + myMenu->getItemWidth();
        }
    }

    myMenu->changeRectPx().right()  = myMenu->getRectPx().left() + myMenu->getItemWidth();
    myMenu->changeRectPx().bottom() = getRectPx().height();
    changeRectPx().right() = getRectPx().left() + myMenu->getRectPx().width();
}

bool StGLTree::stglInitMenu() {
    changeRectPx().top()    = myFitMargins.top;
    changeRectPx().bottom() = myParent->getRectPx().height() - myFitMargins.bottom;
    const int aWidth = myMenu->getItemWidth();
    // menu init may fail when GL context / fonts are not ready yet (deferred drawing setup),
    // but the item width has to be restored in any case - otherwise
    // the text-based layout inside myMenu->stglInit() would poison it
    const bool isOk = myMenu->stglInit();
    myMenu->setItemWidth(aWidth);
    myMenu->changeRectPx().bottom() = getRectPx().height();
    changeRectPx().right()  = getRectPx().left() + myMenu->getRectPx().width();
    resizeWidth();
    return isOk;
}

bool StGLTree::stglInit() {
    // myMenu is the only child - it is initialized by stglInitMenu(),
    // an extra StGLMenu::stglInit() call here would re-layout items
    // by their text widths and override the item width
    return stglInitMenu();
}

void StGLTree::stglDrawScrollBar(unsigned int theView) {
    StGLContext& aCtx = getContext();
    StGLMenuProgram& aProgram = myRoot->getMenuProgram();
    if((size_t )myItemsNb > myRows.size()
    || !aProgram.isValid()) {
        return;
    }

    if(theView != ST_DRAW_RIGHT) {
        const size_t aSizeY     = stMax(size_t(myItemsNb) * size_t(myMenu->getItemHeight()), size_t(1));
        const size_t aContSizeY = myRows.size() * size_t(myMenu->getItemHeight());
        const double aScaleY      = double(aSizeY) / double(aContSizeY);
        const int    aScrollSizeY = stMax(int(aScaleY * double(aSizeY)), myRoot->scale(4));
        const double aPosY        = double(myFromId * size_t(myMenu->getItemHeight())) / double(aContSizeY - aSizeY);

        std::vector<StGLVec2> aVertices;
        aVertices.resize(4);
        StRectI_t aRectPx = getRectPxAbsolute();
        aRectPx.left()   =  aRectPx.right() - myRoot->scale(2);
        aRectPx.top()    += int(aPosY * double(aSizeY - aScrollSizeY));
        aRectPx.bottom() =  aRectPx.top() + aScrollSizeY;

        myRoot->getRectGl(aRectPx, aVertices);
        myBarVertBuf.init(aCtx, aVertices);
    }
    if(!myBarVertBuf.isValid()) {
        return;
    }

    aCtx.core20fwd->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    aCtx.core20fwd->glEnable(GL_BLEND);
    aProgram.use(aCtx, myRoot->getScreenDispX());
    myBarVertBuf.bindVertexAttrib  (aCtx, aProgram.getVVertexLoc());

    aProgram.setColor(aCtx, myBarColor, myOpacity);
    aCtx.core20fwd->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    myBarVertBuf.unBindVertexAttrib(aCtx, aProgram.getVVertexLoc());
    aProgram.unuse(aCtx);
    aCtx.core20fwd->glDisable(GL_BLEND);
}

void StGLTree::stglDrawExpanders(unsigned int theView) {
    StGLContext& aCtx = getContext();
    StGLMenuProgram& aProgram = myRoot->getMenuProgram();
    if(!aProgram.isValid()) {
        return;
    }

    if(theView != ST_DRAW_RIGHT) {
        std::vector<StGLVec2> aVertices;
        int anIter = 0;
        for(StGLWidget* aChild = myMenu->getChildren()->getStart();
            aChild != NULL && anIter < myItemsNb; ++anIter, aChild = aChild->getNext()) {
            const size_t aRowId = myFromId + size_t(anIter);
            if(aRowId >= myRows.size()) {
                break;
            }
            const StTreeRow& aRow = myRows.getValue(aRowId);
            if(!aRow.hasChildren) {
                continue;
            }
            const StRectI_t anExpRect = getRowExpanderRect(aChild->getRectPxAbsolute(), aRow.depth);
            const StRectD_t aRectGl = myRoot->getRectGl(anExpRect);
            if(aRow.isExpanded) {
                // bottom-pointing triangle (opened node)
                aVertices.push_back(StGLVec2(GLfloat(aRectGl.left()),  GLfloat(aRectGl.top())));
                aVertices.push_back(StGLVec2(GLfloat(aRectGl.right()), GLfloat(aRectGl.top())));
                aVertices.push_back(StGLVec2(GLfloat(aRectGl.left() + aRectGl.right()) * 0.5f, GLfloat(aRectGl.bottom())));
            } else {
                // right-pointing triangle (closed node)
                aVertices.push_back(StGLVec2(GLfloat(aRectGl.left()),  GLfloat(aRectGl.top())));
                aVertices.push_back(StGLVec2(GLfloat(aRectGl.left()),  GLfloat(aRectGl.bottom())));
                aVertices.push_back(StGLVec2(GLfloat(aRectGl.right()), GLfloat(aRectGl.bottom() + aRectGl.top()) * 0.5f));
            }
        }
        if(aVertices.empty()) {
            return;
        }
        myExpanderVertBuf.init(aCtx, aVertices);
    }
    if(!myExpanderVertBuf.isValid()) {
        return;
    }

    aCtx.core20fwd->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    aCtx.core20fwd->glEnable(GL_BLEND);
    aProgram.use(aCtx, myRoot->getScreenDispX());
    myExpanderVertBuf.bindVertexAttrib  (aCtx, aProgram.getVVertexLoc());

    aProgram.setColor(aCtx, StGLVec4(0.8f, 0.8f, 0.8f, 1.0f), myOpacity * 0.5f);
    aCtx.core20fwd->glDrawArrays(GL_TRIANGLES, 0, GLsizei(myExpanderVertBuf.getElemsCount()));

    myExpanderVertBuf.unBindVertexAttrib(aCtx, aProgram.getVVertexLoc());
    aProgram.unuse(aCtx);
    aCtx.core20fwd->glDisable(GL_BLEND);
}

void StGLTree::stglUpdate(const StPointD_t& theCursorZo,
                          bool theIsPreciseInput) {
    if(!isVisible()) {
        StGLWidget::stglUpdate(theCursorZo, theIsPreciseInput);
        return;
    }

    if(myIsLeftClick
    && !myRoot->isClicked(ST_MOUSE_LEFT)) {
        // handle global unclick to start inertial scrolling
        myIsLeftClick = false;
        myDragDone = 0;
        myDragTimer.stop();
        if(std::abs(myFlingYSpeed) > 0.0000001) {
            myFlingTimer.restart();
        }
    }

    if((myIsLeftClick || myFlingTimer.isOn())) {
        StPointD_t aDelta;
        if(myFlingTimer.isOn()) {
            double aTime   = myFlingTimer.getElapsedTime();
            double anA     = (myFlingYSpeed > 0.0 ? -1.0 : 1.0) * (myFlingAccel / double(myRoot->getRectPx().height()));
            double aDeltaY = myFlingYSpeed * aTime + anA * aTime * aTime;
            aDelta = myFlingPntZo - myClickPntZo;
            aDelta.y() += aDeltaY;
        } else {
            double aTime = myDragTimer.getElapsedTime();
            if(aTime > 0.0000001) {
                myFlingYSpeed = (myRoot->getCursorZo().y() - myFlingPntZo.y()) / aTime;
            }
            myFlingPntZo = myRoot->getCursorZo();
            myDragTimer.restart();
            aDelta = myFlingPntZo - myClickPntZo;
        }
        int64_t aPrevDone = myDragDone;
        for(;;) {
            double aDeltaY = aDelta.y() * myRoot->getRectPx().height() + double(myDragDone * myMenu->getItemHeight());
            if(aDeltaY > (double(myMenu->getItemHeight() / 2))) {
                if(myFlingTimer.isOn()
                && myFlingYSpeed < 0.0) {
                    myFlingTimer.stop();
                    break;
                } else if(myFromId == 0
                       || aPrevDone < myDragDone) {
                    break;
                }
                --myFromId;
                --myDragDone;
                myToUpdateList = true;
            } else if(aDeltaY < (double(-myMenu->getItemHeight() / 2))) {
                if(myFlingTimer.isOn()
                && myFlingYSpeed > 0.0) {
                    myFlingTimer.stop();
                    break;
                } else if(myFromId + myItemsNb >= myRows.size()
                       || aPrevDone > myDragDone) {
                    break;
                }
                ++myFromId;
                ++myDragDone;
                myToUpdateList = true;
            } else {
                break;
            }
        }
    }

    StGLWidget::stglUpdate(theCursorZo, theIsPreciseInput);
}

void StGLTree::stglDraw(unsigned int theView) {
    if(!isVisible()) {
        return;
    }

    if((myToUpdateList || myToResetRows)
    && theView != ST_DRAW_RIGHT) {
        if(myToResetRows) {
            myFromId = 0;
            rebuildRows();
        }
        myToUpdateList = false;
        myToResetRows  = false;
        updateList();
    }

    StGLContext& aCtx = getContext();
    StGLBoxPx aScissorRect;
    stglScissorRect2d(aScissorRect);
    aCtx.stglSetScissorRect(aScissorRect, true);

    StGLWidget::stglDraw(theView);
    stglDrawExpanders(theView);
    stglDrawScrollBar(theView);

    aCtx.stglResetScissorRect();
}
