/**
 * StCore, window system independent C++ toolkit for writing OpenGL applications.
 * Copyright © 2024-2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#if defined(__linux__) && defined(ST_HAVE_WAYLAND)

#include "StWindowImpl.h"

#include <StStrings/StLogger.h>
#include <StFT/StFTFont.h>
#include <StFT/StFTFontRegistry.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdlib.h>
#include <string>
#include <vector>

#include <sys/mman.h>

// generated from xdg-shell.xml by wayland-scanner 1.22.0
#include "xdg-shell-client-protocol.pxx"

// colors of decoration elements (ARGB8888, premultiplied)
static constexpr uint32_t THE_WL_CSD_COLOR_BG              = 0xFF3D4248; //!< title bar and resize borders
static constexpr uint32_t THE_WL_CSD_COLOR_BTN_HOVER       = 0xFF4D545B; //!< minimize/maximize button background on hover
static constexpr uint32_t THE_WL_CSD_COLOR_BTN_CLOSE_HOVER = 0xFFDA4453; //!< close button background on hover
static constexpr uint32_t THE_WL_CSD_COLOR_MARK            = 0xFFFCFCFC; //!< window buttons marks and title text
static constexpr uint32_t THE_WL_CSD_COLOR_MARK_INACTIVE   = 0xFF8C959D; //!< marks and title text of the unfocused window

/**
 * Fill the rectangle with solid color within the ARGB8888 buffer.
 */
static void stWlFillRect(uint8_t*  thePix,
                         const int theStridePx,
                         const int theW, const int theH,
                         const int theX, const int theY,
                         const int theRectW, const int theRectH,
                         const uint32_t theColor) {
    const int aX0 = std::max(theX, 0);
    const int aY0 = std::max(theY, 0);
    const int aX1 = std::min(theX + theRectW, theW);
    const int aY1 = std::min(theY + theRectH, theH);
    for (int aRow = aY0; aRow < aY1; ++aRow) {
        uint32_t* aLine = (uint32_t* )(thePix + (size_t )aRow * theStridePx * 4);
        for (int aCol = aX0; aCol < aX1; ++aCol) {
            aLine[aCol] = theColor;
        }
    }
}

/**
 * Blend the 8-bit anti-aliasing coverage over the opaque background color.
 */
inline static void stWlBlendCov(uint32_t&      theDst,
                                const uint32_t theColor,
                                const uint32_t theCov) {
    const uint32_t aInv = 255 - theCov;
    const uint32_t aB = ((theColor         & 0xFF) * theCov + (theDst         & 0xFF) * aInv) / 255;
    const uint32_t aG = (((theColor >> 8)  & 0xFF) * theCov + ((theDst >> 8)  & 0xFF) * aInv) / 255;
    const uint32_t aR = (((theColor >> 16) & 0xFF) * theCov + ((theDst >> 16) & 0xFF) * aInv) / 255;
    theDst = 0xFF000000u | (aR << 16) | (aG << 8) | aB;
}

typedef std::vector<StPointD_t> StWlContour;

/**
 * Compute the signed area of the closed contour (shoelace formula).
 */
static double stWlContourArea(const StWlContour& theContour) {
    double anArea = 0.0;
    for (size_t aPtIter = 0; aPtIter < theContour.size(); ++aPtIter) {
        const StPointD_t& aPtCurr = theContour[aPtIter];
        const StPointD_t& aPtNext = theContour[(aPtIter + 1) % theContour.size()];
        anArea += aPtCurr.x() * aPtNext.y() - aPtNext.x() * aPtCurr.y();
    }
    return anArea * 0.5;
}

/**
 * Orient the contour with the uniform winding direction, so that overlapping
 * contours fill their union under the non-zero winding fill rule used
 * by the FreeType rasterizer; reverse an oriented contour to make a hole.
 */
static void stWlContourOrient(StWlContour& theContour) {
    if (stWlContourArea(theContour) < 0.0) {
        std::reverse(theContour.begin(), theContour.end());
    }
}

