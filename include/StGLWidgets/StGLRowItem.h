/**
 * StGLWidgets, small C++ toolkit for writing GUI using OpenGL.
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __StGLRowItem_h_
#define __StGLRowItem_h_

#include <StGLWidgets/StGLMenuItem.h>

/**
 * Plain row of list-alike widgets (tree, play list) - a menu item without
 * the text-hilighting quirks. Draws the highlight background on hover
 * or focus instead of flipping the text color, and keeps click handling
 * free of menu activation side effects.
 */
class StGLRowItem : public StGLPassiveMenuItem {

        public:

    ST_CPPEXPORT StGLRowItem(StGLMenu* theParent);

    ST_CPPEXPORT virtual void stglDraw(unsigned int theView) ST_ATTR_OVERRIDE;
    ST_CPPEXPORT virtual bool tryClick  (const StClickEvent& theEvent,
                                         bool&       theIsItemClicked) ST_ATTR_OVERRIDE;
    ST_CPPEXPORT virtual bool tryUnClick(const StClickEvent& theEvent,
                                         bool&       theIsItemUnclicked) ST_ATTR_OVERRIDE;

        private:

    ST_LOCAL void stglDrawArea(const StGLVec4& theColor);

};

#endif // __StGLRowItem_h_
