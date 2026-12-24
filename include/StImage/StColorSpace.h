/**
 * StImage, small C++ image library.
 * Copyright © 2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __StColorSpace_h_
#define __StColorSpace_h_

#include <StImage/StImage.h>
#include <StTemplates/StVec3.h>

#include <cmath>
#include <cstdint>

/**
 * ITU-R luma weights defining a YUV <-> RGB conversion matrix.
 */
struct StYuvColorCoeffs {

    double kr = 0.0; //!< luma weight of the red channel
    double kb = 0.0; //!< luma weight of the blue channel

    StYuvColorCoeffs(double theKr, double theKb)
    : kr(theKr), kb(theKb) {}

    /**
     * Luma weight of the green channel (the remainder of the unit sum).
     */
    double kg() const {
        return 1.0 - kr - kb;
    }

};

/**
 * YUV <-> RGB chroma gains; the RGB channels are computed as
 * R = luma + rGainV * V, G = luma + gGainU * U + gGainV * V, B = luma + bGainU * U.
 */
struct StYuvChromaGains {

    double rGainV = 0.0; //!< gain of V (Cr) within the red channel
    double gGainU = 0.0; //!< gain of U (Cb) within the green channel
    double gGainV = 0.0; //!< gain of V (Cr) within the green channel
    double bGainU = 0.0; //!< gain of U (Cb) within the blue channel

};

/**
 * Color space constants - the single source of truth for both CPU (this header)
 * and GLSL (StGLImageProgram) color conversion paths - along with the CPU
 * reference implementation of conversion chains used by the parity tests
 * (StTestColor). The math is described in docs/color_conversion.md.
 */
class StColorSpace {

        public: //! @name YUV <-> RGB matrix

    /**
     * Luma weights of the ITU-R matrix; unspecified matrix is interpreted as BT.601 (legacy behavior).
     */
    ST_LOCAL static StYuvColorCoeffs getYuvCoeffs(StImage::ImgColorMatrix theMatrix) {
        switch (theMatrix) {
            case StImage::ImgMatrix_Bt709:     return StYuvColorCoeffs(0.2126, 0.0722);
            case StImage::ImgMatrix_Bt2020Ncl: return StYuvColorCoeffs(0.2627, 0.0593);
            case StImage::ImgMatrix_Unknown:
            case StImage::ImgMatrix_Bt601:
            default:                           return StYuvColorCoeffs(0.299, 0.114);
        }
    }

    /**
     * Chroma gains derived from the luma weights; the limited range absorbs
     * the chroma expansion factor 255/224 (luma expansion is applied separately).
     */
    ST_LOCAL static StYuvChromaGains getChromaGains(const StYuvColorCoeffs& theCoeffs,
                                                    bool                    theLimitedRange) {
        const double aKg = theCoeffs.kg();
        const double aScale = theLimitedRange ? 255.0 / 224.0 : 1.0;
        StYuvChromaGains aGains;
        aGains.rGainV =  2.0 * (1.0 - theCoeffs.kr) * aScale;
        aGains.gGainU = -2.0 * theCoeffs.kb * (1.0 - theCoeffs.kb) / aKg * aScale;
        aGains.gGainV = -2.0 * theCoeffs.kr * (1.0 - theCoeffs.kr) / aKg * aScale;
        aGains.bGainU =  2.0 * (1.0 - theCoeffs.kb) * aScale;
        return aGains;
    }

    /**
     * Assemble the YUV -> RGB 3x3 matrix - the rows are to be multiplied
     * by the vector (luma, U, V) of range-expanded values.
     */
    ST_LOCAL static void getYuvToRgbMatrix(const StYuvColorCoeffs& theCoeffs,
                                           bool                    theLimitedRange,
                                           StVec3<double>&         theRowR,
                                           StVec3<double>&         theRowG,
                                           StVec3<double>&         theRowB) {
        const StYuvChromaGains aGains = getChromaGains(theCoeffs, theLimitedRange);
        theRowR = StVec3<double>(1.0, 0.0,          aGains.rGainV);
        theRowG = StVec3<double>(1.0, aGains.gGainU, aGains.gGainV);
        theRowB = StVec3<double>(1.0, aGains.bGainU, 0.0);
    }

