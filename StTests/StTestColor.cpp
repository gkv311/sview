/**
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * StTests program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * StTests program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public
 * License along with this program.
 * If not, see <http://www.gnu.org/licenses/>.
 */

#include "StTestColor.h"

#include <StCore/StWindow.h>

#include <StGL/StGLContext.h>
#include <StGL/StGLTexture.h>
#include <StGLCore/StGLCore20.h>
#include <StGLMesh/StGLQuads.h>
#include <StGLWidgets/StGLImageProgram.h>

#include <StImage/StColorSpace.h>
#include <StImage/StImagePlane.h>

#include <StStrings/stConsole.h>
#include <StTemplates/StHandle.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace {

    const GLsizei TEX_SIZE  = 16;            //!< pattern texture size in texels (StGLTexture minimum is 16)
    const double  TOLERANCE = 2.0 / 255.0;   //!< tolerated deviation per channel (dither + quantization)

    //! Description of a single conversion workflow to test.
    struct TestRun {
        const char* myTitle;
        StImage::ImgColorMatrix   myMatrix;
        StImage::ImgColorScale    myScale;
        StImage::ImgColorTransfer myTransfer;
        bool myHasAlpha; //!< extra alpha plane (YUVA workflow)
        bool myIsNv;     //!< semi-planar sampling (single chroma texture with packed UV)
    };

    //! True for the scales storing samples within 16-bit words.
    bool is16BitScale(StImage::ImgColorScale theScale) {
        return theScale == StImage::ImgScale_Mpeg9
            || theScale == StImage::ImgScale_Jpeg9
            || theScale == StImage::ImgScale_Mpeg10
            || theScale == StImage::ImgScale_Jpeg10;
    }

    //! Fill the plane with deterministic pattern covering range anchors and spread.
    void fillPattern(StImagePlane& thePlane,
                     const int     theCodeMin,
                     const int     theCodeMax,
                     const int     theCoef,
                     const int     theOffset) {
        const bool is16bit = thePlane.getSizePixelBytes() == 2;
        const int  aSpan   = theCodeMax - theCodeMin + 1;
        for(size_t j = 0; j < thePlane.getSizeY(); ++j) {
            for(size_t i = 0; i < thePlane.getSizeX(); ++i) {
                const size_t k = j * thePlane.getSizeX() + i;
                int aCode;
                switch(k) {
                    case 0: aCode = theCodeMin;                     break; //!< black / minimal chroma
                    case 1: aCode = theCodeMax;                     break; //!< white / maximal chroma
                    case 2: aCode = (theCodeMin + theCodeMax) / 2;  break; //!< neutral
                    case 3: aCode = theCodeMin + aSpan / 4;         break;
                    case 4: aCode = theCodeMin + aSpan / 2;         break;
                    case 5: aCode = theCodeMin + (aSpan * 3) / 4;   break;
                    default: aCode = theCodeMin + int((k * size_t(theCoef) + size_t(theOffset)) % size_t(aSpan)); break;
                }
                if(is16bit) {
                    uint16_t& aVal = *((uint16_t* )thePlane.changeData(j, i));
                    aVal = uint16_t(aCode);
                } else {
                    GLubyte& aVal = *thePlane.changeData(j, i);
                    aVal = GLubyte(aCode);
                }
            }
        }
    }

    //! Stored code normalized exactly like GL does for the 8/16-bit texture.
    double normCode(const StImagePlane& thePlane,
                    const size_t theRow,
                    const size_t theCol) {
        if(thePlane.getSizePixelBytes() == 2) {
            return double(*((const uint16_t* )thePlane.getData(theRow, theCol))) / 65535.0;
        }
        return double(*thePlane.getData(theRow, theCol)) / 255.0;
    }

    //! Alpha checker background replication of drawAlphaBackground() GLSL;
    //! gl_FragCoord points to the center of the pixel, hence +0.5 + 1.5 rounding.
    double alphaBackground(const int thePx,
                           const int thePy) {
        const bool anEvenX = int(std::fmod(std::floor(thePx + 2.0), 16.0)) >= 8;
        const bool anEvenY = int(std::fmod(std::floor(thePy + 2.0), 16.0)) >= 8;
        return ((anEvenX && anEvenY) || (!anEvenX && !anEvenY)) ? 0.4 : 0.6;
    }

    //! Pixel id of texel center within the read-back buffer;
    //! texture rows are displayed flipped vertically within the viewport.
    size_t aPixIdFor(const size_t        theCol,
                     const size_t        theRow,
                     const StGLBoxPx&    theVPort) {
        const GLsizei aBlockW = theVPort.width()  / TEX_SIZE;
        const GLsizei aBlockH = theVPort.height() / TEX_SIZE;
        const int aPx = int(theCol) * aBlockW + aBlockW / 2;
        const int aPy = int(TEX_SIZE - 1 - theRow) * aBlockH + aBlockH / 2;
        return (size_t(aPy) * size_t(theVPort.width()) + size_t(aPx)) * 4;
    }

    //! Round-trip check of the sRGB <-> Display P3 gamut matrices (StColorSpace)
    //! over a color grid: white preservation, P3 containment of sRGB colors
    //! and inverse consistency (matrix coefficients are rounded to 6 decimals).
    bool testGamutSrgbP3() {
        static const double THE_STEPS[5] = {0.0, 0.25, 0.5, 0.75, 1.0};
        double aMaxDev = 0.0;
        for(size_t r = 0; r < 5; ++r) {
            for(size_t g = 0; g < 5; ++g) {
                for(size_t b = 0; b < 5; ++b) {
                    const StVec3<double> aColor(THE_STEPS[r], THE_STEPS[g], THE_STEPS[b]);
                    const StVec3<double> aToP3 = StColorSpace::gamutSrgbToP3(aColor);
                    if (aToP3.r() < -1e-9 || aToP3.g() < -1e-9 || aToP3.b() < -1e-9
                    ||  aToP3.r() > 1.0 + 1e-9 || aToP3.g() > 1.0 + 1e-9 || aToP3.b() > 1.0 + 1e-9) {
                        st::cout << stostream_text("  sRGB color maps outside P3 gamut: ")
                                 << aToP3.r() << ", " << aToP3.g() << ", " << aToP3.b() << "\n";
                        return false;
                    }
                    const StVec3<double> aBack = StColorSpace::gamutP3ToSrgb(aToP3);
                    aMaxDev = stMax(aMaxDev, stMax(std::abs(aBack.r() - aColor.r()),
                                                   stMax(std::abs(aBack.g() - aColor.g()),
                                                         std::abs(aBack.b() - aColor.b()))));
                    const StVec3<double> aBack2 = StColorSpace::gamutSrgbToP3(StColorSpace::gamutP3ToSrgb(aColor));
                    aMaxDev = stMax(aMaxDev, stMax(std::abs(aBack2.r() - aColor.r()),
                                                   stMax(std::abs(aBack2.g() - aColor.g()),
                                                         std::abs(aBack2.b() - aColor.b()))));
                }
            }
        }
        const StVec3<double> aWhite = StColorSpace::gamutSrgbToP3(StVec3<double>(1.0, 1.0, 1.0));
        if (std::abs(aWhite.r() - 1.0) > 1e-9
        ||  std::abs(aWhite.g() - 1.0) > 1e-9
        ||  std::abs(aWhite.b() - 1.0) > 1e-9) {
            st::cout << stostream_text("  white is not preserved: ") << aWhite.r() << ", "
                     << aWhite.g() << ", " << aWhite.b() << "\n";
            return false;
        }
        if (aMaxDev > 1e-5) {
            st::cout << stostream_text("  round-trip deviation ") << aMaxDev << stostream_text("\n");
            return false;
        }
        st::cout << stostream_text("OK, max deviation ") << aMaxDev << stostream_text("\n");
        return true;
    }

    //! Big-endian 32-bit append helper.
    void putBE32(std::vector<uint8_t>& theBuf,
                 const uint32_t        theVal) {
        theBuf.push_back(uint8_t(theVal >> 24));
        theBuf.push_back(uint8_t(theVal >> 16));
        theBuf.push_back(uint8_t(theVal >>  8));
        theBuf.push_back(uint8_t(theVal));
    }

    //! Overwrite a 32-bit BE value in place.
    void setBE32(std::vector<uint8_t>& theBuf,
                 const size_t          theOffset,
                 const uint32_t        theVal) {
        theBuf[theOffset]     = uint8_t(theVal >> 24);
        theBuf[theOffset + 1] = uint8_t(theVal >> 16);
        theBuf[theOffset + 2] = uint8_t(theVal >>  8);
        theBuf[theOffset + 3] = uint8_t(theVal);
    }

    //! Append XYZType element ('XYZ ' + s15Fixed16 XYZ) of the given channel chromaticity.
    void putXyzType(std::vector<uint8_t>& theBuf,
                    const double          theChromaX,
                    const double          theChromaY) {
        const double aY = 0.2;
        const double aX = theChromaX * aY / theChromaY;
        const double aZ = (1.0 - theChromaX - theChromaY) * aY / theChromaY;
        const uint8_t AN_SIG[4] = {'X', 'Y', 'Z', ' '};
        theBuf.insert(theBuf.end(), AN_SIG, AN_SIG + 4);
        putBE32(theBuf, 0);
        putBE32(theBuf, uint32_t(int32_t(aX * 65536.0 + 0.5)));
        putBE32(theBuf, uint32_t(int32_t(aY * 65536.0 + 0.5)));
        putBE32(theBuf, uint32_t(int32_t(aZ * 65536.0 + 0.5)));
    }

    //! Append an ICC tag table entry (signature + offset + size).
    void putTag(std::vector<uint8_t>& theBuf,
                const char*           theSig,
                const uint32_t        theOffset,
                const uint32_t        theSize) {
        putBE32(theBuf, (uint32_t(theSig[0]) << 24) | (uint32_t(theSig[1]) << 16)
                      | (uint32_t(theSig[2]) << 8)  |  uint32_t(theSig[3]));
        putBE32(theBuf, theOffset);
        putBE32(theBuf, theSize);
    }

    //! Assemble a minimal ICC profile: 'acsp' header + optional rXYZ/gXYZ/bXYZ
    //! primaries + optional 'desc' description element (ASCII v2 or UTF-16BE mluc v4).
    std::vector<uint8_t> makeIccProfile(const double thePrimaries[3][2], // NULL = no XYZ tags
                                        const char*  theDescText,        // NULL = no description
                                        const bool   theIsMluc) {
        std::vector<uint8_t> aProf(128, 0);
        const uint8_t AN_ACSP[4] = {'a', 'c', 's', 'p'};
        std::copy(AN_ACSP, AN_ACSP + 4, aProf.begin() + 36);

        const uint32_t aNbTags = uint32_t((thePrimaries != NULL ? 3 : 0) + (theDescText != NULL ? 1 : 0));
        putBE32(aProf, aNbTags);

        std::vector<uint8_t>  anElemData;
        std::vector<uint32_t> anElemSizes;
        if(thePrimaries != NULL) {
            for(int aChIter = 0; aChIter < 3; ++aChIter) {
                const size_t aBefore = anElemData.size();
                putXyzType(anElemData, thePrimaries[aChIter][0], thePrimaries[aChIter][1]);
                anElemSizes.push_back(uint32_t(anElemData.size() - aBefore));
            }
        }
        if(theDescText != NULL) {
            const size_t aTextLen = std::strlen(theDescText);
            const size_t aBefore = anElemData.size();
            if(theIsMluc) {
                const uint8_t AN_MLUC[4] = {'m', 'l', 'u', 'c'};
                anElemData.insert(anElemData.end(), AN_MLUC, AN_MLUC + 4);
                putBE32(anElemData, 0);
                putBE32(anElemData, 1);      // record count
                putBE32(anElemData, 12);     // record size
                putBE32(anElemData, uint32_t('e') << 24 | uint32_t('n') << 16); // 'en' language
                putBE32(anElemData, uint32_t(aTextLen) * 2);
                putBE32(anElemData, 28);     // string offset within element
                for(size_t k = 0; k < aTextLen; ++k) {
                    anElemData.push_back(0); // UTF-16BE
                    anElemData.push_back(uint8_t(theDescText[k]));
                }
            } else {
                const uint8_t AN_DESC[4] = {'d', 'e', 's', 'c'};
                anElemData.insert(anElemData.end(), AN_DESC, AN_DESC + 4);
                putBE32(anElemData, 0);
                putBE32(anElemData, uint32_t(aTextLen) + 1);
                for(size_t k = 0; k < aTextLen; ++k) {
                    anElemData.push_back(uint8_t(theDescText[k]));
                }
                anElemData.push_back(0);
            }
            anElemSizes.push_back(uint32_t(anElemData.size() - aBefore));
        }

        uint32_t anElemOffset = uint32_t(128 + 4 + aNbTags * 12);
        if(thePrimaries != NULL) {
            static const char* THE_CH_SIGS[3] = {"rXYZ", "gXYZ", "bXYZ"};
            for(int aChIter = 0; aChIter < 3; ++aChIter) {
                putTag(aProf, THE_CH_SIGS[aChIter], anElemOffset, anElemSizes[size_t(aChIter)]);
                anElemOffset += anElemSizes[size_t(aChIter)];
            }
        }
        if(theDescText != NULL) {
            putTag(aProf, "desc", anElemOffset, anElemSizes[thePrimaries != NULL ? 3 : 0]);
            anElemOffset += anElemSizes[thePrimaries != NULL ? 3 : 0];
        }
        aProf.insert(aProf.end(), anElemData.begin(), anElemData.end());
        return aProf;
    }

    //! CPU-only check of the ICC profile classification (StColorSpace::detectIccPrimaries):
    //! primaries matching, profile description branding and malformed inputs.
    bool testIccPrimaries() {
        static const double THE_P3_PRIMARIES[3][2]   = {{0.680, 0.320}, {0.265, 0.690}, {0.150, 0.060}};
        static const double THE_SRGB_PRIMARIES[3][2] = {{0.640, 0.330}, {0.300, 0.600}, {0.150, 0.060}};
        static const double THE_BT2020_PRIMARIES[3][2] = {{0.708, 0.292}, {0.170, 0.797}, {0.131, 0.046}};
        static const double THE_OFF_PRIMARIES[3][2]  = {{0.642, 0.330}, {0.302, 0.602}, {0.150, 0.060}}; // sRGB + 0.002 (out of tolerance)

        bool aRes = true;
        struct Case { const char* myTitle; std::vector<uint8_t> myProfile; StImage::ImgColorPrimaries myExpect; };
        std::vector<Case> aCases;
        aCases.push_back(Case{"xyz primaries P3",        makeIccProfile(THE_P3_PRIMARIES, NULL, false),          StImage::ImgPrimaries_DisplayP3});
        aCases.push_back(Case{"xyz primaries sRGB",      makeIccProfile(THE_SRGB_PRIMARIES, NULL, false),        StImage::ImgPrimaries_Srgb});
        aCases.push_back(Case{"xyz primaries BT.2020",   makeIccProfile(THE_BT2020_PRIMARIES, NULL, false),      StImage::ImgPrimaries_Unknown});
        aCases.push_back(Case{"xyz primaries off sRGB",  makeIccProfile(THE_OFF_PRIMARIES, NULL, false),         StImage::ImgPrimaries_Unknown});
        aCases.push_back(Case{"desc v2 'Display P3'",    makeIccProfile(NULL, "Display P3", false),              StImage::ImgPrimaries_DisplayP3});
        aCases.push_back(Case{"mluc v4 'Display P3'",    makeIccProfile(NULL, "Display P3", true),               StImage::ImgPrimaries_DisplayP3});
        aCases.push_back(Case{"mluc 'Display P3' + sRGB primaries", makeIccProfile(THE_SRGB_PRIMARIES, "Display P3", true), StImage::ImgPrimaries_DisplayP3});
        aCases.push_back(Case{"desc 'sRGB IEC61966-2.1'", makeIccProfile(NULL, "sRGB IEC61966-2.1", false),      StImage::ImgPrimaries_Unknown});
        {
            std::vector<uint8_t> aNoAcsp = makeIccProfile(THE_P3_PRIMARIES, NULL, false);
            aNoAcsp[36] = 'X';
            aCases.push_back(Case{"no 'acsp' signature", aNoAcsp, StImage::ImgPrimaries_Unknown});
        }
        aCases.push_back(Case{"truncated", std::vector<uint8_t>(64, 0), StImage::ImgPrimaries_Unknown});
        {
            // profile with one XYZ tag pointing at a non-XYZ element
            std::vector<uint8_t> aBrokenTag = makeIccProfile(THE_P3_PRIMARIES, NULL, false);
            setBE32(aBrokenTag, 132 + 4, 0); // rXYZ tag offset -> 0 ('acsp' bytes) - not an XYZ element
            aCases.push_back(Case{"broken rXYZ offset", aBrokenTag, StImage::ImgPrimaries_Unknown});
        }
        {
            std::vector<uint8_t> aTagFlood = makeIccProfile(NULL, "Display P3", true);
            setBE32(aTagFlood, 128, 10000); // huge tag count reading beyond profile
            aCases.push_back(Case{"tag table overflow", aTagFlood, StImage::ImgPrimaries_DisplayP3});
        }

        for(size_t aCaseIter = 0; aCaseIter < aCases.size(); ++aCaseIter) {
            const Case& aCase = aCases[aCaseIter];
            const StImage::ImgColorPrimaries aGot = StColorSpace::detectIccPrimaries(!aCase.myProfile.empty()
                                                                                        ? &aCase.myProfile[0] : NULL,
                                                                                    aCase.myProfile.size());
            if(aGot != aCase.myExpect) {
                st::cout << stostream_text("  [") << aCase.myTitle << stostream_text("] expected ")
                         << int(aCase.myExpect) << stostream_text(", got ") << int(aGot) << stostream_text("\n");
                aRes = false;
            }
        }
        if(aRes) {
            st::cout << stostream_text("OK, ") << aCases.size() << stostream_text(" cases\n");
        }
        return aRes;
    }

    //! Run single conversion workflow: fill pattern textures, render through GLSL program,
    //! read back and compare against the CPU reference (StColorSpace).
    bool runConversion(StGLContext&          theCtx,
                       StGLQuads&            theQuad,
                       StGLImageProgram&     theProgram,
                       const TestRun&        theRun,
                       const bool            theOutP3,
                       const StGLBoxPx&      theVPort,
                       std::vector<GLubyte>& theReadBack) {
        const GLsizei aBlockW = theVPort.width()  / TEX_SIZE;
        const GLsizei aBlockH = theVPort.height() / TEX_SIZE;
        if(aBlockW < 4 || aBlockH < 4) {
            st::cout << stostream_text("  viewport is too small\n");
            return false;
        }

        const bool is16bit   = is16BitScale(theRun.myScale);
        const bool isLimited = StColorSpace::isLimitedRange(theRun.myScale);
        // 10-bit codes are stored raw within 16-bit words (as FFmpeg does); 8-bit anchors are scaled by 4
        const int aLumaMin   = isLimited ? (is16bit ? 64  : 16)  : 0;
        const int aLumaMax   = isLimited ? (is16bit ? 940 : 235) : (is16bit ? 1020 : 255);
        const int aChromaMin = isLimited ? (is16bit ? 64  : 16)  : 0;
        const int aChromaMax = isLimited ? (is16bit ? 960 : 240) : (is16bit ? 1020 : 255);

        StImagePlane aPlaneY, aPlaneU, aPlaneV, aPlaneA, aPlaneUV;
        if(!aPlaneY.initTrash(is16bit ? StImagePlane::ImgGray16 : StImagePlane::ImgGray, TEX_SIZE, TEX_SIZE)) {
            st::cout << stostream_text("  fail to init Y plane\n");
            return false;
        }
        fillPattern(aPlaneY, aLumaMin, aLumaMax, 37, 13);
        if(!aPlaneU.initTrash(is16bit ? StImagePlane::ImgGray16 : StImagePlane::ImgGray, TEX_SIZE, TEX_SIZE)
        || !aPlaneV.initTrash(is16bit ? StImagePlane::ImgGray16 : StImagePlane::ImgGray, TEX_SIZE, TEX_SIZE)) {
            st::cout << stostream_text("  fail to init U/V planes\n");
            return false;
        }
        fillPattern(aPlaneU, aChromaMin, aChromaMax, 53, 7);
        fillPattern(aPlaneV, aChromaMin, aChromaMax, 71, 31);
        if(theRun.myIsNv) {
            // pack U into .r and V into .a of a single chroma plane
            if(!aPlaneUV.initTrash(StImagePlane::ImgUV, TEX_SIZE, TEX_SIZE)) {
                st::cout << stostream_text("  fail to init UV plane\n");
                return false;
            }
            for(size_t j = 0; j < TEX_SIZE; ++j) {
                for(size_t i = 0; i < TEX_SIZE; ++i) {
                    GLubyte* aPixel = aPlaneUV.changeData(j, i);
                    aPixel[0] = *aPlaneU.getData(j, i);
                    aPixel[1] = *aPlaneV.getData(j, i);
                }
            }
        }
        if(theRun.myHasAlpha) {
            if(!aPlaneA.initTrash(StImagePlane::ImgGray, TEX_SIZE, TEX_SIZE)) {
                st::cout << stostream_text("  fail to init alpha plane\n");
                return false;
            }
            fillPattern(aPlaneA, 0, 255, 91, 17);
        }

        // initialize the GLSL workflow
        const StImage::ImgColorModel aColorModel = theRun.myHasAlpha ? StImage::ImgColor_YUVA : StImage::ImgColor_YUV;
        if(!theProgram.init(theCtx, aColorModel, theRun.myScale, StGLImageProgram::FragGetColor_Normal,
                            StGLImageProgram::FragTexEAC_Off, theRun.myMatrix, theRun.myTransfer,
                            theOutP3 ? StGLImageProgram::FragOutGamut_P3 : StGLImageProgram::FragOutGamut_Off)) {
            st::cout << stostream_text("  fail to init GLSL program\n");
            return false;
        }

        // upload textures
        GLint anInternalFormat = GL_R8;
        if(!StGLTexture::getInternalFormat(theCtx, aPlaneY.getFormat(), anInternalFormat)) {
            st::cout << stostream_text("  fail to get internal format\n");
            return false;
        }
        StGLTexture aTexY, aTexU, aTexV, aTexA, aTexUV;
        aTexY.setTextureFormat(anInternalFormat);
        if(!aTexY.init(theCtx, aPlaneY)) {
            st::cout << stostream_text("  fail to init Y texture\n");
            return false;
        }
        aTexY.setMinMagFilter(theCtx, GL_NEAREST);
        if(!theRun.myIsNv) {
            aTexU.setTextureFormat(anInternalFormat);
            aTexV.setTextureFormat(anInternalFormat);
            if(!aTexU.init(theCtx, aPlaneU)
            || !aTexV.init(theCtx, aPlaneV)) {
                st::cout << stostream_text("  fail to init U/V textures\n");
                return false;
            }
            aTexU.setMinMagFilter(theCtx, GL_NEAREST);
            aTexV.setMinMagFilter(theCtx, GL_NEAREST);
        } else {
            aTexUV.setTextureFormat(GL_LUMINANCE_ALPHA);
            if(!aTexUV.init(theCtx, aPlaneUV)) {
                st::cout << stostream_text("  fail to init UV texture\n");
                return false;
            }
            aTexUV.setMinMagFilter(theCtx, GL_NEAREST);
        }
        if(theRun.myHasAlpha) {
            aTexA.setTextureFormat(anInternalFormat);
            if(!aTexA.init(theCtx, aPlaneA)) {
                st::cout << stostream_text("  fail to init alpha texture\n");
                return false;
            }
            aTexA.setMinMagFilter(theCtx, GL_NEAREST);
        }

        // verify the texture upload before rendering (isolates upload vs sampling failures)
        bool anUploadOk = true;
        aTexY.bind(theCtx, GL_TEXTURE0);
        if(is16bit) {
            GLushort aTexDump[TEX_SIZE * TEX_SIZE] = {};
            theCtx.core11fwd->glGetTexImage(GL_TEXTURE_2D, 0, GL_RED, GL_UNSIGNED_SHORT, aTexDump);
            const uint16_t* aPlaneCodes = (const uint16_t* )aPlaneY.getData(0);
            for(size_t k = 0; k < size_t(TEX_SIZE * TEX_SIZE); ++k) {
                if(aTexDump[k] != aPlaneCodes[k]) {
                    st::cout << stostream_text("  texture upload mismatch at ") << k << stostream_text(": stored ")
                             << int(aTexDump[k]) << stostream_text(", expected ") << int(aPlaneCodes[k]) << stostream_text("\n");
                    anUploadOk = false;
                    break;
                }
            }
        } else {
            GLubyte aTexDump[TEX_SIZE * TEX_SIZE] = {};
            theCtx.core11fwd->glGetTexImage(GL_TEXTURE_2D, 0, GL_RED, GL_UNSIGNED_BYTE, aTexDump);
            const GLubyte* aPlaneCodes = aPlaneY.getData(0);
            for(size_t k = 0; k < size_t(TEX_SIZE * TEX_SIZE); ++k) {
                if(aTexDump[k] != aPlaneCodes[k]) {
                    st::cout << stostream_text("  texture upload mismatch at ") << k << stostream_text(": stored ")
                             << int(aTexDump[k]) << stostream_text(", expected ") << int(aPlaneCodes[k]) << stostream_text("\n");
                    anUploadOk = false;
                    break;
                }
            }
        }
        aTexY.unbind(theCtx);
        if(!anUploadOk) {
            return false;
        }

        // CPU reference coefficients
        const StYuvColorCoeffs aCoeffs = StColorSpace::getYuvCoeffs(theRun.myMatrix);
        StVec3<double> aRowR, aRowG, aRowB;
        StColorSpace::getYuvToRgbMatrix(aCoeffs, isLimited, aRowR, aRowG, aRowB);

        // bind textures to the units assigned by the program
        aTexY.bind(theCtx, GL_TEXTURE0);
        if(theRun.myIsNv) {
            aTexUV.bind(theCtx, GL_TEXTURE1);
        } else {
            aTexU.bind(theCtx, GL_TEXTURE1);
            aTexV.bind(theCtx, GL_TEXTURE2);
        }
        if(theRun.myHasAlpha) {
            aTexA.bind(theCtx, GL_TEXTURE3);
        }

        // setup program and draw
        theCtx.core11fwd->glClear(GL_COLOR_BUFFER_BIT);
        theProgram.getActiveProgram()->use(theCtx);
        theProgram.setTextureSizePx      (theCtx, StGLVec2(TEX_SIZE, TEX_SIZE));
        theProgram.setTextureMainDataSize(theCtx, StGLVec4(0.0f, 0.0f, 1.0f, 1.0f));
        theProgram.setTextureUVDataSize  (theCtx, StGLVec4(0.0f, 0.0f, 1.0f, 1.0f));
        theProgram.setTextureADataSize   (theCtx, StGLVec4(0.0f, 0.0f, 1.0f, 1.0f));
        theProgram.setHdrMaxLuminance    (theCtx, 0.0f); // fallback peak 1000 cd/m2 in both GL and CPU
        const StGLVec3 aMatRowR(GLfloat(aRowR.r()), GLfloat(aRowR.g()), GLfloat(aRowR.b()));
        const StGLVec3 aMatRowG(GLfloat(aRowG.r()), GLfloat(aRowG.g()), GLfloat(aRowG.b()));
        const StGLVec3 aMatRowB(GLfloat(aRowB.r()), GLfloat(aRowB.g()), GLfloat(aRowB.b()));
        const StGLVec4 aYuvParams(GLfloat(StColorSpace::getRangeBits(theRun.myScale)),
                                  GLfloat(StColorSpace::getLumaScale(isLimited)),
                                  GLfloat(StColorSpace::getLumaOffset(isLimited)),
                                  GLfloat(StColorSpace::getChromaCenter()));
        theProgram.setYuvColorParams(theCtx, aMatRowR, aMatRowG, aMatRowB, aYuvParams);
        if(theOutP3) {
            StVec3<double> aGamRowR, aGamRowG, aGamRowB;
            StColorSpace::getSrgbToP3Matrix(aGamRowR, aGamRowG, aGamRowB);
            theProgram.setOutGamutMatrix(theCtx,
                StGLVec3(GLfloat(aGamRowR.r()), GLfloat(aGamRowR.g()), GLfloat(aGamRowR.b())),
                StGLVec3(GLfloat(aGamRowG.r()), GLfloat(aGamRowG.g()), GLfloat(aGamRowG.b())),
                StGLVec3(GLfloat(aGamRowB.r()), GLfloat(aGamRowB.g()), GLfloat(aGamRowB.b())));
        }

        StGLMatrix anIdMat;
        anIdMat.initIdentity();
        theProgram.getActiveProgram()->setProjMat (theCtx, anIdMat);
        theProgram.getActiveProgram()->setModelMat(theCtx, anIdMat);
        theQuad.draw(theCtx, *theProgram.getActiveProgram());
        theProgram.getActiveProgram()->unuse(theCtx);
        const GLenum anErr = theCtx.core11fwd->glGetError();
        if(anErr != GL_NO_ERROR) {
            st::cout << stostream_text("  GL error after draw: 0x") << std::hex << anErr << std::dec << stostream_text("\n");
        }

        // read back and compare with the CPU reference
        theReadBack.resize(size_t(theVPort.width() * theVPort.height()) * 4);
        theCtx.core11fwd->glReadPixels(0, 0, theVPort.width(), theVPort.height(),
                                       GL_RGBA, GL_UNSIGNED_BYTE, &theReadBack[0]);

        size_t aNbFailed = 0;
        double aMaxDev = 0.0;
        for(size_t j = 0; j < TEX_SIZE; ++j) {
            for(size_t i = 0; i < TEX_SIZE; ++i) {
                const StVec3<double> aYuv(normCode(aPlaneY, j, i),
                                          normCode(aPlaneU, j, i),
                                          normCode(aPlaneV, j, i));
                StVec3<double> aRef;
                if(theRun.myTransfer == StImage::ImgTrc_Pq
                || theRun.myTransfer == StImage::ImgTrc_Hlg) {
                    aRef = StColorSpace::yuvSignalToRgbHdr(aYuv, aCoeffs, theRun.myScale, theRun.myTransfer, 0.0);
                } else {
                    aRef = StColorSpace::yuvSignalToRgb(aYuv, aCoeffs, theRun.myScale);
                }
                if(theRun.myHasAlpha) {
                    const double aAlpha = normCode(aPlaneA, j, i);
                    // texture rows are displayed flipped vertically within the viewport
                    const int aPx = int(i) * aBlockW + aBlockW / 2;
                    const int aPy = int(TEX_SIZE - 1 - j) * aBlockH + aBlockH / 2;
                    const double aBack = alphaBackground(aPx, aPy);
                    aRef = StVec3<double>(aBack + (aRef.r() - aBack) * aAlpha,
                                          aBack + (aRef.g() - aBack) * aAlpha,
                                          aBack + (aRef.b() - aBack) * aAlpha);
                }
                if(theOutP3) {
                    // GLSL applyOutGamut(): decode signal into linear light,
                    // convert primaries and re-encode with the same transfer
                    aRef = StColorSpace::compClamp01(aRef);
                    aRef = StColorSpace::compPow(aRef, 2.2);
                    aRef = StColorSpace::gamutSrgbToP3(aRef);
                    aRef = StColorSpace::compClamp01(aRef);
                    aRef = StColorSpace::compPow(aRef, 1.0 / 2.2);
                }
                aRef = StColorSpace::compClamp01(aRef);

                const double aExpect[3] = { aRef.r() * 255.0, aRef.g() * 255.0, aRef.b() * 255.0 };
                static const char* THE_CHAN_NAMES[3] = {"R", "G", "B"};
                for(size_t c = 0; c < 3; ++c) {
                    const double aDev = std::abs(double(theReadBack[aPixIdFor(i, j, theVPort) + c]) - aExpect[c]);
                    aMaxDev = stMax(aMaxDev, aDev);
                    if(aDev > 255.0 * TOLERANCE) {
                        if(++aNbFailed <= 4) {
                            st::cout << stostream_text("  mismatch texel [") << i << "," << j << "] "
                                     << THE_CHAN_NAMES[c] << ": expected " << aExpect[c]
                                     << ", got " << int(theReadBack[aPixIdFor(i, j, theVPort) + c]) << "\n";
                        }
                    }
                }
            }
        }

        aTexA.unbind(theCtx);
        aTexV.unbind(theCtx);
        aTexU.unbind(theCtx);
        aTexUV.unbind(theCtx);
        aTexY.unbind(theCtx);
        aTexA.release(theCtx);
        aTexV.release(theCtx);
        aTexU.release(theCtx);
        aTexUV.release(theCtx);
        aTexY.release(theCtx);

        if(aNbFailed != 0) {
            st::cout << stostream_text("  FAILED ") << aNbFailed << stostream_text(" channel samples, max deviation ")
                     << aMaxDev << stostream_text("\n");
            return false;
        }
        st::cout << stostream_text("  OK, max deviation ") << aMaxDev << stostream_text("\n");
        return true;
    }

};