/**
 * Build the quad contour of the bar - a rectangle rotated so that its axis
 * points along (theCos,theSin) direction, centered at (theCx,theCy).
 */
static StWlContour stWlBarContour(const double theCx, const double theCy,
                                  const double theHalfL, const double theHalfW,
                                  const double theCos, const double theSin) {
    const double aPts[4][2] = {
        { theHalfL,  theHalfW},
        { theHalfL, -theHalfW},
        {-theHalfL, -theHalfW},
        {-theHalfL,  theHalfW},
    };
    StWlContour aContour;
    for (size_t aPtIter = 0; aPtIter < 4; ++aPtIter) {
        const double aU = aPts[aPtIter][0];
        const double aV = aPts[aPtIter][1];
        aContour.push_back(StPointD_t(theCx + aU * theCos - aV * theSin,
                                      theCy + aU * theSin + aV * theCos));
    }
    return aContour;
}

/**
 * Build the contour of the chevron mark with the vertex flat-cut at (theCx,theCy).
 */
static StWlContour stWlChevronContour(const double theCx, const double theCy,
                                      const double theScale, const bool theToPointDown) {
    const double aBarW = 1.0 * theScale;       // bar half-thickness
    const double aBarL = 9.8995 * theScale;    // arm length along its axis
    const double aQ    = 0.70710678;           // 1 / sqrt(2)
    const double aXIn  = (aBarL - aBarW) * aQ; // tip corners offsets
    const double aXOut = (aBarL + aBarW) * aQ;
    const double aFlat = aBarW * 1.41421356;   // half-width of the vertex flat cut == notch depth
    const double aDir  = theToPointDown ? 1.0 : -1.0;
    StWlContour aContour;
    aContour.push_back(StPointD_t(theCx + aFlat, theCy));                // flat cut at the vertex, right corner
    aContour.push_back(StPointD_t(theCx + aXOut, theCy - aDir * aXIn));  // right arm outer tip corner
    aContour.push_back(StPointD_t(theCx + aXIn,  theCy - aDir * aXOut)); // right arm inner tip corner
    aContour.push_back(StPointD_t(theCx,         theCy - aDir * aFlat)); // notch between the arms
    aContour.push_back(StPointD_t(theCx - aXIn,  theCy - aDir * aXOut)); // left arm inner tip corner
    aContour.push_back(StPointD_t(theCx - aXOut, theCy - aDir * aXIn));  // left arm outer tip corner
    aContour.push_back(StPointD_t(theCx - aFlat, theCy));                // flat cut at the vertex, left corner
    return aContour;
}

/**
 * Blend the rendered coverage into the ARGB8888 buffer.
 */
static void stWlBlendCoverage(uint8_t*  thePix,
                              const int theStridePx,
                              const int theW, const int theH,
                              const StRect<int>& theRect,
                              const std::vector<uint8_t>& theCoverage,
                              const uint32_t theColor) {
    for (int aRow = 0; aRow < theRect.height(); ++aRow) {
        const int aDstY = theRect.top() + aRow;
        if (aDstY < 0 || aDstY >= theH) {
            continue;
        }
        const uint8_t* aSrc = &theCoverage[size_t(aRow) * size_t(theRect.width())];
        uint32_t* aLine = (uint32_t* )(thePix + (size_t )aDstY * theStridePx * 4);
        for (int aCol = 0; aCol < theRect.width(); ++aCol) {
            const int aDstX = theRect.left() + aCol;
            if (aDstX < 0 || aDstX >= theW) {
                continue;
            }
            const uint32_t aCov = aSrc[aCol];
            if (aCov == 0) {
                continue;
            }
            stWlBlendCov(aLine[aDstX], theColor, aCov);
        }
    }
}

/**
 * Render the closed polygon contours by the FreeType rasterizer
 * and blend the resulting coverage into the ARGB8888 buffer.
 */
