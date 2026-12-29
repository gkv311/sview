/**
 * StGLWidgets, small C++ toolkit for writing GUI using OpenGL.
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __StGLTree_h_
#define __StGLTree_h_

#include <StGLWidgets/StGLMenu.h>

#include <StGLWidgets/StGLRowItem.h>

#include <StGLWidgets/StGLTreeModel.h>

#include <map>

/**
 * Tree widget displaying an abstract data model (StGLTreeModel)
 * following concepts of StGLPlayList: fixed pool of item widgets,
 * scrolling within the visible window of rows, deferred updates.
 * Supports collapsible items, and renders only the visible range
 * of rows (labels are queried only for the visible window).
 */
class StGLTree : public StGLWidget {

        public:

    /**
     * Main constructor.
     */
    ST_CPPEXPORT StGLTree(StGLWidget* theParent,
                          const std::shared_ptr<StGLTreeModel>& theModel);

    ST_CPPEXPORT virtual ~StGLTree();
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
     * @return indentation width per nesting level (scaled pixels).
     */
    ST_LOCAL int getIndentWidth() const {
        return myIndentWidth;
    }

    /**
     * Setup indentation width per nesting level.
     */
    ST_LOCAL void setIndentWidth(const int theWidth) {
        myIndentWidth = theWidth;
    }

    /**
     * @return height of the single row (scaled pixels).
     */
    ST_LOCAL int getItemHeight() const {
        return myMenu->getItemHeight();
    }

    /**
     * Programmatically expand / collapse the node defined by path.
     */
    ST_CPPEXPORT void setExpanded(const std::vector<size_t>& thePath,
                                  const bool                 theToExpand);

        public:  //! @name Signals

    struct {
        /**
         * Emit click on the row (expander area excluded).
         * @param theRowPath path of the clicked row from the root node.
         */
        StSignal<void (const std::vector<size_t>& )> onRowClick;
    } signals;

        private:

    /**
     * Single row of the flat (visible) representation of the tree.
     */
    struct StTreeRow {
        std::vector<size_t> path;             //!< node path from the root node
        int                 depth = 0;        //!< nesting level (root children = 0)
        bool                hasChildren = false; //!< to show expander
        bool                isExpanded = false;  //!< current expansion state

        bool operator==(const StTreeRow& theOther) const {
            return path == theOther.path;
        }
    };

        private: //! @name callback slots

    ST_LOCAL void doModelChange();
    ST_LOCAL void doItemClick(const size_t theRowId);
    ST_LOCAL void doMouseClick  (const int theBtnId);
    ST_LOCAL void doMouseUnclick(const int theBtnId);

        protected:

    ST_LOCAL StGLRowItem* addItem();
    ST_LOCAL bool stglInitMenu();
    ST_LOCAL void resizeWidth();
    ST_LOCAL void rebuildRows();
    ST_LOCAL void walkRows(const std::vector<size_t>& thePath,
                           const int theDepth);
    ST_LOCAL void updateList();
    ST_LOCAL StRectI_t getRowExpanderRect(const StRectI_t& theRowRectPx,
                                          const int       theDepth) const;
    ST_LOCAL void stglDrawScrollBar(unsigned int theView);
    ST_LOCAL void stglDrawExpanders(unsigned int theView);

        private:

    StGLMenu*            myMenu = nullptr;     //!< menu with items
    StMarginsI           myFitMargins = StMarginsI(); //!< margin for auto-fit
    int                  myIndentWidth = 0;    //!< indentation per nesting level

    StGLVertexBuffer     myBarVertBuf;         //!< scroll bar vertices buffer
    StGLVec4             myBarColor;           //!< color of scroll bar
    StGLVertexBuffer     myExpanderVertBuf;    //!< expander triangles vertices buffer

    std::shared_ptr<StGLTreeModel> myModel;    //!< handle to data model

    StArrayList<StTreeRow> myRows;             //!< flat visible rows of the tree
    std::map<std::vector<size_t>, bool> myExpandedMap; //!< expansion state of visited nodes

    size_t               myFromId = 0;             //!< id of first row displayed on screen
    int                  myItemsNb = 0;            //!< number of rows displayed on screen
    volatile bool        myToResetRows = false;    //!< rows list should be rebuilt
    volatile bool        myToUpdateList = false;   //!< visible items should be updated

    bool       myIsLeftClick = false; //!< flag to perform dragging - some item has been clicked (but not yet unclicked)
    StPointD_t myClickPntZo;          //!< remembered mouse click position
    StTimer    myDragTimer;           //!< timer between dragging animation
    int64_t    myDragDone = 0;        //!< the number of dragged items (sign means direction)
    double     myFlingAccel = 0.0;    //!< (positive) fling acceleration
    StPointD_t myFlingPntZo;          //!< remembered mouse unclick position
    StTimer    myFlingTimer;          //!< timer for dragging inertia
    double     myFlingYSpeed = 0.0;   //!< the dragging velocity for inertial scrolling

};

#endif // __StGLTree_h_
