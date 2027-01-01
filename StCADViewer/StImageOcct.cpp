/**
 * This source is a part of sView program.
 *
 * Copyright © Kirill Gavrilov, 2026
 */

#include "StImageOcct.h"

StImageOcct::StImageOcct() {
    //
}

StImageOcct::~StImageOcct() {
    //
}

void StImageOcct::Clear() {
    Image_PixMap::Clear();
    myStImage.reset();
}

bool StImageOcct::Load(const StString& theFileName,
                       const StMIME& theMime,
                       uint8_t* theDataPtr, int theDataSize) {
    Clear();

    const StImageFile::ImageType anImgType = StImageFile::guessImageType(theFileName, theMime);
    std::shared_ptr<StImageFile> anStImage = StImageFile::create(StImageFile::ST_LIBAV, anImgType);
    if (anStImage.get() == nullptr) {
        return false;
    }

    if (!anStImage->loadExtra(theFileName, anImgType, theDataPtr, theDataSize, true)) {
        return false;
    }

    SetTopDown(true);
    Image_Format aFormat = Image_Format_UNKNOWN;
    switch (anStImage->getPlane().getFormat()) {
        case StImagePlane::ImgBGR:   aFormat = Image_Format_BGR;   break;
        case StImagePlane::ImgBGR32: aFormat = Image_Format_BGR32; break;
        case StImagePlane::ImgRGB:   aFormat = Image_Format_RGB;   break;
        case StImagePlane::ImgRGB32: aFormat = Image_Format_RGB32; break;
        case StImagePlane::ImgBGRA:  aFormat = Image_Format_BGRA;  break;
        case StImagePlane::ImgRGBA:  aFormat = Image_Format_RGBA;  break;
        case StImagePlane::ImgBGRF:  aFormat = Image_Format_BGRF;  break;
        case StImagePlane::ImgRGBF:  aFormat = Image_Format_RGBF;  break;
        case StImagePlane::ImgBGRAF: aFormat = Image_Format_BGRAF; break;
        case StImagePlane::ImgRGBAF: aFormat = Image_Format_RGBAF; break;
        case StImagePlane::ImgGray:  aFormat = Image_Format_Gray;  break;
        case StImagePlane::ImgGrayF: aFormat = Image_Format_GrayF; break;
        default: {
            Clear();
            return false;
        }
    }

    if (!Image_PixMap::InitWrapper(aFormat, anStImage->changePlane().changeData(), anStImage->getSizeX(), anStImage->getSizeY(), anStImage->getPlane().getSizeRowBytes())) {
        return false;
    }

    myStImage = anStImage;
    return true;
}