static void stWlDrawContours(uint8_t*  thePix,
                             const int theStridePx,
                             const int theW, const int theH,
                             const std::vector<StWlContour>& theContours,
                             const uint32_t theColor,
                             const std::shared_ptr<StFTLibrary>& theLib) {
    std::vector<uint8_t> aCoverage;
    StRect<int> aRect;
    if (!StFTFont::renderContours(theLib, theContours, aCoverage, aRect)) {
        return;
    }
    stWlBlendCoverage(thePix, theStridePx, theW, theH, aRect, aCoverage, theColor);
}

/**
 * Draw the close mark (X) into the ARGB8888 buffer.
 */
static void stWlDrawIconClose(uint8_t*  thePix,
                              const int theStridePx,
                              const int theW, const int theH,
                              const int theCx, const int theCy,
                              const int theHalf,
                              const uint32_t theColor,
                              const std::shared_ptr<StFTLibrary>& theLib) {
    if (theHalf < 1) {
        return;
    }
    const double aScale = double(theHalf) / 7.0; // one viewport unit in pixels
    std::vector<StWlContour> aContours;
    aContours.push_back(stWlBarContour(theCx, theCy, 8.9 * aScale, aScale, 0.70710678,  0.70710678));
    aContours.push_back(stWlBarContour(theCx, theCy, 8.9 * aScale, aScale, 0.70710678, -0.70710678));
    stWlContourOrient(aContours[0]);
    stWlContourOrient(aContours[1]);
    stWlDrawContours(thePix, theStridePx, theW, theH, aContours, theColor, theLib);
}

/**
 * Draw the chevron mark (minimize / maximize buttons) into the ARGB8888 buffer.
 */
static void stWlDrawIconChevron(uint8_t*  thePix,
                                const int theStridePx,
                                const int theW, const int theH,
                                const int theCx, const int theCy,
                                const int theHalf,
                                const bool theToPointDown,
                                const uint32_t theColor,
                                const std::shared_ptr<StFTLibrary>& theLib) {
    if (theHalf < 1) {
        return;
    }
    StWlContour aContour = stWlChevronContour(theCx, theCy, double(theHalf) / 7.0, theToPointDown);
    stWlContourOrient(aContour);
    std::vector<StWlContour> aContours;
    aContours.push_back(aContour);
    stWlDrawContours(thePix, theStridePx, theW, theH, aContours, theColor, theLib);
}

/**
 * Draw the diamond mark (restore button of the maximized window) into the ARGB8888 buffer.
 */
static void stWlDrawIconRestore(uint8_t*  thePix,
                                const int theStridePx,
                                const int theW,  const int theH,
                                const int theCx, const int theCy,
                                const int theHalf,
                                const uint32_t theColor,
                                const std::shared_ptr<StFTLibrary>& theLib) {
    if (theHalf < 1) {
        return;
    }
    const double aScale  = double(theHalf) / 7.0;
    const double aStroke = 1.0 * aScale;                           // stroke half-thickness
    const double aTipOut = double(theHalf) + 1.41421356 * aStroke; // outer tip distance from the center
    const double aTipIn  = double(theHalf) - 1.41421356 * aStroke; // inner tip distance from the center
    StWlContour anOuter = {
        StPointD_t(theCx, theCy - aTipOut),
        StPointD_t(theCx + aTipOut, theCy),
        StPointD_t(theCx, theCy + aTipOut),
        StPointD_t(theCx - aTipOut, theCy)
    };
    StWlContour anInner = {
        StPointD_t(theCx, theCy - aTipIn),
        StPointD_t(theCx + aTipIn, theCy),
        StPointD_t(theCx, theCy + aTipIn),
        StPointD_t(theCx - aTipIn, theCy),
    };
    stWlContourOrient(anOuter);
    stWlContourOrient(anInner);
    std::reverse(anInner.begin(), anInner.end()); // hole under the non-zero winding fill rule
    std::vector<StWlContour> aContours = {anOuter, anInner};
    stWlDrawContours(thePix, theStridePx, theW, theH, aContours, theColor, theLib);
}

