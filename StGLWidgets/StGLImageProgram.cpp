/**
 * StGLWidgets, small C++ toolkit for writing GUI using OpenGL.
 * Copyright © 2010-2019 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#include <StGLWidgets/StGLImageProgram.h>
#include <StGL/StGLResources.h>
#include <StGL/StGLContext.h>
#include <StGLCore/StGLCore20.h>
#include <StFile/StRawFile.h>

namespace {
    const char F_DEF_2D_ALPHA[] =
        "#define stSampler sampler2D\n"
        "#define stTexture(theSampler, theCoords) texture2D(theSampler, theCoords.xy)\n"
        "#define stAlpha a\n";
    const char F_DEF_2D_RED[] =
        "#define stSampler sampler2D\n"
        "#define stTexture(theSampler, theCoords) texture2D(theSampler, theCoords.xy)\n"
        "#define stAlpha r\n";
    const char F_DEF_CUBEMAP_ALPHA[] =
        "#define stSampler samplerCube\n"
        "#define stTexture(theSampler, theCoords) textureCube(theSampler, theCoords)\n"
        "#define stAlpha a\n";
    const char F_DEF_CUBEMAP_RED[] =
        "#define stSampler samplerCube\n"
        "#define stTexture(theSampler, theCoords) textureCube(theSampler, theCoords)\n"
        "#define stAlpha r\n";
}

void StGLImageProgram::regToRgb(const StGLContext& theCtx,
                                const int       thePartIndex,
                                const StString& theText) {
  registerFragmentShaderPart(FragSection_ToRgb, thePartIndex,
                             StString(theCtx.arbTexRG ? F_DEF_2D_RED : F_DEF_2D_ALPHA) + theText);
  registerFragmentShaderPart(FragSection_ToRgb, FragToRgb_CUBEMAP + thePartIndex,
                             StString(theCtx.arbTexRG ? F_DEF_CUBEMAP_RED : F_DEF_CUBEMAP_ALPHA) + theText);
}

StGLImageProgram::StGLImageProgram()
: myColorScale(1.0f, 1.0f, 1.0f),
  myIsRegistered(false) {
    myTitle = "StGLImageProgram";

    params.gamma = new StFloat32Param(1.0f);
    params.gamma->setMinMaxValues(0.05f, 99.0f);
    params.gamma->setEffectiveMinMaxValues(0.05f, 2.0f);
    params.gamma->setDefValue(1.0f);
    params.gamma->setStep(0.05f);
    params.gamma->setTolerance(0.0001f);

    params.brightness = new StFloat32Param(1.0f);
    params.brightness->setMinMaxValues(0.0f, 99.0f);
    params.brightness->setDefValue(1.0f);
    params.brightness->setEffectiveMinMaxValues(0.0f, 5.0f);
    params.brightness->setStep(0.05f);
    params.brightness->setTolerance(0.0001f);

    params.saturation = new StFloat32Param(1.0f);
    params.saturation->setMinMaxValues(-10.0f, 99.0f);
    params.saturation->setEffectiveMinMaxValues(0.0f, 2.0f);
    params.saturation->setDefValue(1.0f);
    params.saturation->setStep(0.05f);
    params.saturation->setTolerance(0.0001f);
}

void StGLImageProgram::registerFragments(const StGLContext& theCtx) {
    if(myIsRegistered) {
        return;
    }
    myIsRegistered = true;

    const char F_SHADER_GET_COLOR_BLEND[] =
       "uniform sampler2D uTexture;\n"
       "uniform vec4 uTexData;\n"
       "uniform vec2 uTexelSize;\n"

       "vec4 getColor(in vec3 texCoord) {\n"
       "    if(texCoord.y < (uTexData.y + uTexelSize.y)) {\n"
       "        return texture2D(uTexture, texCoord.xy);\n"
       "    }\n"
       "    return mix(texture2D(uTexture, texCoord.xy - vec2(0.0, uTexelSize.y)),\n"
       "               texture2D(uTexture, texCoord.xy), 0.5);\n"
       "}\n\n";

    registerFragmentShaderPart(FragSection_GetColor, FragGetColor_Normal,
        "uniform sampler2D uTexture;\n"
        "vec4 getColor(in vec3 texCoord) {\n"
        "    return texture2D(uTexture, texCoord.xy);\n"
        "}\n\n"
    );

    registerFragmentShaderPart(FragSection_GetColor, FragGetColor_Blend, F_SHADER_GET_COLOR_BLEND);

    registerFragmentShaderPart(FragSection_GetColor, FragGetColor_Cubemap,
        "uniform samplerCube uTexture;\n"
        "vec4 getColor(in vec3 texCoord) {\n"
        "    return textureCube(uTexture, texCoord);\n"
        "}\n\n"
    );

    registerFragmentShaderPart(FragSection_Correct, FragCorrect_Off,
        "void applyCorrection(inout vec4 color) {}\n\n");
    registerFragmentShaderPart(FragSection_Correct, FragCorrect_On,
        "uniform mat4 uColorProcessing;\n"
        "void applyCorrection(inout vec4 color) {\n"
        "    color = uColorProcessing * color;\n"
        "}\n\n");

    registerFragmentShaderPart(FragSection_Gamma, FragGamma_Off,
        "void applyGamma(inout vec4 color) {}\n\n");
    registerFragmentShaderPart(FragSection_Gamma, FragGamma_On,
        "uniform vec4 uGamma;\n"
        "void applyGamma(inout vec4 color) {\n"
        "    color = pow(color, uGamma);\n"
        "}\n\n");

    // output gamut conversion (drawable colorspace):
    // Display P3 shares the sRGB transfer function - only the primaries differ,
    // hence the signal is decoded into linear light, converted by 3x3 matrix
    // and re-encoded with the same transfer function
    registerFragmentShaderPart(FragSection_OutGamut, FragOutGamut_Off,
        "void applyOutGamut(inout vec4 color) {}\n\n");
    registerFragmentShaderPart(FragSection_OutGamut, FragOutGamut_P3,
        "uniform mat3 uOutGamut;\n"
        "void applyOutGamut(inout vec4 color) {\n"
        "    color.rgb = pow(clamp(uOutGamut * pow(clamp(color.rgb, vec3(0.0), vec3(1.0)), vec3(2.2)), vec3(0.0), vec3(1.0)), vec3(1.0 / 2.2));\n"
        "}\n\n");

    // equiangular cubemap texture coordinates correction
    registerFragmentShaderPart(FragSection_GetTexCoords, FragTexEAC_Off,
                               "vec3 getTexCoords(in vec3 theCoords, in vec4 theClamp) { return theCoords; }\n\n");
    registerFragmentShaderPart(FragSection_GetTexCoords, FragTexEAC_On,
                               "#define ST_PI 3.1415926535897932384626433832795\n"
                               "vec3 getTexCoords(in vec3 theCoords, in vec4 theClamp) {\n"
                               "    vec3 aCoords = theCoords;\n"
                               "    aCoords.x = 4.0 / ST_PI * atan(theCoords.x);\n"
                               "    aCoords.y = 4.0 / ST_PI * atan(theCoords.y);\n"
                               "    aCoords.z = 4.0 / ST_PI * atan(theCoords.z);\n"
                               "\n"
                               "    float aClampX = abs(theClamp.x) < 1.0 ? theClamp.w * 2.0 : 0.0;\n"
                               "    if(theClamp.x >= 0.0) {\n"
                               "        aCoords.x = -1.0 + theClamp.x * (aCoords.x + 1.0);\n"
                               "        aCoords.x = clamp(aCoords.x, -1.0 + aClampX, 1.0 * theClamp.x);\n"
                               "    } else {\n"
                               "        aCoords.x =  1.0 + theClamp.x * (1.0 - aCoords.x);\n"
                               "        aCoords.x = clamp(aCoords.x, 1.0 * theClamp.x, 1.0 - aClampX);\n"
                               "    }\n"
                               "\n"
                               "    float aClampY = abs(theClamp.y) < 1.0 ? theClamp.w * 2.0 : 0.0;\n"
                               "    if(theClamp.y >= 0.0) {\n"
                               "        aCoords.y = -1.0 + theClamp.y * (aCoords.y + 1.0);\n"
                               "        aCoords.y = clamp(aCoords.y, -1.0 + aClampY, 1.0 * theClamp.y);\n"
                               "    } else {\n"
                               "        aCoords.y =  1.0 + theClamp.y * (1.0 - aCoords.y);\n"
                               "        aCoords.y = clamp(aCoords.y, 1.0 * theClamp.y, 1.0 - aClampY);\n"
                               "    }\n"
                               "\n"
                               "    float aClampZ = abs(theClamp.z) < 1.0 ? theClamp.w * 2.0 : 0.0;\n"
                               "    if(theClamp.z >= 0.0) {\n"
                               "        aCoords.z = -1.0 + theClamp.z * (aCoords.z + 1.0);\n"
                               "        aCoords.z = clamp(aCoords.z, -1.0 + aClampZ, 1.0 * theClamp.z);\n"
                               "    } else {\n"
                               "        aCoords.z =  1.0 + theClamp.z * (1.0 - aCoords.z);\n"
                               "        aCoords.z = clamp(aCoords.z, 1.0 * theClamp.z, 1.0 - aClampZ);\n"
                               "    }\n"
                               "    return aCoords;\n"
                               "}\n\n");

    registerFragmentShaderPart(FragSection_ToRgb, FragToRgb_FromRgb,
        "void convertToRGB(inout vec4 color, in vec3 texCoord, in vec3 texCoordA) {}\n\n");

    const char F_ALPHA_BACKGROUND[] =
        "void drawAlphaBackground(inout vec4 theColor) {\n"
        "    bool anEvenX = int(mod(floor(gl_FragCoord.x + 1.5), 16.0)) >= 8;\n" // just simple 8 pixels check-board
        "    bool anEvenY = int(mod(floor(gl_FragCoord.y + 1.5), 16.0)) >= 8;\n"
        "    vec4 aBackColor = vec4(0.6, 0.6, 0.6, 1.0);\n"
        "    if((anEvenX && anEvenY) || (!anEvenX && !anEvenY)) {\n"
        "        aBackColor = vec4(0.4, 0.4, 0.4, 1.0);\n"
        "    };\n"
        "    theColor = mix(aBackColor, theColor, theColor.a);\n"
        "}\n\n";

    registerFragmentShaderPart(FragSection_ToRgb, FragToRgb_FromRgba, StString()
      + F_ALPHA_BACKGROUND
      + "void convertToRGB(inout vec4 color, in vec3 texCoord, in vec3 texCoordA) {\n"
        "    drawAlphaBackground(color);\n"
        "}\n\n");

    regToRgb(theCtx, FragToRgb_FromGray,
        "void convertToRGB(inout vec4 color, in vec3 texCoord, in vec3 texCoordA) {\n"
        "    color.r = color.stAlpha;\n" // gray scale stored in alpha
        "    color.g = color.stAlpha;\n"
        "    color.b = color.stAlpha;\n"
        "}\n\n");

    // color conversion shaders
    registerFragmentShaderPart(FragSection_ToRgb, FragToRgb_FromXyz,
       // XYZ to sRGB matrix
       "const mat4 THE_XYZ2RGB_MAT = mat4(3.2404542, -0.9692660,  0.0556434, 0.0,"
       "                                 -1.5371385,  1.8760108, -0.2040259, 0.0,"
       "                                 -0.4985314,  0.0415560,  1.0572252, 0.0,"
       "                                        0.0,        0.0,        0.0, 1.0);"
       "const vec4 THE_GAMMA_XYZ =       vec4(2.6, 2.6, 2.6, 1.0);"
       "const vec4 THE_GAMMA_RGB = 1.0 / vec4(2.2, 2.2, 2.2, 1.0);"
       "void convertToRGB(inout vec4 theColor, in vec3 texCoord, in vec3 texCoordA) {\n"
       "    vec4 aColor = pow(theColor, THE_GAMMA_XYZ);"
       "    aColor = THE_XYZ2RGB_MAT * aColor;\n"
       "    aColor = pow(aColor, THE_GAMMA_RGB);"
       "    theColor = aColor;"
       "}\n\n");

    // YUV -> RGB conversion coefficients passed via uniforms:
    // - uYuvMatrix - rows of the 3x3 conversion matrix;
    // - uYuvParams - (x) range bit scale, (y) luma scale, (z) luma offset, (w) chroma center.
    const char F_YUV_UNIFORMS[] =
       "uniform mat3 uYuvMatrix;\n"
       "uniform vec4 uYuvParams;\n";

    const char F_YUV_SAMPLERS_PLANAR[] =
       "uniform stSampler uTextureU;\n"
       "uniform stSampler uTextureV;\n";

    const char F_YUV_SAMPLERS_NV[] =
       "uniform stSampler uTextureU;\n";

    const char F_YUV_SAMPLERS_ALPHA[] =
       "uniform stSampler uTextureA;\n";

    const char F_YUV_GETCOLOR_PLANAR[] =
       "vec3 getYuvColor(in vec4 theColor, in vec3 theTexCoordUV) {\n"
       "    vec3 aYuv = vec3(theColor.stAlpha,\n"
       "                     stTexture(uTextureU, theTexCoordUV).stAlpha,\n"
       "                     stTexture(uTextureV, theTexCoordUV).stAlpha);\n"
       "    aYuv.x = (aYuv.x * uYuvParams.x - uYuvParams.z) * uYuvParams.y;\n"
       "    aYuv.y = aYuv.y * uYuvParams.x - uYuvParams.w;\n"
       "    aYuv.z = aYuv.z * uYuvParams.x - uYuvParams.w;\n"
       "    return uYuvMatrix * aYuv;\n"
       "}\n\n";

    // semi-planar (NV12-like) sampling - U plane packed into .r and V plane into .a of a single texture
    const char F_YUV_GETCOLOR_NV[] =
       "vec3 getYuvColor(in vec4 theColor, in vec3 theTexCoordUV) {\n"
       "    vec2 aUV = stTexture(uTextureU, theTexCoordUV).ra;\n"
       "    vec3 aYuv = vec3(theColor.stAlpha, aUV.x, aUV.y);\n"
       "    aYuv.x = (aYuv.x * uYuvParams.x - uYuvParams.z) * uYuvParams.y;\n"
       "    aYuv.y = aYuv.y * uYuvParams.x - uYuvParams.w;\n"
       "    aYuv.z = aYuv.z * uYuvParams.x - uYuvParams.w;\n"
       "    return uYuvMatrix * aYuv;\n"
       "}\n\n";

    const char F_SHADER_YUV2RGB[] =
       "void convertToRGB(inout vec4 color, in vec3 texCoordUV, in vec3 texCoordA) {\n"
       "    color.rgb = getYuvColor(color, texCoordUV);\n"
       "}\n\n";

    const char F_SHADER_YUVA2RGB[] =
       "void convertToRGB(inout vec4 color, in vec3 texCoordUV, in vec3 texCoordA) {\n"
       "    color.rgb = getYuvColor(color, texCoordUV);\n"
       "    color.a = stTexture(uTextureA, texCoordA).stAlpha;\n" // TODO how to handle uYuvParams.x?
       "    drawAlphaBackground(color);\n"
       "}\n\n";

    // HDR10 (PQ) / HLG tone mapping to SDR;
    // the transfer decode part differs between PQ and HLG registrations
    const char F_SHADER_YUV2RGB_HDR[] =
       "void convertToRGB(inout vec4 color, in vec3 texCoordUV, in vec3 texCoordA) {\n"
       "    color.rgb = getYuvColor(color, texCoordUV);\n"
       "    vec3 aLinear = signalToLinearHdr(clamp(color.rgb, vec3(0.0), vec3(1.0)));\n"
       "    vec3  aColor = pow(clamp(gamut2020To709(toneMapToSdr(aLinear, 100.0)), vec3(0.0), vec3(1.0)), vec3(1.0 / 2.2));\n"
       "    float aNoise = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453);\n" // hash dither against 8-bit banding
       "    color.rgb    = aColor + (aNoise - 0.5) * (1.0 / 255.0);\n"
       "}\n\n";

    // HDR10 (PQ / SMPTE ST 2084) inverse EOTF: signal [0,1] -> linear light [0,1], where 1.0 = 10000 cd/m2
    const char F_HDR_DECODE_PQ[] =
       "vec3 signalToLinearHdr(in vec3 theSignal) {\n"
       "    vec3 aYm1 = pow(theSignal, vec3(1.0 / 78.84375));\n"
       "    vec3 aNum = max(aYm1 - vec3(0.8359375), vec3(0.0));\n"
       "    vec3 aDen = vec3(18.8515625) - vec3(18.6875) * aYm1;\n"
       "    return pow(max(aNum / aDen, vec3(0.0)), vec3(1.0 / 0.1593017578125));\n"
       "}\n\n";

    // HLG (ARIB STD-B67) inverse OETF + OOTF: signal [0,1] -> linear light [0,1], where 1.0 = 10000 cd/m2
    const char F_HDR_DECODE_HLG[] =
       "vec3 signalToLinearHdr(in vec3 theSignal) {\n"
       "    vec3 aLow   = theSignal * theSignal / vec3(3.0);\n"
       "    vec3 aHigh  = (exp((theSignal - vec3(0.55991073)) / vec3(0.17883277)) + vec3(0.28466892)) / vec3(12.0);\n"
       "    vec3 aScene = mix(aLow, aHigh, step(vec3(0.5), theSignal));\n"
       "    float aYs   = max(dot(aScene, vec3(0.2627, 0.6780, 0.0593)), 0.0);\n"
       "    return pow(aScene, vec3(1.2)) * vec3(pow(aYs, 0.2)) * vec3(0.1);\n" // HLG reference display peak is 1000 cd/m2
       "}\n\n";

    // BT.2020 -> BT.709 gamut conversion of linear light + extended Reinhard tone mapping;
    // theLumScale converts linear light into units of SDR display white (~100 cd/m2)
    const char F_HDR_GAMUT_TONEMAP[] =
       "uniform float uHdrMaxLum;\n"
       "vec3 gamut2020To709(in vec3 theColor) {\n"
       "    return vec3( 1.6605 * theColor.r - 0.5876 * theColor.g - 0.0728 * theColor.b,\n"
       "                -0.1246 * theColor.r + 1.1329 * theColor.g - 0.0083 * theColor.b,\n"
       "                -0.0182 * theColor.r - 0.1006 * theColor.g + 1.1187 * theColor.b);\n"
       "}\n\n"
       "vec3 toneMapToSdr(in vec3 theLinear, in float theLumScale) {\n"
       "    float aPeak = uHdrMaxLum > 0.0 ? uHdrMaxLum : 1000.0;\n" // nominal peak luminance of the PQ reference display
       "    vec3  aColor  = theLinear * theLumScale;\n"
       "    float aWhite  = max(aPeak / 100.0, 1.0);\n"
       "    vec3  aWhite2 = vec3(aWhite * aWhite);\n"
       "    return clamp(aColor * (aColor + aWhite2) / ((aColor + vec3(1.0)) * aWhite2), vec3(0.0), vec3(1.0));\n"
       "}\n\n";

    regToRgb(theCtx, FragToRgb_FromYuv, StString()
        + F_YUV_UNIFORMS
        + F_YUV_SAMPLERS_PLANAR
        + F_YUV_GETCOLOR_PLANAR
        + F_SHADER_YUV2RGB);

    regToRgb(theCtx, FragToRgb_FromYuvPq, StString()
        + F_YUV_UNIFORMS
        + F_YUV_SAMPLERS_PLANAR
        + F_YUV_GETCOLOR_PLANAR
        + F_HDR_DECODE_PQ
        + F_HDR_GAMUT_TONEMAP
        + F_SHADER_YUV2RGB_HDR);

    regToRgb(theCtx, FragToRgb_FromYuvHlg, StString()
        + F_YUV_UNIFORMS
        + F_YUV_SAMPLERS_PLANAR
        + F_YUV_GETCOLOR_PLANAR
        + F_HDR_DECODE_HLG
        + F_HDR_GAMUT_TONEMAP
        + F_SHADER_YUV2RGB_HDR);

    regToRgb(theCtx, FragToRgb_FromYuva, StString()
        + F_YUV_UNIFORMS
        + F_YUV_SAMPLERS_PLANAR
        + F_YUV_SAMPLERS_ALPHA
        + F_YUV_GETCOLOR_PLANAR
        + F_ALPHA_BACKGROUND
        + F_SHADER_YUVA2RGB);

    regToRgb(theCtx, FragToRgb_FromYuvNv, StString()
        + F_YUV_UNIFORMS
        + F_YUV_SAMPLERS_NV
        + F_YUV_GETCOLOR_NV
        + F_SHADER_YUV2RGB);

    // main shader parts
    const char V_SHADER_FLAT[] =
       "uniform mat4 uProjMat;\n"
       "uniform mat4 uModelMat;\n"
       "uniform vec4 uTexData;\n"
       "uniform vec4 uTexUVData;\n"
       "uniform vec4 uTexAData;\n"

       "attribute vec4 vVertex;\n"
       "attribute vec2 vTexCoord;\n"

       "varying vec3 fTexCoord;\n"
       "varying vec3 fTexUVCoord;\n"
       "varying vec3 fTexACoord;\n"
       "varying vec3 fTexClamp;\n"
       "varying float fTexClampW;\n"

       "void main(void) {\n"
       "    fTexCoord   = vec3(uTexData.xy   + vTexCoord * uTexData.zw,   0.0);\n"
       "    fTexUVCoord = vec3(uTexUVData.xy + vTexCoord * uTexUVData.zw, 0.0);\n"
       "    fTexACoord  = vec3(uTexAData.xy  + vTexCoord * uTexAData.zw,  0.0);\n"
       "    fTexClamp   = vec3(0.0, 0.0, 0.0);\n"
       "    fTexClampW  = 0.0;\n"
       "    gl_Position = uProjMat * uModelMat * vVertex;\n"
       "}\n";

    const char V_SHADER_CUBEMAP[] =
       "uniform mat4 uProjMat;\n"
       "uniform mat4 uModelMat;\n"
       "uniform vec4 uTexData;\n"
       "uniform vec4 uTexUVData;\n"
       "uniform vec4 uTexAData;\n"
       "uniform float uTexCubeFlipZ;\n"

       "attribute vec4 vVertex;\n"
       "attribute vec3 vNormal;\n"
       "attribute vec4 vColor;\n"

       "varying vec3 fTexCoord;\n"
       "varying vec3 fTexUVCoord;\n"
       "varying vec3 fTexACoord;\n"
       "varying vec3 fTexClamp;\n"
       "varying float fTexClampW;\n"

       "void main(void) {\n"
       "    vec4 aPos = uProjMat * uModelMat * vec4(vVertex.xyz, 1.0);\n"
       "    gl_Position = aPos.xyww;\n"
       "    vec3 aTCoord = vNormal;\n" // fake normal attribute
       "    aTCoord.z  *= uTexCubeFlipZ;\n"
       "    fTexCoord   = aTCoord;\n"
       "    fTexUVCoord = aTCoord;\n"
       "    fTexACoord  = aTCoord;\n"
       "    fTexClamp   = vColor.xyz;\n" // fake color attribute
       "    fTexClampW  = vColor.w;\n"
       "}\n";

    const char F_SHADER_FLAT[] =
       "varying vec3 fTexCoord;\n"
       "varying vec3 fTexUVCoord;\n"
       "varying vec3 fTexACoord;\n"
       "varying vec3 fTexClamp;\n"
       "varying float fTexClampW;\n"
        // we split these functions for two reasons:
        // - to change function code (like color conversion);
        // - to optimize rendering on old hardware not supported conditions (GeForce FX for example).
       "vec3 getTexCoords(in vec3 theCoords, in vec4 theClamp);\n"
       "vec4 getColor(in vec3 texCoord);\n"
       "void convertToRGB(inout vec4 theColor, in vec3 theTexUVCoord, in vec3 texCoordA);\n"
       "void applyCorrection(inout vec4 theColor);\n"
       "void applyOutGamut(inout vec4 theColor);\n"
       "void applyGamma(inout vec4 theColor);\n"

       "void main(void) {\n"
       "    vec4 aTexClamp   = vec4(fTexClamp, fTexClampW);\n"
       "    vec3 aTexCoord   = getTexCoords(fTexCoord,   aTexClamp);\n"
       "    vec3 aTexCoordUV = getTexCoords(fTexUVCoord, aTexClamp);\n"
       "    vec3 aTexCoordA  = getTexCoords(fTexACoord,  aTexClamp);\n"
            // extract color from main texture
       "    vec4 aColor = getColor(aTexCoord);\n"
            // convert from alien color model (like YUV) to RGB
       "    convertToRGB(aColor, aTexCoordUV, aTexCoordA);\n"
            // color processing (saturation, brightness, etc)
       "    applyCorrection(aColor);\n"
            // convert into the output drawable colorspace (e.g. Display P3)
       "    applyOutGamut(aColor);\n"
            // gamma correction
       "    applyGamma(aColor);\n"
       "    gl_FragColor = aColor;\n"
       "}";

    registerVertexShaderPart  (0, VertMain_Normal,  V_SHADER_FLAT);
    registerVertexShaderPart  (0, VertMain_Cubemap, V_SHADER_CUBEMAP);
    registerFragmentShaderPart(FragSection_Main, 0, F_SHADER_FLAT);
}

StGLImageProgram::~StGLImageProgram() {
    //
}

void StGLImageProgram::setTextureSizePx(StGLContext&    theCtx,
                                        const StGLVec2& theVec2) {
    theCtx.core20fwd->glUniform2fv(uniTexSizePxLoc, 1, theVec2);
    theCtx.core20fwd->glUniform2f(uniTexelSizePxLoc, 1.0f / theVec2.x(), 1.0f / theVec2.y());
}

void StGLImageProgram::setTextureMainDataSize(StGLContext&    theCtx,
                                              const StGLVec4& theTexDataVec4) {
    theCtx.core20fwd->glUniform4fv(uniTexMainDataLoc, 1, theTexDataVec4);
}

void StGLImageProgram::setTextureUVDataSize(StGLContext&    theCtx,
                                            const StGLVec4& theTexDataVec4) {
    theCtx.core20fwd->glUniform4fv(uniTexUVDataLoc, 1, theTexDataVec4);
}

void StGLImageProgram::setTextureADataSize(StGLContext&    theCtx,
                                           const StGLVec4& theTexDataVec4) {
  theCtx.core20fwd->glUniform4fv(uniTexADataLoc, 1, theTexDataVec4);
}

void StGLImageProgram::setCubeTextureFlipZ(StGLContext& theCtx,
                                           bool theToFlip) {
    theCtx.core20fwd->glUniform1f(uniTexCubeFlipZLoc, theToFlip ? 1.0f : -1.0f);
}

void StGLImageProgram::setHdrMaxLuminance(StGLContext& theCtx,
                                          GLfloat theMaxLuminance) {
    theCtx.core20fwd->glUniform1f(uniHdrMaxLumLoc, theMaxLuminance);
}

void StGLImageProgram::setOutGamutMatrix(StGLContext&    theCtx,
                                         const StGLVec3& theRowR,
                                         const StGLVec3& theRowG,
                                         const StGLVec3& theRowB) {
    // GLSL mat3 is uploaded by columns (transpose flag must be GL_FALSE within OpenGL ES),
    // while the conversion matrix is passed here by rows
    GLfloat aMat3[9] = {
        theRowR.x(), theRowG.x(), theRowB.x(),
        theRowR.y(), theRowG.y(), theRowB.y(),
        theRowR.z(), theRowG.z(), theRowB.z(),
    };
    theCtx.core20fwd->glUniformMatrix3fv(uniOutGamutLoc, 1, GL_FALSE, aMat3);
}

void StGLImageProgram::setYuvColorParams(StGLContext&    theCtx,
                                         const StGLVec3& theRowR,
                                         const StGLVec3& theRowG,
                                         const StGLVec3& theRowB,
                                         const StGLVec4& theParams) {
    // GLSL mat3 is uploaded by columns (transpose flag must be GL_FALSE within OpenGL ES),
    // while the conversion matrix is passed here by rows
    GLfloat aMat3[9] = {
        theRowR.x(), theRowG.x(), theRowB.x(),
        theRowR.y(), theRowG.y(), theRowB.y(),
        theRowR.z(), theRowG.z(), theRowB.z(),
    };
    theCtx.core20fwd->glUniformMatrix3fv(uniYuvMatrixLoc, 1, GL_FALSE, aMat3);
    theCtx.core20fwd->glUniform4fv(uniYuvParamsLoc, 1, theParams);
}

void StGLImageProgram::setupCorrection(StGLContext& theCtx) {
    if(getFragmentShaderPart(FragSection_Correct) == FragCorrect_Off) {
        return;
    }

    StGLBrightnessMatrix aBrightness;
    StGLSaturationMatrix aSaturation;
    aBrightness.setBrightness(params.brightness->getValue());
    aSaturation.setSaturation(params.saturation->getValue());
    StGLMatrix aColorMat = StGLMatrix::multiply(aSaturation, aBrightness);
    aColorMat.scale(myColorScale.r(), myColorScale.g(), myColorScale.b());
    theCtx.core20fwd->glUniformMatrix4fv(uniColorProcessingLoc, 1, GL_FALSE, aColorMat);
}

/**
 * Return color conversion shader part from StImage definition.
 * YUV matrix / signal range / bit depth are passed via uniforms,
 * so only essentially different workflows are distinguished here.
 */