        public: //! @name signal range

    /**
     * True if the scale stores luma/chroma in reduced (MPEG/TV) range.
     */
    ST_LOCAL static bool isLimitedRange(StImage::ImgColorScale theScale) {
        switch (theScale) {
            case StImage::ImgScale_Mpeg:
            case StImage::ImgScale_Mpeg9:
            case StImage::ImgScale_Mpeg10:
            case StImage::ImgScale_NvMpeg:
                return true;
            default:
                return false;
        }
    }

    /**
     * Factor re-scaling a stored [0;1] sample into the 8-bit-like [0;1] domain
     * (TheRangeBits within GLSL): 9- and 10-bit samples are packed into 16-bit words.
     */
    ST_LOCAL static double getRangeBits(StImage::ImgColorScale theScale) {
        switch (theScale) {
            case StImage::ImgScale_Mpeg9:
            case StImage::ImgScale_Jpeg9:
                return 65535.0 / 511.0;
            case StImage::ImgScale_Mpeg10:
            case StImage::ImgScale_Jpeg10:
                return 65535.0 / 1023.0;
            default:
                return 1.0;
        }
    }

    /**
     * Luma scale of the limited range (255/219 = 1.1644); the full range uses 1.0.
     */
    ST_LOCAL static double getLumaScale(bool theLimitedRange) {
        return theLimitedRange ? 255.0 / 219.0 : 1.0;
    }

    /**
     * Luma offset of the limited range (code 16 of 255 = black); the full range uses 0.0.
     */
    ST_LOCAL static double getLumaOffset(bool theLimitedRange) {
        return theLimitedRange ? 16.0 / 255.0 : 0.0;
    }

    /**
     * Neutral chroma value within the re-scaled domain.
     */
    ST_LOCAL static double getChromaCenter() {
        return 0.5;
    }

        public: //! @name transfer function constants

    // SMPTE ST 2084 (PQ) inverse EOTF constants (exact rational values)
    ST_LOCAL static double pqM1() { return 2610.0 / 16384.0; }       //!< 0.1593017578125
    ST_LOCAL static double pqM2() { return 2523.0 / 4096.0 * 128.0; } //!< 78.84375
    ST_LOCAL static double pqC1() { return 3424.0 / 4096.0; }        //!< 0.8359375
    ST_LOCAL static double pqC2() { return 2413.0 / 4096.0 * 32.0; } //!< 18.8515625
    ST_LOCAL static double pqC3() { return 2392.0 / 4096.0 * 32.0; } //!< 18.6875

    // ARIB STD-B67 (HLG) inverse OETF constants; b and c are derived from a
    ST_LOCAL static double hlgA() { return 0.17883277; }               //!< constant a
    ST_LOCAL static double hlgB() { return 1.0 - 4.0 * hlgA(); }       //!< b = 1 - 4a = 0.28466892
    ST_LOCAL static double hlgC() { return 0.5 - hlgA() * std::log(1.0 - hlgB()); } //!< c = 0.5 - a*ln(1-b) = 0.55991073

    /**
     * System gamma of the HLG reference OOTF.
     */
    ST_LOCAL static double hlgOotfGamma() { return 1.2; }

    /**
     * Nominal peak luminance (cd/m2) of the HDR mastering normalization (1.0 linear = this level).
     */
    ST_LOCAL static double hdrReferencePeak() { return 10000.0; }

    /**
     * Nominal peak luminance (cd/m2) of the HLG reference display.
     */
    ST_LOCAL static double hlgReferencePeak() { return 1000.0; }

    /**
     * Luminance (cd/m2) of the SDR display white used for tone mapping.
     */
    ST_LOCAL static double sdrWhiteLevel() { return 100.0; }

