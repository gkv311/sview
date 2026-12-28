Color conversion math
=====================

This document describes the mathematics of the color conversion pipeline implemented
in `StGLWidgets/StGLImageProgram` used for rendering images and video frames.
It is written as a snapshot of the current implementation and is expected to be
updated together with the code.

Pipeline
--------

The fragment shader of `StGLImageProgram` is assembled from replaceable parts:

    getTexCoords() -> getColor() -> convertToRGB() -> applyCorrection() -> applyGamma()

- `getColor()` samples the main texture (2D, 2D+blend deinterlace, or cubemap);
- `convertToRGB()` maps the sampled values into the RGB color space
  (and applies HDR tone mapping for HDR transfers) - the subject of this document;
- `applyCorrection()` applies user adjustments (brightness/saturation matrix, per-channel scale for de-anaglyph);
- `applyGamma()` applies the user gamma correction (`pow(color, 1/gamma)`).

The `convertToRGB()` part is selected in `StGLImageProgram::init()` by the color
model / range / matrix / transfer of the currently displayed textures.

Notation
--------

- Texture values arrive as floats normalized to [0; 1] - an 8-bit sample `v` is stored as
  `v / 255`, 9- and 10-bit samples are packed into 16-bit words and stored as `v / 65535`.
- `TheRangeBits` re-scales the stored value back into the "8-bit-like" [0; 1] domain:
  `Y' = Yraw * TheRangeBits` where `TheRangeBits` is 1.0 for 8-bit data,
  `65535 / 511` for 9-bit data and `65535 / 1023` for 10-bit data.
  The exact fractions `65535 / 511` and `65535 / 1023` are computed in C++
  (`StColorSpace::getRangeBits()`) - this scaling applies to luma AND chroma.
- Luma/chroma variables below (Y, U, V) denote these re-scaled values, unless explicitly said otherwise.

Uniform interface
-----------------

All YUV conversions share a single GLSL contract:

    uniform mat3 uYuvMatrix;  // rows of the 3x3 YUV -> RGB conversion matrix
    uniform vec4  uYuvParams; // (x) RangeBits, (y) luma scale, (z) luma offset, (w) chroma center

and a single expansion + multiply step inside `getYuvColor()`:

    aYuv.x = (aYuv.x * uYuvParams.x - uYuvParams.z) * uYuvParams.y;
    aYuv.y = aYuv.y * uYuvParams.x - uYuvParams.w;
    aYuv.z = aYuv.z * uYuvParams.x - uYuvParams.w;
    return uYuvMatrix * aYuv;

The uniforms are set by `StGLImageProgram::setYuvColorParams()` from the C++ tables:

- `uYuvParams = (getRangeBits(scale), getLumaScale(isLimited), getLumaOffset(isLimited), getChromaCenter())`;
- `uYuvMatrix` rows come from `StColorSpace::getYuvToRgbMatrix()`.

Upload convention: the matrix is passed to `glUniformMatrix3fv()` as a column-major array.
Combined with the GL column-major layout this yields the expected `uYuvMatrix * aYuv`
behavior (each output component is the dot product of the corresponding C++ row with the YUV vector).

Range expansion (limited vs full range)
---------------------------------------

**Full (JPEG/PC) range.** Luma spans [0; 1] as is; chroma is centered at 0.5:

    Y = Y' = Yraw * RangeBits;
    U = Uraw * RangeBits - 0.5;
    V = Vraw * RangeBits - 0.5;