/**
 * Blend the text glyphs into the ARGB8888 buffer
 * using the FreeType-rendered coverage bitmaps.
 */
static void stWlDrawText(uint8_t*  thePix,
                         const int theStridePx,
                         const int theW, const int theH,
                         StFTFont& theFont,
                         const StString& theText,
                         const int theX, const int theBaseY,
                         const uint32_t theColor) {
    StVec2<GLfloat> aPen((GLfloat )theX, 0.0f);
    for (StUtf8Iter anIter(theText.toCString()); *anIter != 0; ++anIter) {
        const stUtf32_t aChar     = *anIter;
        StUtf8Iter      aNextIter = anIter;
        const stUtf32_t aCharNext = *++aNextIter;
        if (!theFont.renderGlyph(aChar)) {
            // glyph has no bitmap (e.g. white space) - just advance the pen position
            aPen.x() += theFont.getAdvanceX(aChar, aCharNext);
            continue;
        }
        const StImagePlane& aGlyph = theFont.getGlyphImage();
        if (aGlyph.isNull()) {
            aPen.x() += theFont.getAdvanceX(aChar, aCharNext);
            continue;
        }
        StRect<float> aRect;
        theFont.getGlyphRect(aRect);
        const int aPixX = int(aPen.x()) + int(aRect.left());
        const int aPixY = theBaseY - int(aRect.top());
        for (size_t aRow = 0; aRow < aGlyph.getSizeY(); ++aRow) {
            const int aDstY = aPixY + int(aRow);
            if (aDstY < 0 || aDstY >= theH) {
                continue;
            }
            const uint8_t* aSrc = aGlyph.getData(aRow, 0);
            uint32_t* aLine = (uint32_t* )(thePix + (size_t )aDstY * theStridePx * 4);
            for (size_t aCol = 0; aCol < aGlyph.getSizeX(); ++aCol) {
                const int aDstX = aPixX + int(aCol);
                if (aDstX < 0 || aDstX >= theW) {
                    continue;
                }
                const uint32_t aCov = aSrc[aCol];
                if (aCov == 0) {
                    continue;
                }
                stWlBlendCov(aLine[aDstX], theColor, aCov);
            }
        }
        aPen.x() += theFont.getAdvanceX(aChar, aCharNext);
    }
}

/**
 * Compute the rendered text width (in pixels) basing on the font advances.
 */
static int stWlTextWidth(StFTFont&       theFont,
                         const StString& theText) {
    GLfloat aWidth = 0.0f;
    for (StUtf8Iter anIter(theText.toCString()); *anIter != 0; ++anIter) {
        const stUtf32_t aChar     = *anIter;
        StUtf8Iter      aNextIter = anIter;
        const stUtf32_t aCharNext = *++aNextIter;
        aWidth += theFont.getAdvanceX(aChar, aCharNext);
    }
    return int(aWidth);
}