    /**
     * Fallback peak luminance (cd/m2) when the display peak is unknown.
     */
    ST_LOCAL static double hdrDefaultPeak() { return 1000.0; }

        public: //! @name ICC profile classification

    /**
     * Read a big-endian 32-bit unsigned value from the ICC profile.
     */
    ST_LOCAL static uint32_t iccReadBE32(const uint8_t* thePtr) {
        return (uint32_t(thePtr[0]) << 24) | (uint32_t(thePtr[1]) << 16)
             | (uint32_t(thePtr[2]) <<  8) |  uint32_t(thePtr[3]);
    }

    /**
     * Read an s15Fixed16 value of the ICC XYZType element.
     */
    ST_LOCAL static double iccS15Fixed16(const uint8_t* thePtr) {
        return double(int32_t(iccReadBE32(thePtr))) / 65536.0;
    }

    /**
     * Case-insensitive search of "Display P3" within an 8-bit string (ASCII or UTF-16BE lowered).
     */
    ST_LOCAL static bool iccTextContainsP3(const char* theStr,
                                           size_t      theLen) {
        const char THE_PATTERN[] = "display p3";
        const size_t A_PATTERN_LEN = 10;
        if(theLen < A_PATTERN_LEN) {
            return false;
        }
        for(size_t anIter = 0; anIter + A_PATTERN_LEN <= theLen; ++anIter) {
            size_t aMatch = 0;
            for(; aMatch < A_PATTERN_LEN; ++aMatch) {
                char aChar = theStr[anIter + aMatch];
                if(aChar >= 'A' && aChar <= 'Z') {
                    aChar = char(aChar - 'A' + 'a');
                }
                if(aChar != THE_PATTERN[aMatch]) {
                    break;
                }
            }
            if(aMatch == A_PATTERN_LEN) {
                return true;
            }
        }
        return false;
    }

    /**
     * Profile description of ICC v4 ('mluc') tag - UTF-16BE strings.
     */
    ST_LOCAL static bool iccMlucContainsP3(const uint8_t* theElem,
                                           size_t         theLen) {
        if(theLen < 16) {
            return false;
        }
        const uint32_t aNbRecords = iccReadBE32(theElem + 8);
        const uint32_t aRecSize   = iccReadBE32(theElem + 12);
        if(aNbRecords < 1 || aRecSize < 12 || 16 + aRecSize > theLen) {
            return false;
        }
        const uint32_t aStrLen = iccReadBE32(theElem + 16 + 4);
        const uint32_t aStrOff = iccReadBE32(theElem + 16 + 8);
        if(aStrLen < 2 || size_t(aStrOff) + size_t(aStrLen) > theLen) {
            return false;
        }
        char aText[128];
        size_t aNbChars = 0;
        for(uint32_t anIter = 0; anIter + 1 < aStrLen && aNbChars + 1 < sizeof(aText); anIter += 2) {
            aText[aNbChars++] = char(theElem[aStrOff + anIter + 1]);
        }
        aText[aNbChars] = '\0';
        return iccTextContainsP3(aText, aNbChars);
    }

    /**
     * Profile description of ICC v2 ('desc') tag - ASCII string.
     */
    ST_LOCAL static bool iccDescContainsP3(const uint8_t* theElem,
                                           size_t         theLen) {
        if(theLen < 12) {
            return false;
        }
        const uint32_t aStrLen = iccReadBE32(theElem + 8);
        if(aStrLen == 0 || 12 + aStrLen > theLen) {
            return false;
        }
        return iccTextContainsP3((const char* )theElem + 12, aStrLen);
    }

    /**
     * Match measured channel chromaticities against the expected ones
     * within a tolerance (profiles store primaries exactly, tolerance
     * absorbs hand-calibrated profiles).
     */
    ST_LOCAL static bool iccMatchPrimaries(const double theMeasured[3][2],
                                           const double theExpected[3][2]) {
        const double THE_TOL = 0.002;
        for(int aChIter = 0; aChIter < 3; ++aChIter) {
            if(std::abs(theMeasured[aChIter][0] - theExpected[aChIter][0]) > THE_TOL
            || std::abs(theMeasured[aChIter][1] - theExpected[aChIter][1]) > THE_TOL) {
                return false;
            }
        }
        return true;
    }