void StTestColor::perform() {
    size_t aNbFailedRuns = 0;

    // CPU-only check of the sRGB <-> Display P3 gamut matrices
    st::cout << stostream_text("sRGB <-> Display P3 gamut round-trip... ");
    if(!testGamutSrgbP3()) {
        ++aNbFailedRuns;
    }

    // CPU-only check of the ICC profile classification (Display P3 detection)
    st::cout << stostream_text("ICC primaries classification... ");
    if(!testIccPrimaries()) {
        ++aNbFailedRuns;
    }

    // create the window
    StHandle<StWindow> aWin = new StWindow();
    aWin->setPlacement(StRectI_t(256, 768, 256, 768));
    aWin->setTitle("sView - color tests");
    aWin->create();

    aWin->stglMakeCurrent();
    StGLContext aCtx(true);

    const StGLBoxPx aVPort = aWin->stglViewport(ST_WIN_MASTER);
    aCtx.stglResizeViewport(aVPort);
    aCtx.core11fwd->glDisable(GL_BLEND);
    aCtx.core11fwd->glDisable(GL_DEPTH_TEST);

    StGLQuads aQuad;
    if(!aQuad.initScreen(aCtx)) {
        st::cout << stostream_text("Fail to init screen quad\n");
        aWin.nullify();
        return;
    }

    const TestRun RUNS[] = {
        { "BT.601  8-bit limited SDR",  StImage::ImgMatrix_Bt601,     StImage::ImgScale_Mpeg,   StImage::ImgTrc_Unknown, false, false },
        { "BT.601  8-bit full SDR",     StImage::ImgMatrix_Bt601,     StImage::ImgScale_Full,   StImage::ImgTrc_Unknown, false, false },
        { "BT.601  10-bit limited SDR", StImage::ImgMatrix_Bt601,     StImage::ImgScale_Mpeg10, StImage::ImgTrc_Unknown, false, false },
        { "BT.601  10-bit full SDR",    StImage::ImgMatrix_Bt601,     StImage::ImgScale_Jpeg10, StImage::ImgTrc_Unknown, false, false },
        { "BT.709  8-bit limited SDR",  StImage::ImgMatrix_Bt709,     StImage::ImgScale_Mpeg,   StImage::ImgTrc_Unknown, false, false },
        { "BT.709  8-bit full SDR",     StImage::ImgMatrix_Bt709,     StImage::ImgScale_Full,   StImage::ImgTrc_Unknown, false, false },
        { "BT.709  10-bit limited SDR", StImage::ImgMatrix_Bt709,     StImage::ImgScale_Mpeg10, StImage::ImgTrc_Unknown, false, false },
        { "BT.709  10-bit full SDR",    StImage::ImgMatrix_Bt709,     StImage::ImgScale_Jpeg10, StImage::ImgTrc_Unknown, false, false },
        { "BT.2020 8-bit limited SDR",  StImage::ImgMatrix_Bt2020Ncl, StImage::ImgScale_Mpeg,   StImage::ImgTrc_Unknown, false, false },
        { "BT.2020 8-bit full SDR",     StImage::ImgMatrix_Bt2020Ncl, StImage::ImgScale_Full,   StImage::ImgTrc_Unknown, false, false },
        { "BT.2020 10-bit limited SDR", StImage::ImgMatrix_Bt2020Ncl, StImage::ImgScale_Mpeg10, StImage::ImgTrc_Unknown, false, false },
        { "BT.2020 10-bit full SDR",    StImage::ImgMatrix_Bt2020Ncl, StImage::ImgScale_Jpeg10, StImage::ImgTrc_Unknown, false, false },
        { "BT.601  8-bit limited YUVA", StImage::ImgMatrix_Bt601,     StImage::ImgScale_Mpeg,   StImage::ImgTrc_Unknown, true,  false },
        { "NV12-like BT.601 limited",   StImage::ImgMatrix_Bt601,     StImage::ImgScale_NvMpeg, StImage::ImgTrc_Unknown, false, true  },
        { "NV12-like BT.709 full",      StImage::ImgMatrix_Bt709,     StImage::ImgScale_NvFull, StImage::ImgTrc_Unknown, false, true  },
        { "BT.2020 10-bit limited PQ",  StImage::ImgMatrix_Bt2020Ncl, StImage::ImgScale_Mpeg10, StImage::ImgTrc_Pq,      false, false },
        { "BT.2020 10-bit full PQ",     StImage::ImgMatrix_Bt2020Ncl, StImage::ImgScale_Jpeg10, StImage::ImgTrc_Pq,      false, false },
        { "BT.2020 10-bit limited HLG", StImage::ImgMatrix_Bt2020Ncl, StImage::ImgScale_Mpeg10, StImage::ImgTrc_Hlg,     false, false },
        { "BT.2020 10-bit full HLG",    StImage::ImgMatrix_Bt2020Ncl, StImage::ImgScale_Jpeg10, StImage::ImgTrc_Hlg,     false, false },
    };

    StGLImageProgram aProgram;
    std::vector<GLubyte> aReadBack;
    for (size_t aRunId = 0; aRunId < sizeof(RUNS) / sizeof(TestRun); ++aRunId) {
        const TestRun& aRun = RUNS[aRunId];
        // every workflow is verified twice: with sRGB and with Display P3 output drawable
        for(size_t aPass = 0; aPass < 2; ++aPass) {
            const bool isP3Out = aPass != 0;
            if(is16BitScale(aRun.myScale) && !aCtx.extTexR16) {
                if(aPass == 0) {
                    st::cout << StString(aRun.myTitle) << stostream_text("... SKIP (no R16 texture support)\n");
                }
                continue;
            }
            st::cout << StString(aRun.myTitle);
            if(isP3Out) {
                st::cout << stostream_text(" [P3-out]");
            }
            st::cout << stostream_text("... ");
            if(!runConversion(aCtx, aQuad, aProgram, aRun, isP3Out, aVPort, aReadBack)) {
                ++aNbFailedRuns;
            }
        }
    }

    if (aNbFailedRuns == 0) {
        st::cout << stostream_text("Color conversion parity: ALL TESTS PASSED\n");
    } else {
        st::cout << stostream_text("Color conversion parity: ") << aNbFailedRuns << stostream_text(" test(s) FAILED\n");
    }

    // close the window
    aProgram.release(aCtx);
    aQuad.release(aCtx);
    aWin.nullify();
}