void StWindowImpl::wlCsdDrawFrame(StWinHandles& theWin,
                                  int           theContentW,
                                  int           theContentH) {
    if (theWin.hWlSurface == nullptr || theWin.hXdgSurface == nullptr || theWin.stWlDisplay.isNull()) {
        return;
    }

    if (myWlCsd.FontLib.get() == nullptr) {
        myWlCsd.FontLib = std::make_shared<StFTLibrary>();
    }

    wl_shm* aShm = theWin.stWlDisplay->getWlShm();
    if (aShm == nullptr) {
        return;
    }

    const int32_t aScale  = std::max(theWin.wlBufScale, 1);
    const int32_t aTitleH = attribs.IsFullScreen ? 0 : THE_WL_CSD_TITLE_H;
    const int32_t aBorder = attribs.IsFullScreen ? 0 : THE_WL_CSD_BORDER;
    const int aFrmW    = (theContentW + 2 * (int )aBorder) * (int )aScale;
    const int aFrmH    = ((int )aTitleH + theContentH + (int )aBorder) * (int )aScale;
    const int aTitleHp = (int )aTitleH * (int )aScale;
    const int aStride  = aFrmW * 4;
    const int64_t aSizeL = int64_t(aStride) * (int64_t )aFrmH;
    if (aFrmW < 1 || aFrmH < 1 || aSizeL > int64_t(1024) * 1024 * 1024) {
        return; // unlikely huge or empty decoration buffer
    }
    const int aSize = int(aSizeL);

    if (theWin.hWlFrameBuf != nullptr && theWin.wlFrameSize != aSize) {
        theWin.hWlFrameBuf.reset();
    }
    if (theWin.hWlFrameBuf == nullptr) {
        theWin.hWlFramePool.reset();
        if (theWin.wlFrameMap != nullptr) {
            ::munmap(theWin.wlFrameMap, (size_t )theWin.wlFrameSize);
            theWin.wlFrameMap  = nullptr;
            theWin.wlFrameSize = 0;
        }
        void* aMap = nullptr;
        if (std::shared_ptr<wl_shm_pool> aPool = StWlDisplay::wlCreateShmPool(aShm, aSize, aMap)) {
            theWin.hWlFramePool = aPool;
            theWin.wlFrameMap   = (uint8_t* )aMap;
            theWin.wlFrameSize  = aSize;
            theWin.hWlFrameBuf.reset(wl_shm_pool_create_buffer(aPool.get(), 0, aFrmW, aFrmH, aStride, WL_SHM_FORMAT_ARGB8888),
                                     [](wl_buffer* theB) { theB != nullptr ? wl_buffer_destroy(theB) : (void)theB; });
        }
        if (theWin.hWlFrameBuf == nullptr) {
            return;
        }
    }

    uint8_t* aPix = theWin.wlFrameMap;
    const uint32_t aFgColor  = myWlCsd.IsActive ? THE_WL_CSD_COLOR_MARK : THE_WL_CSD_COLOR_MARK_INACTIVE;
    // decoration background: title bar + resize borders
    // (the content area is covered by the GL subsurface)
    stWlFillRect(aPix, aFrmW, aFrmW, aFrmH, 0, 0, aFrmW, aFrmH, THE_WL_CSD_COLOR_BG);
    if (aTitleHp > 0) {
        // three flat window buttons at the right edge: [minimize][maximize][close]
        // marks take about a third of the button square, like KDE Breeze decorations
        const int aBtnHalf = (aTitleHp * 5) / 28;
        for (int aBtn = 0; aBtn < 3; ++aBtn) {
            const StWlCsdZone aZone = (aBtn == 0) ? ST_WL_CSD_MIN
                                    : ((aBtn == 1) ? ST_WL_CSD_MAX : ST_WL_CSD_CLOSE);
            const int aBtnX0 = aFrmW - (3 - aBtn) * aTitleHp;
            if (myWlCsd.HoverBtn == aZone) {
                const uint32_t aBtnBg = (aZone == ST_WL_CSD_CLOSE)
                                      ? THE_WL_CSD_COLOR_BTN_CLOSE_HOVER
                                      : THE_WL_CSD_COLOR_BTN_HOVER;
                stWlFillRect(aPix, aFrmW, aFrmW, aFrmH, aBtnX0, 0, aTitleHp, aTitleHp, aBtnBg);
            }
            const uint32_t aMarkColor = (myWlCsd.HoverBtn == aZone) ? THE_WL_CSD_COLOR_MARK : aFgColor;
            if (aZone == ST_WL_CSD_CLOSE) {
                stWlDrawIconClose(aPix, aFrmW, aFrmW, aFrmH,
                                  aBtnX0 + aTitleHp / 2, aTitleHp / 2, aBtnHalf, aMarkColor, myWlCsd.FontLib);
            } else if (aZone == ST_WL_CSD_MAX && myWlCsd.IsMaximized) {
                // maximized window shows the restore (diamond) mark
                stWlDrawIconRestore(aPix, aFrmW, aFrmW, aFrmH,
                                    aBtnX0 + aTitleHp / 2, aTitleHp / 2, aBtnHalf, aMarkColor, myWlCsd.FontLib);
            } else {
                // vertically center the chevron between the button edges
                const int aCy = (aZone == ST_WL_CSD_MIN)
                              ? aTitleHp / 2 + aBtnHalf / 2
                              : aTitleHp / 2 - aBtnHalf / 2;
                stWlDrawIconChevron(aPix, aFrmW, aFrmW, aFrmH, aBtnX0 + aTitleHp / 2, aCy, aBtnHalf,
                                    aZone == ST_WL_CSD_MIN, aMarkColor, myWlCsd.FontLib);
            }
        }

        if (!myWindowTitle.isEmpty()) {
            if (myWlCsd.FontReg.get() == nullptr) {
                myWlCsd.FontReg = std::make_shared<StFTFontRegistry>(myWlCsd.FontLib);
                myWlCsd.FontReg->init(false);
            }
            if (myWlCsd.Font.get() == nullptr && myWlCsd.FontReg.get() != nullptr) {
                // TODO - handle fallback for non-Western scripts
                const StFTFontFamily& aFontFam = myWlCsd.FontReg->getTypeface(StFTFont::Typeface_SansSerif).Western;
                if (!aFontFam.FamilyName.isEmpty()) {
                    myWlCsd.Font = std::make_shared<StFTFont>(myWlCsd.FontLib);
                    if (!myWlCsd.Font->load(aFontFam.Regular, aFontFam.RegularFace, StFTFont::Style_Regular)) {
                        ST_DEBUG_LOG("WL CSD, fail to load font '" + aFontFam.Regular + "'");
                        myWlCsd.Font.reset();
                    }
                }
            }
            // init() assigns the loaded face into the active state -
            // isValid() becomes true only after it (load() leaves the face unset)
            if (myWlCsd.Font.get() != nullptr && myWlCsd.FontScale != aScale) {
                if (myWlCsd.Font->init((unsigned int )(9 * aScale), 96)) {
                    myWlCsd.FontScale = aScale;
                }
            }
            if (myWlCsd.Font.get() != nullptr && myWlCsd.Font->isValid()) {
                const int aBaseY = (aTitleHp + int(myWlCsd.Font->getAscender())) / 2;
                // center the title within the title bar avoiding the window buttons
                const int aTitleXMin = ((int )aBorder + THE_WL_CSD_TEXT_PAD) * (int )aScale;
                const int aTitleXMax = aFrmW - 3 * aTitleHp - THE_WL_CSD_TEXT_PAD * (int )aScale;
                int aTitleX = (aFrmW - stWlTextWidth(*myWlCsd.Font, myWindowTitle)) / 2;
                aTitleX = std::max(aTitleX, aTitleXMin);
                aTitleX = std::min(aTitleX, std::max(aTitleXMin, aTitleXMax));
                stWlDrawText(aPix, aFrmW, aFrmW, aFrmH, *myWlCsd.Font, myWindowTitle,
                             aTitleX, aBaseY, aFgColor);
            }
        }
    }

    wl_surface* aSurf = theWin.hWlSurface.get();
    wl_surface_attach(aSurf, theWin.hWlFrameBuf.get(), 0, 0);
    wl_surface_damage(aSurf, 0, 0, aFrmW / (int )aScale, aFrmH / (int )aScale);
    // the window geometry must cover the whole opaque and interactive frame
    // (title bar and resize borders are part of the window, unlike transparent shadows)
    xdg_surface_set_window_geometry(theWin.hXdgSurface.get(),
                                    0, 0,
                                    theContentW + 2 * (int )aBorder,
                                    (int )aTitleH + theContentH + (int )aBorder);
    if (theWin.hWlContentSub != nullptr) {
        wl_subsurface_set_position(theWin.hWlContentSub.get(), (int )aBorder, (int )aTitleH);
    }
    wl_surface_commit(aSurf);
    theWin.wlFrameFullscreen = attribs.IsFullScreen;
}

#endif // __linux__ && ST_HAVE_WAYLAND