    /**
     * Classify the embedded ICC profile (JPEG APP2 / PNG iCCP payload) into
     * image primaries. The profile description ("Display P3") is trusted first,
     * then the rXYZ/gXYZ/bXYZ primaries are matched (P3: R 0.680,0.320
     * G 0.265,0.690 B 0.150,0.060; sRGB: R 0.640,0.330 G 0.300,0.600
     * B 0.150,0.060). White point is ignored (DCI-P3 D63 profiles share the
     * P3 primaries) and the transfer function is not checked (SDR rendering
     * pipeline), so PQ-tagged P3 profiles are classified by gamut only.
     */
    ST_LOCAL static StImage::ImgColorPrimaries detectIccPrimaries(const uint8_t* theData,
                                                                  size_t         theSize) {
        // 128-byte header + 4-byte tag table count
        const size_t THE_MIN_SIZE = 132;
        if(theData == NULL || theSize < THE_MIN_SIZE) {
            return StImage::ImgPrimaries_Unknown;
        }
        // 'acsp' signature at header offset 36
        if(iccReadBE32(theData + 36) != 0x61637370) {
            return StImage::ImgPrimaries_Unknown;
        }
        const uint32_t SIG_rXYZ = 0x7258595A;
        const uint32_t SIG_gXYZ = 0x6758595A;
        const uint32_t SIG_bXYZ = 0x6258595A;
        const uint32_t SIG_XYZ  = 0x58595A20; // 'XYZ ' XYZType element
        const uint32_t SIG_desc = 0x64657363; // 'desc' description element (ICC v2)
        const uint32_t SIG_mluc = 0x6D6C7563; // 'mluc' multi-language description element (ICC v4)

        const double THE_P3_PRIMARIES[3][2]   = {{0.680, 0.320}, {0.265, 0.690}, {0.150, 0.060}};
        const double THE_SRGB_PRIMARIES[3][2] = {{0.640, 0.330}, {0.300, 0.600}, {0.150, 0.060}};

        double   aChroma[3][2];
        bool     aHasChroma[3] = {false, false, false};
        const uint8_t* aDescElem = NULL;
        size_t   aDescLen = 0;
        const uint8_t* aMlucElem = NULL;
        size_t   aMlucLen = 0;

        const uint32_t aNbTags = iccReadBE32(theData + 128);
        for(uint32_t aTagIter = 0; aTagIter < aNbTags; ++aTagIter) {
            const size_t aTabOff = 132 + size_t(aTagIter) * 12;
            if(aTabOff + 12 > theSize) {
                break;
            }
            const uint32_t aTagSig = iccReadBE32(theData + aTabOff);
            const uint32_t aTagPos = iccReadBE32(theData + aTabOff + 4);
            const uint32_t aTagLen = iccReadBE32(theData + aTabOff + 8);
            if(aTagLen < 8 || size_t(aTagPos) + size_t(aTagLen) > theSize) {
                continue;
            }
            const uint8_t* aTagData = theData + aTagPos;
            const uint32_t anElemSig = iccReadBE32(aTagData);
            if(anElemSig == SIG_XYZ) {
                if(aTagSig != SIG_rXYZ && aTagSig != SIG_gXYZ && aTagSig != SIG_bXYZ) {
                    continue;
                }
                if(aTagLen < 20) {
                    continue;
                }
                const int aChIdx = aTagSig == SIG_rXYZ ? 0 : (aTagSig == SIG_gXYZ ? 1 : 2);
                const double aX = iccS15Fixed16(aTagData +  8);
                const double aY = iccS15Fixed16(aTagData + 12);
                const double aZ = iccS15Fixed16(aTagData + 16);
                const double aSum = aX + aY + aZ;
                if(std::abs(aSum) < 1e-6) {
                    continue;
                }
                aChroma[aChIdx][0] = aX / aSum;
                aChroma[aChIdx][1] = aY / aSum;
                aHasChroma[aChIdx] = true;
            } else if(anElemSig == SIG_desc) {
                if(aDescElem == NULL) {
                    aDescElem = aTagData;
                    aDescLen  = aTagLen;
                }
            } else if(anElemSig == SIG_mluc) {
                if(aMlucElem == NULL) {
                    aMlucElem = aTagData;
                    aMlucLen  = aTagLen;
                }
            }
        }

        // profile branding is the decisive check
        if(aMlucElem != NULL && iccMlucContainsP3(aMlucElem, aMlucLen)) {
            return StImage::ImgPrimaries_DisplayP3;
        }
        if(aDescElem != NULL && iccDescContainsP3(aDescElem, aDescLen)) {
            return StImage::ImgPrimaries_DisplayP3;
        }
        if(aHasChroma[0] && aHasChroma[1] && aHasChroma[2]) {
            if(iccMatchPrimaries(aChroma, THE_P3_PRIMARIES)) {
                return StImage::ImgPrimaries_DisplayP3;
            }
            if(iccMatchPrimaries(aChroma, THE_SRGB_PRIMARIES)) {
                return StImage::ImgPrimaries_Srgb;
            }
        }
        return StImage::ImgPrimaries_Unknown;
    }