**Limited (MPEG/TV) range.** 8-bit luma occupies codes 16..235 (219 of 255), chroma 16..240 (224 of 255):

    Y = (Y' - 16/255) * 255/219;
    U = U' - 0.5;
    V = V' - 0.5;

Unlike luma, chroma is *not* explicitly scaled by `255 / 224`;
instead the limited-range chroma gains of the conversion matrix (below) absorb this factor.
All constants are exact fractions computed in C++ and passed via `uYuvParams`
(the former baked shader used the rounded values 1.1643 / 0.0625 = 16/256;
the uniform path uses the exact 255/219 and 16/255).

The alpha channel of planar YUVA images is sampled as is (no range expansion).

YUV -> RGB matrix
-----------------

For a color space with luma weights Kr, Kb and `Kg = 1 - Kr - Kb` (Y = Kr*R + Kg*G + Kb*B),
the inverse mapping is

    R = Y + 2 * (1 - Kr) * V;
    B = Y + 2 * (1 - Kb) * U;
    G = Y - 2 * Kr * (1 - Kr) / Kg * V - 2 * Kb * (1 - Kb) / Kg * U;

Luma weights of the supported matrices (`StColorSpace::getYuvColorCoeffs()`):

| Matrix    | Kr     | Kb     | Kg     |
|-----------|--------|--------|--------|
| BT.601    | 0.299  | 0.114  | 0.587  |
| BT.709    | 0.2126 | 0.0722 | 0.7152 |
| BT.2020   | 0.2627 | 0.0593 | 0.6780 |

The full matrix rows are assembled in C++ by `StColorSpace::getYuvToRgbMatrix()`:
chroma gains `rGain = 2*(1-Kr)`, `bGain = 2*(1-Kb)`, `gGainU = -2*Kb*(1-Kb)/Kg`,
`gGainV = -2*Kr*(1-Kr)/Kg` are multiplied by `255 / 224` for limited range (`StColorSpace::getChromaGains()`),
and the rows are `(1, 0, rGainV)`, `(1, gGainU, gGainV)`, `(1, bGainU, 0)`.
The resulting coefficients (rounded for display here; C++ uses full precision):

| Matrix  | Range   | rGain    | gGainU    | gGainV    | bGain    |
|---------|---------|----------|-----------|-----------|----------|
| BT.601  | full    | 1.402    | -0.3441   | -0.7141   | 1.772    |
| BT.601  | limited | 1.5960   | -0.3918   | -0.8130   | 2.0172   |
| BT.709  | full    | 1.5748   | -0.1873   | -0.4681   | 1.8556   |
| BT.709  | limited | 1.7927   | -0.2132   | -0.5329   | 2.1124   |
| BT.2020 | full    | 1.4746   | -0.1646   | -0.5714   | 1.8814   |
| BT.2020 | limited | 1.6787   | -0.1873   | -0.6505   | 2.1417   |

Sampling layouts:

- *Planar YUV* - luma in the main texture, U and V in separate textures (uniforms `uTextureU`, `uTextureV`);
- *Planar YUVA* - same plus an alpha texture (`uTextureA`) mixed over a checkerboard background;
- *NV12 / NV21 (semi-planar)* - U and V interleaved in a single texture, read from its R and A components.

SDR output
----------

SDR conversions output the signal directly in display space (the shader chain applies no additional transfer function):
the YUV->RGB result is the value fed into color correction / gamma adjustment.
This implies the source signal is expected to be already encoded with the display gamma (2.2-ish),
which is the common convention for SDR video stored in 8/10-bit YUV.

HDR10 (PQ / SMPTE ST 2084) chain
--------------------------------

Applied for planar YUV, 10-bit, BT.2020 matrix with PQ transfer.
Steps after YUV->RGB:

1. **PQ inverse EOTF** - decodes the PQ signal `E'` in [0; 1] into linear light
   normalized so that 1.0 corresponds to 10000 cd/m2:

       Ym1 = E'^(1/m2);
       E   = max(Ym1 - c1, 0) / (c2 - c3 * Ym1);
       L   = E^(1/m1);        // 1.0 = 10000 cd/m2

   with the ST 2084 constants (exact rational values baked in GLSL):

       m1 = 2610 / 16384      =  0.1593017578125;
       m2 = 2523 / 4096 * 128 = 78.84375;
       c1 = 3424 / 4096       =  0.8359375;
       c2 = 2413 / 4096 * 32  = 18.8515625;
       c3 = 2392 / 4096 * 32  = 18.6875;

2. **Tone mapping** - extended Reinhard curve with white point (`toneMapToSdr()`, called with luminance scale 100.0):

       peak  = uHdrMaxLum > 0 ? uHdrMaxLum : 1000.0;  // cd/m2, user parameter
       c     = L * lumScale;      // L scaled into units of SDR white (100 cd/m2)
       W     = max(peak / 100.0, 1.0);
       out   = c * (c + W^2) / ((c + 1) * W^2);       // maps [0; W] -> [0; 1]

   `uHdrMaxLum` is the display peak luminance set by the application (shader fallback 1000.0 cd/m2).

3. **Gamut mapping** - linear-light BT.2020 -> BT.709 matrix multiplication (rows sum to 1.0, D65 white preserved):

        1.6605 -0.5876 -0.0728
       -0.1246  1.1329 -0.0083
       -0.0182 -0.1006  1.1187

   followed by `clamp()` into [0; 1].

4. **Gamma encode** - `pow(color, 1/2.2)`.

5. **Dither** - hash noise added to fight 8-bit banding of tone-mapped gradients:

       n = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453);
       color.rgb += (n - 0.5) / 255.0;