static inline StGLImageProgram::FragToRgb getColorShader(const StImage::ImgColorModel theColorModel,
                                                         const StImage::ImgColorScale theColorScale,
                                                         const StImage::ImgColorMatrix theColorMatrix,
                                                         const StImage::ImgColorTransfer theColorTransfer) {
    switch(theColorModel) {
        case StImage::ImgColor_RGB:  return StGLImageProgram::FragToRgb_FromRgb;
        case StImage::ImgColor_RGBA: return StGLImageProgram::FragToRgb_FromRgba;
        case StImage::ImgColor_GRAY: return StGLImageProgram::FragToRgb_FromGray;
        case StImage::ImgColor_XYZ:  return StGLImageProgram::FragToRgb_FromXyz;
        case StImage::ImgColor_YUV:
        case StImage::ImgColor_YUVA: {
            const bool hasAlpha = theColorModel == StImage::ImgColor_YUVA;
            const bool isNv = theColorScale == StImage::ImgScale_NvMpeg
                           || theColorScale == StImage::ImgScale_NvFull;
            // HDR tone mapping is defined only for BT.2020 non-constant luma matrix
            if(!hasAlpha
            && !isNv
            && theColorMatrix == StImage::ImgMatrix_Bt2020Ncl) {
                switch(theColorTransfer) {
                    case StImage::ImgTrc_Pq:  return StGLImageProgram::FragToRgb_FromYuvPq;
                    case StImage::ImgTrc_Hlg: return StGLImageProgram::FragToRgb_FromYuvHlg;
                    default: break;
                }
            }
            if(isNv) {
                return StGLImageProgram::FragToRgb_FromYuvNv;
            }
            return hasAlpha ? StGLImageProgram::FragToRgb_FromYuva : StGLImageProgram::FragToRgb_FromYuv;
        }
        default: {
            ST_DEBUG_LOG("No GLSL shader for this color model = " + theColorModel);
            ST_ASSERT(false, "StGLImageProgram::getColorShader() - unsupported color model!");
        }
    }
    return StGLImageProgram::FragToRgb_FromRgb;
}