        public: //! @name CPU reference of the GLSL conversion chains

    /**
     * Convert the stored YUV samples (normalized [0;1] as stored in textures)
     * into the display-encoded RGB signal.
     * CPU reference of the SDR YUV -> RGB GLSL workflows.
     */
    ST_LOCAL static StVec3<double> yuvSignalToRgb(const StVec3<double>&    theYuv,
                                                  const StYuvColorCoeffs& theCoeffs,
                                                  StImage::ImgColorScale  theScale) {
        const bool   isLimited  = isLimitedRange(theScale);
        const double aRangeBits = getRangeBits(theScale);
        StVec3<double> aRowR, aRowG, aRowB;
        getYuvToRgbMatrix(theCoeffs, isLimited, aRowR, aRowG, aRowB);
        const double aY = (theYuv.r() * aRangeBits - getLumaOffset(isLimited)) * getLumaScale(isLimited);
        const double aU = theYuv.g() * aRangeBits - getChromaCenter();
        const double aV = theYuv.b() * aRangeBits - getChromaCenter();
        const StVec3<double> aYuvExpanded(aY, aU, aV);
        return StVec3<double>(aRowR.dot(aYuvExpanded),
                              aRowG.dot(aYuvExpanded),
                              aRowB.dot(aYuvExpanded));
    }

    /**
     * SMPTE ST 2084 (PQ) inverse EOTF for a single channel.
     */
    ST_LOCAL static double pqChannelToLinear(double theSignal) {
        const double aYm1 = std::pow(theSignal, 1.0 / pqM2());
        return std::pow(stMax((aYm1 - pqC1()) / (pqC2() - pqC3() * aYm1), 0.0), 1.0 / pqM1());
    }

    /**
     * SMPTE ST 2084 (PQ) inverse EOTF: signal [0;1] -> linear light normalized
     * so that 1.0 corresponds to 10000 cd/m2.
     * CPU reference of the PQ decode GLSL part.
     */
    ST_LOCAL static StVec3<double> pqSignalToLinear(const StVec3<double>& theSignal) {
        return StVec3<double>(pqChannelToLinear(theSignal.r()),
                              pqChannelToLinear(theSignal.g()),
                              pqChannelToLinear(theSignal.b()));
    }

    /**
     * ARIB STD-B67 (HLG) inverse OETF for a single channel (scene linear).
     */
    ST_LOCAL static double hlgChannelToScene(double theSignal) {
        if (theSignal <= 0.5) {
            return theSignal * theSignal / 3.0;
        }
        return (std::exp((theSignal - hlgC()) / hlgA()) + hlgB()) / 12.0;
    }

