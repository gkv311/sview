/**
 * StGLWidgets, small C++ toolkit for writing GUI using OpenGL.
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __StGLTreeModel_h_
#define __StGLTreeModel_h_

#include <StStrings/StString.h>
#include <StSlots/StSignal.h>

#include <vector>

/**
 * Abstract data model for StGLTree widget - a lazy tree of nodes
 * addressed by the path of child indices from the root node
 * (empty path addresses the invisible root node).
 *
 * The model is read and queried on the GUI thread only - during
 * deferred widget updates. The widget caches structural queries,
 * and asks labels only for the rows within the visible window.
 * Expansion state is a view concern (kept by the widget),
 * so the model is expected to be stateless.
 */
class StGLTreeModel {

        public:

    virtual ~StGLTreeModel() {}

    /**
     * @return number of child nodes of the node defined by path.
     */
    virtual size_t getNbChildren(const std::vector<size_t>& thePath) = 0;

    /**
     * @return display label of the node defined by path.
     */
    virtual StString getNodeLabel(const std::vector<size_t>& thePath) = 0;

    /**
     * @return true if the node has child nodes (expander is shown).
     */
    virtual bool hasChildNodes(const std::vector<size_t>& thePath) = 0;

        public:  //! @name Signals

    struct {
        /**
         * Emit callback Slot when the model content has been changed.
         */
        StSignal<void (void )> onTreeChange;
    } signals;

};

#endif // __StGLTreeModel_h_
