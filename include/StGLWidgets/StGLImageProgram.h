/**
 * StGLWidgets, small C++ toolkit for writing GUI using OpenGL.
 * Copyright © 2010-2019 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __StGLImageProgram_h_
#define __StGLImageProgram_h_

#include <StGL/StGLSaturationMatrix.h>
#include <StGL/StGLBrightnessMatrix.h>
#include <StGL/StGLProgramMatrix.h>
#include <StGLMesh/StGLMesh.h>
#include <StImage/StImage.h>
#include <StSettings/StFloat32Param.h>

/**
 * GLSL program for Image Region widget.
 */
class StGLImageProgram : public StGLProgramMatrix<1, 7, StGLMeshProgram> {

        public:

    typedef enum tagTextureFilter {
        FILTER_NEAREST,   //!< ugly filter
        FILTER_LINEAR,    //!< linear filter
        FILTER_BLEND,     //!< blend deinterlace filter
        FILTER_TRILINEAR, //!< trilinear filter (generate mip-maps)
    } TextureFilter;

    /**
     * Options for GLSL Vertex Shader.
     */
    enum VertMain {
        VertMain_Normal = 0,
        VertMain_Cubemap,
        VertMain_NB
    };

    /**
     * Color conversion options in GLSL Fragment Shader.
     */
    enum FragSection {
        FragSection_Main = 0,     //!< section with main() function
        FragSection_GetColor,     //!< read color values from textures
        FragSection_GetTexCoords, //!< EAC texture coordinates correction
        FragSection_ToRgb,        //!< color conversion
        FragSection_Correct,      //!< color correction
        FragSection_OutGamut,     //!< output gamut conversion (drawable colorspace)
        FragSection_Gamma,        //!< gamma correction
        FragSection_NB
    };

    /**
     * Color getter options in GLSL Fragment Shader.
     */
    enum FragGetColor {
        FragGetColor_Normal = 0,
        FragGetColor_Blend,
        FragGetColor_Cubemap,
        FragGetColor_NB
    };

    /**
     * Color conversion options in GLSL Fragment Shader.
     * The YUV conversion matrix, signal range and bit depth are passed
     * via uniforms (uYuvMatrix, uYuvParams) rather than baked per variant.
     */
    enum FragToRgb {
        FragToRgb_FromRgb = 0,
        FragToRgb_FromRgba,
        FragToRgb_FromGray,
        FragToRgb_FromXyz,
        // planar YUV sampling
        FragToRgb_FromYuv,       //!< SDR transfer
        FragToRgb_FromYuvPq,     //!< HDR10 (PQ) transfer + tone mapping
        FragToRgb_FromYuvHlg,    //!< HLG transfer + tone mapping
        // planar YUV sampling + alpha plane
        FragToRgb_FromYuva,      //!< SDR transfer
        FragToRgb_FromYuvaPq,    //!< PQ transfer (not registered yet)
        FragToRgb_FromYuvaHlg,   //!< HLG transfer (not registered yet)
        // semi-planar (NV12-like) sampling
        FragToRgb_FromYuvNv,     //!< SDR transfer
        FragToRgb_FromYuvNvPq,   //!< PQ transfer (not registered yet)
        FragToRgb_FromYuvNvHlg,  //!< HLG transfer (not registered yet)
        FragToRgb_CUBEMAP,
    };

    /**
     * Color correction options in GLSL Fragment Shader.
     */
    enum FragCorrect {
        FragCorrect_Off = 0,
        FragCorrect_On,
        FragCorrect_NB
    };

    /**
     * Gamma correction options in GLSL Fragment Shader.
     */
    enum FragGamma {
        FragGamma_Off = 0,
        FragGamma_On,
        FragGamma_NB
    };

    /**
     * Output gamut options in GLSL Fragment Shader - conversion of linear light
     * into the colorspace of the window drawable. Display P3 shares the sRGB
     * transfer function, so only the primaries differ.
     */
    enum FragOutGamut {
        FragOutGamut_Off = 0, //!< pass-through, drawable is sRGB
        FragOutGamut_P3,      //!< sRGB -> Display P3 (D65) primaries
        FragOutGamut_NB
    };

    /**
     * Texture coordinates EAC correction options in GLSL Fragment Shader.
     */
    enum FragTexEAC {
        FragTexEAC_Off = 0,
        FragTexEAC_On,
        FragTexEAC_NB
    };

        public:

    ST_CPPEXPORT StGLImageProgram();

    ST_CPPEXPORT virtual ~StGLImageProgram();