    /**
     * HLG inverse OETF + OOTF: signal [0;1] -> linear light normalized
     * so that 1.0 corresponds to 10000 cd/m2 (the HLG reference display peak
     * 1000 cd/m2 maps to 0.1).
     * CPU reference of the HLG decode GLSL part.
     */
    ST_LOCAL static StVec3<double> hlgSignalToLinear(const StVec3<double>& theSignal) {
        const StVec3<double> aScene(hlgChannelToScene(theSignal.r()),
                                    hlgChannelToScene(theSignal.g()),
                                    hlgChannelToScene(theSignal.b()));
        const StYuvColorCoeffs aCoeffs = getYuvCoeffs(StImage::ImgMatrix_Bt2020Ncl);
        const double aYs = stMax(aScene.r() * aCoeffs.kr
                               + aScene.g() * aCoeffs.kg()
                               + aScene.b() * aCoeffs.kb, 0.0);
        const double aGamma = hlgOotfGamma();
        return StVec3<double>(std::pow(aScene.r(), aGamma),
                              std::pow(aScene.g(), aGamma),
                              std::pow(aScene.b(), aGamma))
               * std::pow(aYs, aGamma - 1.0)
               * (hlgReferencePeak() / hdrReferencePeak());
    }

    /**
     * Extended Reinhard tone mapping channel of linear light into SDR [0;1];
     * theColor is expressed in units of SDR white (100 cd/m2),
     * theWhite is the display peak in the same units.
     */
    ST_LOCAL static double toneMapChannel(double theColor,
                                          double theWhite) {
        const double aWhite2 = theWhite * theWhite;
        return stMin(stMax(theColor * (theColor + aWhite2) / ((theColor + 1.0) * aWhite2), 0.0), 1.0);
    }

    /**
     * Extended Reinhard tone mapping of linear light (1.0 = 10000 cd/m2) into SDR [0;1].
     * @param theMaxLuminance display peak luminance in cd/m2 (non-positive = fallback 1000.0)
     */
    ST_LOCAL static StVec3<double> toneMapToSdr(const StVec3<double>& theLinear,
                                                double                theMaxLuminance) {
        const double aPeak  = theMaxLuminance > 0.0 ? theMaxLuminance : hdrDefaultPeak();
        const double aWhite = stMax(aPeak / sdrWhiteLevel(), 1.0);
        const StVec3<double> aColor = theLinear * sdrWhiteLevel();
        return StVec3<double>(toneMapChannel(aColor.r(), aWhite),
                              toneMapChannel(aColor.g(), aWhite),
                              toneMapChannel(aColor.b(), aWhite));
    }

    /**
     * BT.2020 -> BT.709 conversion of linear light (D65 white preserving).
     * CPU reference of the gamut mapping GLSL part.
     */
    ST_LOCAL static StVec3<double> gamut2020To709(const StVec3<double>& theColor) {
        return StVec3<double>( 1.6605 * theColor.r() - 0.5876 * theColor.g() - 0.0728 * theColor.b(),
                              -0.1246 * theColor.r() + 1.1329 * theColor.g() - 0.0083 * theColor.b(),
                              -0.0182 * theColor.r() - 0.1006 * theColor.g() + 1.1187 * theColor.b());
    }

    /**
     * Fill rows of the linear-light sRGB -> Display P3 (D65) conversion matrix
     * (D65 white preserving).
     */
    ST_LOCAL static void getSrgbToP3Matrix(StVec3<double>& theRowR,
                                           StVec3<double>& theRowG,
                                           StVec3<double>& theRowB) {
        theRowR = StVec3<double>(0.822462, 0.177538, 0.0);
        theRowG = StVec3<double>(0.033194, 0.966806, 0.0);
        theRowB = StVec3<double>(0.017083, 0.072397, 0.910520);
    }

