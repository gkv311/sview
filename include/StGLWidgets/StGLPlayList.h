/**
 * StGLWidgets, small C++ toolkit for writing GUI using OpenGL.
 * Copyright © 2013-2015 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __StGLPlayList_h_
#define __StGLPlayList_h_

#include <StGLWidgets/StGLMenu.h>

#include <StGL/StPlayList.h>

/**
 * PlayList widget.
 */
class StGLPlayList : public StGLWidget {

        public:

    /**
     * Main constructor.
     */
    ST_CPPEXPORT StGLPlayList(StGLWidget* theParent,
                              const std::shared_ptr<StPlayList>& theList);

    ST_CPPEXPORT virtual ~StGLPlayList();
    ST_CPPEXPORT virtual bool stglInit() ST_ATTR_OVERRIDE;
    ST_CPPEXPORT virtual void stglDraw(unsigned int theView) ST_ATTR_OVERRIDE;
    ST_CPPEXPORT virtual void stglUpdate(const StPointD_t& theCursorZo,
                                         bool theIsPreciseInput) ST_ATTR_OVERRIDE;
    ST_CPPEXPORT virtual void stglResize() ST_ATTR_OVERRIDE;
    ST_CPPEXPORT virtual bool doScroll(const StScrollEvent& theEvent) ST_ATTR_OVERRIDE;

    /**
     * Return margins for auto-fit functionality.
     */
    ST_LOCAL const StMarginsI& getFitMarginY() const {
        return myFitMargins;
    }

    /**
     * Return margins for auto-fit functionality.
     */
    ST_LOCAL StMarginsI& changeFitMargins() {
        return myFitMargins;
    }

    /**
     * Enable or disable automatic scrolling of the list to keep the activated (current) item visible.
     */
    ST_LOCAL void setFollowActive(const bool theToEnable) { myToFollowActive = theToEnable; }

        public:  //! @name Signals

    struct {
        /**
         * Emit new item signal.
         */
        StSignal<void (void )> onOpenItem;
    } signals;

        private: //! @name callback slots

    ST_LOCAL void updateList();
    ST_LOCAL void doResetList();
    ST_LOCAL void doChangeItem(const size_t );
    ST_LOCAL void doPositionChange(const size_t );
    ST_LOCAL void doItemClick(const size_t );
    ST_LOCAL void doMouseClick  (const int theBtnId);
    ST_LOCAL void doMouseUnclick(const int theBtnId);
    ST_LOCAL void resizeWidth();
    ST_LOCAL void scrollToActive();

        protected:

    ST_LOCAL StGLMenuItem* addItem();
    ST_LOCAL void stglDrawScrollBar(unsigned int theView);
    ST_LOCAL bool stglInitMenu();

        private:

    StGLMenu*            myMenu = nullptr; //!< menu with items
    StMarginsI           myFitMargins;     //!< margin for auto-fit

    StGLVertexBuffer     myBarVertBuf;   //!< vertices buffer
    StGLVec4             myBarColor;     //!< color of scroll bar

    std::shared_ptr<StPlayList> myList;  //!< handle to playlist

    size_t               myFromId = 0;             //!< id in playlist of first item displayed on screen
    int                  myItemsNb = 0;            //!< number of items displayed on screen
    volatile bool        myToResetList = false;    //!< playlist has been reseted
    volatile bool        myToUpdateList = false;   //!< playlist has been changed
    volatile bool        myIsScrollActive = false; //!< activated item should be scrolled into view
    bool                 myToFollowActive = true;  //!< flag to scroll the list to the activated item

    bool       myIsLeftClick = false; //!< flag to perform dragging - some item has been clicked (but not yet unclicked)
    StPointD_t myClickPntZo;          //!< remembered mouse click position
    StTimer    myDragTimer;           //!< timer between dragging animation
    int64_t    myDragDone = 0;        //!< the number of dragged items (sign means direction)
    double     myFlingAccel = 0.0;    //!< (positive) fling acceleration
    StPointD_t myFlingPntZo;          //!< remembered mouse unclick position
    StTimer    myFlingTimer;          //!< timer for dragging inertia
    double     myFlingYSpeed = 0.0;   //!< the dragging velocity for inertial scrolling

};

#endif // __StGLPlayList_h_
