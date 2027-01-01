/**
 * This source is a part of sView program.
 *
 * Copyright © Kirill Gavrilov, 2016-2026
 */

#ifndef __StCADWindow_h_
#define __StCADWindow_h_

#include <Aspect_NeutralWindow.hxx>

#include <stTypes.h>

/**
 * Window wrapper.
 */
class StCADWindow : public Aspect_NeutralWindow {

        public:

    /**
     * Empty constructor.
     */
    ST_LOCAL StCADWindow() {
        SetVirtual(true);
    }

    //! Return device pixel ratio (logical to backing store scale factor).
    virtual double DevicePixelRatio() const override { return myPixelRatio; }

    //! Set device pixel ratio.
    void SetDevicePixelRatio(double theRatio) { myPixelRatio = theRatio; }

        private:

    double myPixelRatio = 1.0;

        public:

    DEFINE_STANDARD_RTTI_INLINE(StCADWindow, Aspect_NeutralWindow)

};

#endif // __StCADWindow_h_