    /**
     * Fill rows of the linear-light Display P3 (D65) -> sRGB conversion matrix
     * (D65 white preserving); inverse of getSrgbToP3Matrix().
     */
    ST_LOCAL static void getP3ToSrgbMatrix(StVec3<double>& theRowR,
                                           StVec3<double>& theRowG,
                                           StVec3<double>& theRowB) {
        theRowR = StVec3<double>( 1.224940, -0.224940, 0.0);
        theRowG = StVec3<double>(-0.042057,  1.042057, 0.0);
        theRowB = StVec3<double>(-0.019638, -0.078636, 1.098274);
    }

    /**
     * sRGB -> Display P3 (D65) conversion of linear light (D65 white preserving).
     * Applied when the OpenGL window colorspace is switched to Display P3,
     * so that the sRGB content keeps its appearance on a wider gamut drawable.
     * Display P3 shares the sRGB transfer function - only the primaries differ.
     * CPU reference of the gamut mapping GLSL part.
     */
    ST_LOCAL static StVec3<double> gamutSrgbToP3(const StVec3<double>& theColor) {
        StVec3<double> aRowR, aRowG, aRowB;
        getSrgbToP3Matrix(aRowR, aRowG, aRowB);
        return StVec3<double>(aRowR.dot(theColor), aRowG.dot(theColor), aRowB.dot(theColor));
    }

    /**
     * Display P3 (D65) -> sRGB conversion of linear light (D65 white preserving);
     * inverse of gamutSrgbToP3().
     */
    ST_LOCAL static StVec3<double> gamutP3ToSrgb(const StVec3<double>& theColor) {
        StVec3<double> aRowR, aRowG, aRowB;
        getP3ToSrgbMatrix(aRowR, aRowG, aRowB);
        return StVec3<double>(aRowR.dot(theColor), aRowG.dot(theColor), aRowB.dot(theColor));
    }

    /**
     * Clamp the vector components into [0;1].
     */
    ST_LOCAL static StVec3<double> compClamp01(const StVec3<double>& theVec) {
        return StVec3<double>(stMin(stMax(theVec.r(), 0.0), 1.0),
                              stMin(stMax(theVec.g(), 0.0), 1.0),
                              stMin(stMax(theVec.b(), 0.0), 1.0));
    }

    /**
     * Raise the vector components to the power.
     */
    ST_LOCAL static StVec3<double> compPow(const StVec3<double>& theVec,
                                           double                theExp) {
        return StVec3<double>(std::pow(theVec.r(), theExp),
                              std::pow(theVec.g(), theExp),
                              std::pow(theVec.b(), theExp));
    }

    /**
     * HDR10 (PQ) / HLG chain: stored YUV -> BT.2020 RGB -> transfer decode ->
     * tone mapping -> BT.2020->BT.709 gamut -> gamma 2.2 encode.
     * CPU reference of the HDR GLSL workflows (the dither noise is not applied).
     */
    ST_LOCAL static StVec3<double> yuvSignalToRgbHdr(const StVec3<double>&       theYuv,
                                                     const StYuvColorCoeffs&    theCoeffs,
                                                     StImage::ImgColorScale     theScale,
                                                     StImage::ImgColorTransfer  theTransfer,
                                                     double                     theMaxLuminance) {
        const StVec3<double> aSignal = compClamp01(yuvSignalToRgb(theYuv, theCoeffs, theScale));
        StVec3<double> aLinear;
        switch (theTransfer) {
            case StImage::ImgTrc_Pq:  aLinear = pqSignalToLinear(aSignal);  break;
            case StImage::ImgTrc_Hlg: aLinear = hlgSignalToLinear(aSignal); break;
            default:                  return aSignal; // SDR signal passes as is
        }
        const StVec3<double> aMapped = compClamp01(gamut2020To709(toneMapToSdr(aLinear, theMaxLuminance)));
        return compPow(aMapped, 1.0 / 2.2);
    }

};

#endif //__StColorSpace_h_