HLG (ARIB STD-B67) chain
------------------------

Applied for the same content class with HLG transfer.
Step 1 differs (inverse OETF + OOTF instead of PQ), the rest is identical.

1. **HLG inverse OETF** - scene linear from the HLG signal `E'`:

       E_s = E'^2 / 3                                 for E' <= 0.5;
       E_s = (exp((E' - c) / a) + b) / 12             for E' > 0.5;

   with the STD-B67 constants

       a = 0.17883277;
       b = 1 - 4 * a = 0.28466892;
       c = 0.5 - a * ln(1 - b) = 0.55991073;

   (the c formula follows from branch continuity at E' = 0.5).

2. **OOTF** - display gamma of the HLG reference system (gamma 1.2) applied
   around the BT.2020 luma axis `Ys = 0.2627*R + 0.6780*G + 0.0593*B`:

       L = E_s^1.2 * Ys^0.2 * 0.1;

   The factor 0.1 normalizes the HLG reference display (peak 1000 cd/m2) into
   the same "1.0 = 10000 cd/m2" units as the PQ chain.

3. Steps 2..5 of the PQ chain (tone map / gamut / gamma / dither) follow.

XYZ (Digital Cinema) conversion
-------------------------------

XYZ frames are assumed gamma 2.6-encoded (DCI convention). The conversion is (baked matrix, unchanged by the refactor):

    linear = pow(XYZ, 2.6);
    rgb    = M * linear;           // XYZ (D65) -> sRGB matrix
    out    = pow(rgb, 1 / 2.2);

with the XYZ->sRGB matrix

     3.2404542 -0.9692660  0.0556434
    -1.5371385  1.8760108 -0.2040259
    -0.4985314  0.0415560  1.0572252

User color correction
---------------------

Orthogonal to the color-space conversion, `applyCorrection()` multiplies the
converted color by a 4x4 matrix assembled as

    saturation(brightness(1.0)) scaled by the per-channel color scale,

- brightness multiplies the RGB diagonal by the user value (1.0 = identity);
- saturation rotates around the luminance axis (0.3086, 0.6094, 0.0820):
  1.0 = identity, 0.0 = gray scale;
- the per-channel scale supports de-anaglyph processing.

`applyGamma()` then applies `pow(color, 1/gamma)` with the user gamma value.

Output gamut (Display P3)
-------------------------

When the OpenGL window drawable is switched from sRGB to Display P3 (D65)
colorspace (`NSColorSpace` on macOS, `EGL_EXT_gl_colorspace_display_p3` on
Android), the framebuffer is interpreted with P3 primaries instead of sRGB.
Display P3 shares the sRGB transfer function, so only the primaries differ
and the content keeps its appearance after a primary change of linear light.

The shader stage `applyOutGamut()` sits between user color correction and
gamma adjustment (content-level adjustments stay defined on the source
signal; the output gamut is an output-encoding property):

    linear = pow(clamp(color.rgb, 0, 1), 2.2);
    color.rgb = pow(clamp(uOutGamut * linear, 0, 1), 1 / 2.2);

`uOutGamut` is the 3x3 linear-light sRGB -> Display P3 (D65) matrix
(`StColorSpace::getSrgbToP3Matrix()`, rows sum to 1.0, D65 white preserved):

     0.822462  0.177538  0.0
     0.033194  0.966806  0.0
     0.017083  0.072397  0.910520

The sRGB gamut is fully contained within Display P3, so in-gamut content
maps without clipping. The CPU reference helpers are
`StColorSpace::gamutSrgbToP3()` / `gamutP3ToSrgb()`; the inverse matrix is
`getP3ToSrgbMatrix()`. The 2.2 decode/encode exponents follow the same
convention as the HDR chain gamma (the SDR signal is treated as gamma 2.2
encoded; decode/encode cancel apart from the matrix, so no additional
transfer conversion is introduced).