    ST_CPPEXPORT void setTextureSizePx(StGLContext&    theCtx,
                                       const StGLVec2& theVec2);

    ST_CPPEXPORT void setTextureMainDataSize(StGLContext&    theCtx,
                                             const StGLVec4& theTexDataVec4);

    ST_CPPEXPORT void setTextureUVDataSize(StGLContext&    theCtx,
                                           const StGLVec4& theTexDataVec4);

    ST_CPPEXPORT void setTextureADataSize(StGLContext&    theCtx,
                                          const StGLVec4& theTexDataVec4);

    ST_CPPEXPORT void setCubeTextureFlipZ(StGLContext&    theCtx,
                                          bool theToFlip);

    /**
     * Set maximal luminance of HDR content in cd/m2 (nits) for tone mapping.
     * Ignored if the active fragment shader has no uHdrMaxLum uniform.
     */
    ST_CPPEXPORT void setHdrMaxLuminance(StGLContext& theCtx,
                                         GLfloat theMaxLuminance);

    /**
     * Set the output gamut conversion matrix (rows of 3x3 linear-light matrix).
     * Ignored if the active fragment shader has no uOutGamut uniform.
     */
    ST_CPPEXPORT void setOutGamutMatrix(StGLContext&    theCtx,
                                        const StGLVec3& theRowR,
                                        const StGLVec3& theRowG,
                                        const StGLVec3& theRowB);

    /**
     * Set YUV->RGB conversion coefficients as uniforms:
     * - uYuvMatrix: 3x3 conversion matrix rows;
     * - uYuvParams: (x) range bit scale, (y) luma scale, (z) luma offset, (w) chroma center.
     * Ignored if the active fragment shader has no such uniforms.
     */
    ST_CPPEXPORT void setYuvColorParams(StGLContext&    theCtx,
                                        const StGLVec3& theRowR,
                                        const StGLVec3& theRowG,
                                        const StGLVec3& theRowB,
                                        const StGLVec4& theParams);

    ST_LOCAL void setColorScale(const StGLVec3& theScale) {
        myColorScale = theScale;
    }

    ST_LOCAL void resetColorScale() {
        myColorScale = StGLVec3(1.0f, 1.0f, 1.0f);
    }

    /**
     * Initialize default shaders, nothing more.
     */
    ST_CPPEXPORT bool init(StGLContext&                 theCtx,
                           const StImage::ImgColorModel theColorModel,
                           const StImage::ImgColorScale theColorScale,
                           const FragGetColor           theFilter,
                           const FragTexEAC theTexCoord = FragTexEAC_Off,
                           const StImage::ImgColorMatrix theColorMatrix = StImage::ImgMatrix_Unknown,
                           const StImage::ImgColorTransfer theColorTransfer = StImage::ImgTrc_Unknown,
                           const FragOutGamut           theOutGamut = FragOutGamut_Off);

        public: //!< Properties

    struct {

        StHandle<StFloat32Param> gamma;      //!< gamma correction coefficient
        StHandle<StFloat32Param> brightness; //!< brightness level
        StHandle<StFloat32Param> saturation; //!< saturation value

    } params;

        private: //!< callback Slots

    ST_LOCAL void setupCorrection(StGLContext& theCtx);
    ST_LOCAL void regToRgb(const StGLContext& theCtx,
                           const int       thePartIndex,
                           const StString& theText);
    ST_LOCAL void registerFragments(const StGLContext& theCtx);

        protected:

    ST_LOCAL bool hasNoColorScale() const {
        return myColorScale.r() > 0.9f
            && myColorScale.g() > 0.9f
            && myColorScale.b() > 0.9f;
    }

        protected:

    StGLVarLocation uniTexMainDataLoc;
    StGLVarLocation uniTexUVDataLoc;
    StGLVarLocation uniTexADataLoc;
    StGLVarLocation uniTexSizePxLoc;
    StGLVarLocation uniTexelSizePxLoc;
    StGLVarLocation uniTexCubeFlipZLoc;
    StGLVarLocation uniColorProcessingLoc;
    StGLVarLocation uniGammaLoc;
    StGLVarLocation uniHdrMaxLumLoc;
    StGLVarLocation uniOutGamutLoc;
    StGLVarLocation uniYuvMatrixLoc;
    StGLVarLocation uniYuvParamsLoc;

    StGLVec3        myColorScale; //!< scale filter for de-anaglyph processing
    bool            myIsRegistered;

};

#endif //__StGLImageProgram_h_