bool StGLImageProgram::init(StGLContext&                 theCtx,
                            const StImage::ImgColorModel theColorModel,
                            const StImage::ImgColorScale theColorScale,
                            const FragGetColor           theFilter,
                            const FragTexEAC theTexCoord,
                            const StImage::ImgColorMatrix theColorMatrix,
                            const StImage::ImgColorTransfer theColorTransfer,
                            const FragOutGamut           theOutGamut) {
    registerFragments(theCtx);

    // re-configure shader parts when required
    bool isChanged = myActiveProgram.get() == nullptr;
    isChanged = setFragmentShaderPart(theCtx, FragSection_Main,    0) || isChanged;
    isChanged = setFragmentShaderPart(theCtx, FragSection_Gamma,
                                      stAreEqual(params.gamma->getValue(), 1.0f, 0.0001f) ? FragGamma_Off : FragGamma_On) || isChanged;
    isChanged = setFragmentShaderPart(theCtx, FragSection_Correct,
                                      params.brightness->isDefaultValue()
                                   && params.saturation->isDefaultValue()
                                   && hasNoColorScale() ? FragCorrect_Off : FragCorrect_On) || isChanged;
    isChanged = setFragmentShaderPart(theCtx, FragSection_OutGamut, theOutGamut) || isChanged;
    int aToRgb = getColorShader(theColorModel, theColorScale, theColorMatrix, theColorTransfer);
    if(aToRgb >= FragToRgb_FromYuv
    && theFilter == FragGetColor_Cubemap) {
        aToRgb += FragToRgb_CUBEMAP;
    }

    isChanged = setFragmentShaderPart(theCtx, FragSection_ToRgb,    aToRgb) || isChanged;
    isChanged = setFragmentShaderPart(theCtx, FragSection_GetTexCoords, theTexCoord) || isChanged;
    isChanged = setFragmentShaderPart(theCtx, FragSection_GetColor, theFilter) || isChanged;
    isChanged = setVertexShaderPart  (theCtx, 0, theFilter == FragGetColor_Cubemap ? VertMain_Cubemap : VertMain_Normal) || isChanged;
    if(isChanged) {
        if(!initProgram(theCtx)) {
            return false;
        }

        myActiveProgram->uniProjMatLoc  = myActiveProgram->getUniformLocation(theCtx, "uProjMat");
        myActiveProgram->uniModelMatLoc = myActiveProgram->getUniformLocation(theCtx, "uModelMat");
        uniTexMainDataLoc     = myActiveProgram->getUniformLocation(theCtx, "uTexData");
        uniTexUVDataLoc       = myActiveProgram->getUniformLocation(theCtx, "uTexUVData");
        uniTexADataLoc        = myActiveProgram->getUniformLocation(theCtx, "uTexAData");
        uniTexSizePxLoc       = myActiveProgram->getUniformLocation(theCtx, "uTexSizePx");
        uniTexelSizePxLoc     = myActiveProgram->getUniformLocation(theCtx, "uTexelSize");
        uniTexCubeFlipZLoc    = myActiveProgram->getUniformLocation(theCtx, "uTexCubeFlipZ");
        uniColorProcessingLoc = myActiveProgram->getUniformLocation(theCtx, "uColorProcessing");
        uniGammaLoc           = myActiveProgram->getUniformLocation(theCtx, "uGamma");
        uniHdrMaxLumLoc       = myActiveProgram->getUniformLocation(theCtx, "uHdrMaxLum");
        uniYuvMatrixLoc       = myActiveProgram->getUniformLocation(theCtx, "uYuvMatrix");
        uniYuvParamsLoc       = myActiveProgram->getUniformLocation(theCtx, "uYuvParams");
        uniOutGamutLoc        = myActiveProgram->getUniformLocation(theCtx, "uOutGamut");
        myActiveProgram->atrVVertexLoc  = myActiveProgram->getAttribLocation(theCtx, "vVertex");
        myActiveProgram->atrVTCoordLoc  = myActiveProgram->getAttribLocation(theCtx, "vTexCoord");
        myActiveProgram->atrVNormalLoc  = myActiveProgram->getAttribLocation(theCtx, "vNormal");
        myActiveProgram->atrVColorsLoc  = myActiveProgram->getAttribLocation(theCtx, "vColor");

        StGLVarLocation uniTextureLoc  = myActiveProgram->getUniformLocation(theCtx, "uTexture");
        StGLVarLocation uniTextureULoc = myActiveProgram->getUniformLocation(theCtx, "uTextureU");
        StGLVarLocation uniTextureVLoc = myActiveProgram->getUniformLocation(theCtx, "uTextureV");
        StGLVarLocation uniTextureALoc = myActiveProgram->getUniformLocation(theCtx, "uTextureA");
        myActiveProgram->use(theCtx);
        theCtx.core20fwd->glUniform1i(uniTextureLoc,  StGLProgram::TEXTURE_SAMPLE_0);
        theCtx.core20fwd->glUniform1i(uniTextureULoc, StGLProgram::TEXTURE_SAMPLE_1);
        theCtx.core20fwd->glUniform1i(uniTextureVLoc, StGLProgram::TEXTURE_SAMPLE_2);
        theCtx.core20fwd->glUniform1i(uniTextureALoc, StGLProgram::TEXTURE_SAMPLE_3);
        myActiveProgram->unuse(theCtx);

        /*if (!uniModelMatLoc.isValid()
         || !uniTexMainDataLoc.isValid()
        //|| !uniTexSizePxLoc.isValid()
        //|| !uniTexelSizePxLoc.isValid()
        //|| !uniSmoothFilterLoc.isValid()
        //|| !uniColorProcessingLoc
         || !atrVVertexLoc.isValid()
         || !atrVTCoordLoc.isValid()
         || !uniTextureLoc.isValid()) {
            return false;
        }*/
    }
    if(!isValid()) {
        return false;
    }

    myActiveProgram->use(theCtx);
    if(getFragmentShaderPart(FragSection_Gamma) != FragGamma_Off) {
        GLfloat aReversed = 1.0f / params.gamma->getValue();
        StGLVec4 aVec(aReversed, aReversed, aReversed, 1.0f);
        theCtx.core20fwd->glUniform4fv(uniGammaLoc, 1, aVec);
    }
    setupCorrection(theCtx);
    myActiveProgram->unuse(theCtx);

    const StGLResources aShaders("StGLWidgets");
    return true;
}
