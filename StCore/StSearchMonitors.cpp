/**
 * StCore, window system independent C++ toolkit for writing OpenGL applications.
 * Copyright © 2009-2015 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#include <StCore/StSearchMonitors.h>

#include <StSettings/StSettings.h>
#include <StStrings/StLogger.h>
#include <StStrings/StStringStream.h>
#include <StThreads/StMutex.h>
#include <StThreads/StTimer.h>

#include <algorithm>
#include <cstring>

#ifdef _WIN32
    #include <setupapi.h>
#elif defined(__ANDROID__)
    //
#elif defined(ST_HAVE_WAYLAND)
    #include <wayland-client.h>
    #if defined(ST_WINDOW_BOTH)
        #include "StWinHandles.h"
        #include <X11/extensions/Xrandr.h>
    #endif
#elif defined(__linux__)
    #include "StWinHandles.h"
    #include <X11/extensions/Xrandr.h>
#endif

#if defined(__GNUC__) && !defined(__INTEL_COMPILER) && !defined(__clang__)
    #if (__GNUC__ > 8) || ((__GNUC__ == 8) && (__GNUC_MINOR__ >= 1))
        #pragma GCC diagnostic ignored "-Wcast-function-type"
    #endif
#endif

StSearchMonitors::StSearchMonitors()
: myIsUpdater(false) {
    myMonitors.reserve(2);
}

StSearchMonitors::~StSearchMonitors() {
    if(myIsUpdater) {
        registerUpdater(false);
    }
}

StMonitor& StSearchMonitors::operator[](const StPointI_t& thePoint) {
    for (size_t id = 0; id < myMonitors.size(); ++id) {
        if (myMonitors[id].getVRect().isPointIn(thePoint)) {
            return myMonitors[id];
        }
    }
    return myMonitors[0]; // return first anyway...
}

const StMonitor& StSearchMonitors::operator[](const StPointI_t& thePoint) const {
    for (size_t id = 0; id < myMonitors.size(); ++id) {
        if (myMonitors[id].getVRect().isPointIn(thePoint)) {
            return myMonitors[id];
        }
    }
    return myMonitors[0]; // return first anyway...
}

/**
 * Detect classic multimonitor configurations.
 */
void StSearchMonitors::findMonitorsBlind(const int rootX, const int rootY) {
    StRectI_t rect0;
    StRectI_t rect1;
    bool hasTwo = true;
    if(rootX == 3360 && rootY == 1200) {
        rect0.setValues(0,  1050,    0, 1680);
        rect1.setValues(0,  1200, 1680, 3280);
    } else if(rootX == 3200) {
        rect0.setValues(0, rootY,    0, 1600);
        rect1.setValues(0, rootY, 1600, 3200);
    } else if(rootX == 3360) {
        rect0.setValues(0, rootY,    0, 1680);
        rect1.setValues(0, rootY, 1680, 3360);
    } else if(rootX == 2560 && rootY == 1024) {
        rect0.setValues(0, rootY,    0, 1280);
        rect1.setValues(0, rootY, 1280, 2560);
    } else if(rootX == 3840) {
        rect0.setValues(0, rootY,    0, 1920);
        rect1.setValues(0, rootY, 1920, 3840);
    } else if(rootX == 5120) {
        rect0.setValues(0, rootY,    0, 2560),
        rect1.setValues(0, rootY, 2560, 5120);
    } else {
        hasTwo = false;
    }
    if(hasTwo) {
        // classic dual monitor configuration detected
        StMonitor stMon1;
        StMonitor stMon2;
        stMon1.setVRect(rect0); stMon1.setId(0);
        stMon2.setVRect(rect1); stMon2.setId(1);
        myMonitors.push_back(stMon1);
        myMonitors.push_back(stMon2);
    } else {
        // setup just one display
        StMonitor stMon;
        rect0.setValues(0, rootY, 0, rootX);
        stMon.setVRect(rect0);
        stMon.setId(0);
        myMonitors.push_back(stMon);
    }
}

#ifdef _WIN32

namespace {
/** Auxiliary tool to retieve monitor EDID information from Windows registry. */
class WinMonDevInfo {

        public:

    /** Main constructor. */
    WinMonDevInfo(std::vector<StEDIDParser>& theEdids)
    : myEdids(&theEdids), myDevInfoH(nullptr), myDevRegKeyH(nullptr) {
        const GUID GUID_CLASS_MONITOR =
          {0x4d36e96e, 0xe325, 0x11ce, 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18};
        myDevInfoH = SetupDiGetClassDevsExW(&GUID_CLASS_MONITOR,
                                            nullptr, nullptr,
                                            DIGCF_PRESENT, // DIGCF_ALLCLASSES
                                            nullptr, nullptr, nullptr);
        init();
    }

    /** Destructor. */
    ~WinMonDevInfo() {
        closeKey();
        destroyDevInfo();
    }

        private:

    /** Destroy iterator. */
    void destroyDevInfo() {
        if (myDevInfoH != nullptr)
            SetupDiDestroyDeviceInfoList(myDevInfoH);

        myDevInfoH = nullptr;
    }

    /** Close HKEY. */
    void closeKey() {
        if (myDevRegKeyH != nullptr && myDevRegKeyH != INVALID_HANDLE_VALUE)
            RegCloseKey(myDevRegKeyH);

        myDevRegKeyH = nullptr;
    }

    /** Fill in the list. */
    void init() {
        for (DWORD aDevIter = 0; myDevInfoH != nullptr; ++aDevIter) {
            if (!setupDiEnumDeviceInfo(aDevIter))
                continue;

            static const int NAME_SIZE = 128;
            DWORD   aNameLen = NAME_SIZE;
            wchar_t aName[NAME_SIZE] = {};
            BYTE  anEdidData[1024] = {};
            DWORD anEdidSize = (DWORD)sizeof(anEdidData);
            DWORD aType = 0;
            for (DWORD aKeyIter = 0;; ++aKeyIter) {
                LSTATUS aStatus = RegEnumValueW(myDevRegKeyH, aKeyIter,
                                                &aName[0], &aNameLen,
                                                nullptr, &aType,
                                                anEdidData, &anEdidSize);
                if (aStatus == ERROR_NO_MORE_ITEMS) {
                    break;
                } else if (aStatus == ERROR_SUCCESS && StString(aName).isEquals(stCString("EDID"))) {
                    StEDIDParser anEdid((unsigned char*)anEdidData, anEdidSize);
                    if (!anEdid.isValid()) {
                        ST_DEBUG_LOG("Skipped invalid EDID");
                        break;
                    }

                    myEdids->push_back(anEdid);
                    break;
                }
            }
        }
    }

    /** Read device info with specified index. */
    bool setupDiEnumDeviceInfo(DWORD theIndex) {
        closeKey();
        memset(&myDevInfoData, 0, sizeof(myDevInfoData));
        myDevInfoData.cbSize = sizeof(myDevInfoData);
        if (SetupDiEnumDeviceInfo(myDevInfoH, theIndex, &myDevInfoData)) {
            myDevRegKeyH = SetupDiOpenDevRegKey(myDevInfoH, &myDevInfoData,
                                                DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
            return myDevRegKeyH != nullptr && myDevRegKeyH != INVALID_HANDLE_VALUE;
        }
        if (GetLastError() == ERROR_NO_MORE_ITEMS)
            destroyDevInfo();

        return false;
    }

        private:

    std::vector<StEDIDParser>* myEdids;

    HDEVINFO myDevInfoH;
    HKEY     myDevRegKeyH;
    SP_DEVINFO_DATA myDevInfoData;

};
}

void StSearchMonitors::findMonitorsWinAPI() {
    std::vector<StEDIDParser> anEdidList;
    {
        WinMonDevInfo aWinEditReader(anEdidList);
    }

    int monCount = 0;

    // retrieve global scale factor (deprecated since Win 8.1)
    float aScale = 1.0f;
    HDC aDeskCtx = GetDC(nullptr);
    if (aDeskCtx != nullptr) {
        const int aDpiX = GetDeviceCaps(aDeskCtx, LOGPIXELSX);
        ReleaseDC(nullptr, aDeskCtx);
        aScale = float(aDpiX) / 96.0f; // 96 is 100% in Windows
    }

    // load HiDPI API for Win8.1+
    typedef HRESULT (WINAPI *GetDpiForMonitor_t)(HMONITOR theMon,
                                                 int      theDpiType, // MONITOR_DPI_TYPE
                                                 UINT*    theDpiX,
                                                 UINT*    theDpiY);
    //typedef HRESULT (WINAPI *GetScaleFactorForMonitor_t)(HMONITOR theMon, int* theScale);
    //typedef HRESULT (WINAPI *RegisterScaleChangeEvent_t)(HANDLE theEvent, DWORD_PTR* theCookie);
    //typedef HRESULT (WINAPI *UnregisterScaleChangeEvent_t)(DWORD_PTR theCookie);
    HMODULE aShcoreLib = GetModuleHandleW(L"Shcore");
    GetDpiForMonitor_t         aMonDpiFunc   = nullptr;
    //GetScaleFactorForMonitor_t aMonScaleFunc = nullptr;
    if (aShcoreLib != nullptr) {
        aMonDpiFunc   = (GetDpiForMonitor_t         )GetProcAddress(aShcoreLib, "GetDpiForMonitor");
        //aMonScaleFunc = (GetScaleFactorForMonitor_t )GetProcAddress(aShcoreLib, "GetScaleFactorForMonitor");
    }

    // collect system and monitor information, and display it using a message box
    DISPLAY_DEVICEW dispDevice; dispDevice.cb = sizeof(dispDevice);
    DWORD dev = 0;  // device index
    int monId = 1;  // monitor number, as used by Display Properties > Settings
    for(; EnumDisplayDevicesW(nullptr, dev, &dispDevice, 0); ++dev, ++monId) {
        if((dispDevice.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)) {
            // ignore virtual mirror displays
            continue;
        }
        // get information about the monitor attached to this display adapter;
        DISPLAY_DEVICEW ddMon; ZeroMemory(&ddMon, sizeof(ddMon)); ddMon.cb = sizeof(ddMon);
        DWORD devMon = 0;

        // please note that this enumeration may not return the correct monitor if multiple monitors
        // are attached; this is because not all display drivers return the ACTIVE flag for the monitor
        // that is actually active
        while(EnumDisplayDevicesW(dispDevice.DeviceName, devMon, &ddMon, 0)) {
            //$DISPLAY_DEVICE_ACTIVE = 0x00000001;
            if(ddMon.StateFlags & 0x00000001) {
                break;
            }
            ++devMon;
        }

        if(*ddMon.DeviceString == L'\0') {
            EnumDisplayDevicesW(dispDevice.DeviceName, 0, &ddMon, 0);
            if(*ddMon.DeviceString == L'\0') {
                lstrcpyW(ddMon.DeviceString, L"Default Monitor");
            }
        }

        // get information about the display's position and the current display mode
        DEVMODEW dm; ZeroMemory(&dm, sizeof(dm)); dm.dmSize = sizeof(dm);
        if(EnumDisplaySettingsExW(dispDevice.DeviceName, ENUM_CURRENT_SETTINGS, &dm, 0) == FALSE) {
            EnumDisplaySettingsExW(dispDevice.DeviceName, ENUM_REGISTRY_SETTINGS, &dm, 0);
        }

        // get the monitor handle and workspace
        HMONITOR hMonitor = nullptr;
        MONITORINFO monInfo; ZeroMemory(&monInfo, sizeof(monInfo)); monInfo.cbSize = sizeof(monInfo);
        if(dispDevice.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) {
            // display is enabled, only enabled displays have a monitor handle
            POINT pt = {dm.dmPosition.x, dm.dmPosition.y};
            hMonitor = MonitorFromPoint(pt, MONITOR_DEFAULTTONULL);
            if (hMonitor != nullptr) {
                GetMonitorInfo(hMonitor, &monInfo);
            }
        }

        if (hMonitor == nullptr) {
            continue;
        }
        StMonitor aMon;

        if (aMonDpiFunc != nullptr) {
            // theDpiType = MDT_Default = MDT_Effective_DPI = 0
            UINT aDpiX = 96;
            UINT aDpiY = 96;
            aMonDpiFunc(hMonitor, 0, &aDpiX, &aDpiY);
            aScale = float(aDpiX) / 96.0f; // 96 is 100% in Windows
            //int aScalePercents = 100;
            //aMonScaleFunc(hMonitor, &aScalePercents);
            //aScale = float(aScalePercents) * 0.01f;
        }
        aMon.setScale(aScale);

        // status flags: primary, disabled, removable
        bool isPrimary = false;
        if(!(dispDevice.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) {
            ///aMon.setDisabled(true);
        } else if(dispDevice.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) {
            isPrimary = true;
        }
        if(dispDevice.StateFlags & DISPLAY_DEVICE_REMOVABLE) {
            ///removable
        }

        StRectI_t stRect(monInfo.rcMonitor.top, monInfo.rcMonitor.bottom, monInfo.rcMonitor.left, monInfo.rcMonitor.right);
        aMon.setVRect(stRect);
        aMon.setId(monCount);
        aMon.setFreq((float )dm.dmDisplayFrequency);
        // TODO
        aMon.setFreqMax((float )dm.dmDisplayFrequency);

        // ddMon.DeviceString = "Plug and Play monitor"
        // ddMon.DeviceName = "\\.\DISPLAY2\Monitor0"
        aMon.setName(StString() + (*ddMon.DeviceName ? ddMon.DeviceName : dispDevice.DeviceName));

        // NOTE: we get wrong id here for second monitor on WinXP x64
        StString aPnpId;
        const stUtfWide_t* aStart = nullptr;
        for (StUtfWideIter anIter = StUtfWideIter(ddMon.DeviceID); *anIter != 0; ++anIter) {
            if(*anIter == stUtf32_t('\\')) {
                if (aStart == nullptr) {
                    aStart = anIter.getBufferNext();
                } else {
                    // PnPId is always ASCII chars
                    aPnpId = StString(aStart, size_t(anIter.getBufferHere() - aStart));
                    break;
                }
            }
        }
        if (aPnpId.isEmpty()) {
            aPnpId = StString(ddMon.DeviceID);
        }
        aMon.setPnPId(aPnpId);
        aMon.setGpuName(StString(dispDevice.DeviceString));
        for (size_t anEdidIter = 0; anEdidIter < anEdidList.size(); ++anEdidIter) {
            const StEDIDParser& anEdid = anEdidList[anEdidIter];
            if (anEdid.getPnPId() == aPnpId) {
                aMon.changeEdid() = anEdid;
                break;
            }
        }
        myMonitors.push_back(aMon);

        // make primary display first in our list
        if (isPrimary && monCount != 0) {
            const StMonitor aCopy = myMonitors.front();
            myMonitors.front() = myMonitors.back();
            myMonitors.front().setId(0);
            myMonitors.back()  = aCopy;
            myMonitors.back().setId(monCount);
        }
        ++monCount;
    }

    // group monitors by GPU
    for (size_t m = 1; m < myMonitors.size(); ++m) {
        if (myMonitors[m].getGpuName() != myMonitors.front().getGpuName()) {
            for (size_t mm = m + 1; mm < myMonitors.size(); ++mm) {
                if (myMonitors[mm].getGpuName() == myMonitors.front().getGpuName()) {
                    const StMonitor aCopy = myMonitors[m];
                    myMonitors[m] = myMonitors[mm];
                    myMonitors[m] .setId((int )m);
                    myMonitors[mm] = aCopy;
                    myMonitors[mm].setId((int )mm);
                }
            }
        }
    }
}
#endif // WinAPI

#if defined(__linux__) && !defined(__ANDROID__) && (!defined(ST_HAVE_WAYLAND) || defined(ST_WINDOW_BOTH))
bool StSearchMonitors::getXRootSize(int& theSizeX, int& theSizeY) {
    Display* aDisplay = XOpenDisplay(nullptr); // get first display on server from DISPLAY in env
    if (aDisplay == nullptr) {
        ST_ERROR_LOG("StSearchMonitors, X: could not open display");
        return false;
    }

    XWindowAttributes aWinAttr;
    XGetWindowAttributes(aDisplay, RootWindow(aDisplay, 0), &aWinAttr);
    theSizeX = aWinAttr.width;
    theSizeY = aWinAttr.height;
    XCloseDisplay(aDisplay);
    return (theSizeX > 0 && theSizeY > 0);
}

namespace {
    /**
     * Auxiliary function to retrieve EDID propetry.
     */
    static StEDIDParser readXPropertyEDID(Display* theDisplay,
                                          RROutput theOutput,
                                          Atom     theAtom) {
        unsigned char* aPropData      = nullptr;
        int            anActualFormat = 0;
        unsigned long  anItemsNb      = 0;
        unsigned long  aBytesAfter    = 0;
        Atom           anActualType   = (Atom )0;
        XRRGetOutputProperty(theDisplay, theOutput, theAtom,
                             0, 100, False, False,
                             AnyPropertyType,
                             &anActualType, &anActualFormat,
                             &anItemsNb, &aBytesAfter, &aPropData);

        StEDIDParser anEDID;
        if(anActualType == XA_INTEGER
        && anActualFormat == 8
        && (anItemsNb != 0 && (anItemsNb % 128 == 0))) {
            anEDID.init(aPropData, anItemsNb);
        }
        XFree(aPropData);
        return anEDID;
    }

    static constexpr int THE_XLIB_DEF_DPI = 96;
    static constexpr StCString THE_XFTDPI = stCString("Xft.dpi:");

    /**
     * Auxiliary function to retrieve Xft.dpi propetry.
     */
    static int readXftDpi(Display* theDisplay) {

        char* aXResMgr = XResourceManagerString(theDisplay);
        if (aXResMgr == nullptr) {
            return THE_XLIB_DEF_DPI;
        }

        const StString aFullStr(aXResMgr);
        const StHandle <StArrayList<StString> > aList = aFullStr.split(stUtf32_t('\n'));
        for (size_t anIter = 0; anIter < aList->size(); ++anIter) {
            const StString& anEntry = aList->getValue(anIter);
            if (!anEntry.isStartsWith(THE_XFTDPI)) {
                continue;
            }

            const StString aValueStr = anEntry.subString(THE_XFTDPI.Length, anEntry.Length);
            StCLocale aCLocale;
            const int aValue = (int )stStringToLong(aValueStr.toCString(), 10, aCLocale);
            return stMax(aValue, 72);
        }
        return THE_XLIB_DEF_DPI;
    }

}

void StSearchMonitors::findMonitorsXRandr() {
    Display* aDisplay = XOpenDisplay(nullptr); // get first display on server from DISPLAY in env
    if (aDisplay == nullptr) {
        ST_ERROR_LOG("StSearchMonitors, X: could not open display");
        return;
    }

    // read global DPI value
    const float aScale = float(readXftDpi(aDisplay)) / float(THE_XLIB_DEF_DPI);

    int anXRandrEvent(0), anXRandrError(0);
    int anXRandrMajor(0), anXRandrMinor(0);
    int isOK = XRRQueryExtension(aDisplay, &anXRandrEvent, &anXRandrError);
    if(!isOK) {
        XCloseDisplay(aDisplay);
        return;
    }
    ///X11DRV_expect_error(aDisplay, XRandRErrorHandler, nullptr); // TODO
    isOK = XRRQueryVersion(aDisplay, &anXRandrMajor, &anXRandrMinor);
    ///if (X11DRV_check_error()) { isOK = false; }
    if (!isOK || anXRandrMajor < 1 || (anXRandrMajor == 1 && anXRandrMinor < 2)) {
        XCloseDisplay(aDisplay);
        return;
    }

    Window aRootWin = RootWindow(aDisplay, 0);
    XRRScreenResources* aScrResources = nullptr;
    if (anXRandrMajor > 1 || (anXRandrMajor == 1 && anXRandrMinor >= 3)) {
        // for XRandr 1.3+; works much faster
        aScrResources = XRRGetScreenResourcesCurrent(aDisplay, aRootWin);
    } else {
        // for XRandr 1.2; works VERY slow (~0.8sec)!
        aScrResources = XRRGetScreenResources(aDisplay, aRootWin);
    }

#ifndef RR_PROPERTY_RANDR_EDID
    #define RR_PROPERTY_RANDR_EDID "EDID"
#endif
    Atom anAtomsEdid[] = {
        XInternAtom(aDisplay, RR_PROPERTY_RANDR_EDID,      False), // should be returned by all new drivers
        XInternAtom(aDisplay, "EDID_DATA",                 False), // returned by old and proprietary drivers
        XInternAtom(aDisplay, "XFree86_DDC_EDID1_RAWDATA", False), // outdated atom?
        0
    };

    for (int aCrtcId = 0; aCrtcId < aScrResources->ncrtc; ++aCrtcId) {
        StMonitor aMonitor;
        // CRTC is a CRT Controller (this is X terminology)
        XRRCrtcInfo* aCrtcInfo = XRRGetCrtcInfo(aDisplay, aScrResources, aScrResources->crtcs[aCrtcId]);
        if (aCrtcInfo->noutput == 0) {
            XRRFreeCrtcInfo(aCrtcInfo);
            continue;
        }

        // read virtual coordinates
        StRectI_t aRect(aCrtcInfo->y, aCrtcInfo->y + aCrtcInfo->height,
                        aCrtcInfo->x, aCrtcInfo->x + aCrtcInfo->width);
        aMonitor.setVRect(aRect);
        aMonitor.setId(aCrtcId);
        aMonitor.setScale(aScale);

        // detect active refresh rate
        for (int aModeIter = 0; aModeIter < aScrResources->nmode; ++aModeIter) {
            const XRRModeInfo& aMode = aScrResources->modes[aModeIter];
            if (aMode.id != aCrtcInfo->mode) {
                continue;
            } else if (aMode.hTotal == 0 || aMode.vTotal == 0) {
                break;
            }
            double aRate = std::floor(double(aMode.dotClock) / (double(aMode.hTotal) * double(aMode.vTotal)) + 0.5);
            aMonitor.setFreq(float(aRate));
            break;
        }

        RROutput anOutput = aCrtcInfo->outputs[0];
        XRROutputInfo* anOutputInfo = XRRGetOutputInfo(aDisplay, aScrResources, anOutput);

        // read EDID
        for (size_t anIter = 0; anAtomsEdid[anIter] != 0; ++anIter) {
            aMonitor.changeEdid() = readXPropertyEDID(aDisplay, anOutput, anAtomsEdid[anIter]);
            if (aMonitor.getEdid().isValid()) {
                break;
            }
        }

        if (aMonitor.getEdid().isValid()) {
            aMonitor.setPnPId(aMonitor.getEdid().getPnPId());
            aMonitor.setName(aMonitor.getEdid().getName());
        } else {
            aMonitor.setName(anOutputInfo->name);
            ST_ERROR_LOG("EDID from XRandr for Output #" + uint64_t(anOutput) + " ("+ aMonitor.getName() + ") is invalid!");
        }

        // detect max refresh rate
        double aMaxRate = 0.0;
        double aRate = 0.0;
        for (int aModeInOutputIter = 0; aModeInOutputIter < anOutputInfo->nmode; ++aModeInOutputIter) {
            RRMode aModeId = anOutputInfo->modes[aModeInOutputIter];
            for (int aModeIter = 0; aModeIter < aScrResources->nmode; ++aModeIter) {
                const XRRModeInfo& aMode = aScrResources->modes[aModeIter];
                if (aMode.id != aModeId) {
                    continue;
                }
                aRate = std::floor(double(aMode.dotClock) / (double(aMode.hTotal) * double(aMode.vTotal)) + 0.5);
                aMaxRate = stMax(aMaxRate, aRate);
            }
        }
        aMonitor.setFreqMax(float(aMaxRate));
        XRRFreeOutputInfo(anOutputInfo);

        XRRFreeCrtcInfo(aCrtcInfo);
        myMonitors.push_back(aMonitor);
    }

    XRRFreeScreenResources(aScrResources);
    XCloseDisplay(aDisplay);
}
#endif // __linux__

#if defined(__linux__) && defined(ST_HAVE_WAYLAND)
void StSearchMonitors::findMonitorsWayland() {
    wl_display* aDisplay = wl_display_connect(nullptr); // WAYLAND_DISPLAY environment variable
    if (aDisplay == nullptr) {
        ST_ERROR_LOG("StSearchMonitors, Wayland: could not connect to display server");
        return;
    }

    struct WlMonInfo {
        wl_output* Output = nullptr;
        int32_t    Scale  = 1;
        int32_t    PosX   = 0; //!< output position in global compositor space (logical)
        int32_t    PosY   = 0;
        int32_t    ModeW  = 0; //!< current mode size in buffer pixels (logical = Mode / Scale)
        int32_t    ModeH  = 0;
        int32_t    Freq   = 0; //!< refresh rate in millihertz
        StString   Name;
        StString   Desc;
    };
    struct WlMonInfoList {
        std::vector<WlMonInfo> List;

        static WlMonInfo* find(void* theData, wl_output* theOutput) {
            if (theData == nullptr) {
                return nullptr;
            }

            WlMonInfoList* aThis = (WlMonInfoList*)theData;
            for (WlMonInfo& anInfo : aThis->List) {
                if (anInfo.Output == theOutput) {
                    return &anInfo;
                }
            }
            return nullptr;
        }
    };

    static const wl_output_listener THE_WL_OUTPUT_LISTENER = {
        .geometry = [](void* theData, wl_output* theOutput, int32_t theX, int32_t theY,
                       int32_t , int32_t , int32_t ,
                       const char* , const char* , int32_t ) {
            if (WlMonInfo* anInfo = WlMonInfoList::find(theData, theOutput)) {
                anInfo->PosX = theX;
                anInfo->PosY = theY;
            }
        },
        .mode = [](void* theData, wl_output* theOutput, uint32_t theFlags,
                   int32_t theWidth, int32_t theHeight, int32_t theRefresh) {
            if ((theFlags & WL_OUTPUT_MODE_CURRENT) == 0) {
                return;
            }
            if (WlMonInfo* anInfo = WlMonInfoList::find(theData, theOutput)) {
                anInfo->ModeW = theWidth;
                anInfo->ModeH = theHeight;
                anInfo->Freq  = theRefresh;
            }
        },
        .done  = [](void* , wl_output* ) {},
        .scale = [](void* theData, wl_output* theOutput, int32_t theScale) {
            if (WlMonInfo* anInfo = WlMonInfoList::find(theData, theOutput)) {
                anInfo->Scale = theScale;
            }
        },
        .name = [](void* theData, wl_output* theOutput, const char* theName) {
            if (WlMonInfo* anInfo = WlMonInfoList::find(theData, theOutput)) {
                anInfo->Name = theName;
            }
        },
        .description = [](void* theData, wl_output* theOutput, const char* theDesc) {
            if (WlMonInfo* anInfo = WlMonInfoList::find(theData, theOutput)) {
                anInfo->Desc = theDesc;
            }
        },
    };
    static const wl_registry_listener THE_WL_REGISTRY_LISTENER = {
        .global = [](void* theData,
                     wl_registry* theRegistry,
                     uint32_t     theId,
                     const char*  theInterface,
                     uint32_t     theVersion) {
            if (::strcmp(theInterface, "wl_output") != 0) {
                return;
            }
            WlMonInfoList* anInfos = (WlMonInfoList* )theData;
            WlMonInfo anInfo = {};
            anInfo.Output = (wl_output* )wl_registry_bind(theRegistry, theId, &wl_output_interface,
                                                          std::min(theVersion, (uint32_t )WL_OUTPUT_NAME_SINCE_VERSION));
            if (anInfo.Output == nullptr) {
                return;
            }
            wl_output_add_listener(anInfo.Output, &THE_WL_OUTPUT_LISTENER, anInfos);
            anInfos->List.push_back(anInfo);
        },
        .global_remove = [](void* , wl_registry* , uint32_t ) {},
    };

    WlMonInfoList aMonInfos;

    wl_registry* aRegistry = wl_display_get_registry(aDisplay);
    wl_registry_add_listener(aRegistry, &THE_WL_REGISTRY_LISTENER, &aMonInfos);
    wl_display_roundtrip(aDisplay); // dispatch registry events and bind outputs
    wl_display_roundtrip(aDisplay); // dispatch outputs' geometry / mode / scale / name
    wl_registry_destroy(aRegistry);

    int32_t aMonId = 0;
    for (const WlMonInfo& anInfo : aMonInfos.List) {
        const int32_t aScale = std::max(anInfo.Scale, 1);
        if (anInfo.ModeW <= 0 || anInfo.ModeH <= 0) {
            continue;
        }
        StMonitor aMonitor;
        StRectI_t aRect(anInfo.PosY, anInfo.PosY + anInfo.ModeH / aScale,
                        anInfo.PosX, anInfo.PosX + anInfo.ModeW / aScale);
        aMonitor.setVRect(aRect);
        aMonitor.setId(aMonId++);
        aMonitor.setScale(float(aScale));
        if (anInfo.Freq > 0) {
            aMonitor.setFreq   (float(anInfo.Freq) / 1000.0f);
            aMonitor.setFreqMax(float(anInfo.Freq) / 1000.0f);
        }
        if (!anInfo.Name.isEmpty()) {
            if (!anInfo.Desc.isEmpty()) {
                aMonitor.setName(anInfo.Desc + " [" + anInfo.Name + "]");
            } else {
                aMonitor.setName(anInfo.Name);
            }
        } else if (!anInfo.Desc.isEmpty()) {
            aMonitor.setName(anInfo.Desc);
        } else {
            aMonitor.setName(StString("Wayland output"));
        }
        myMonitors.push_back(aMonitor);
    }

    wl_display_disconnect(aDisplay);
}
#endif // __linux__ && ST_HAVE_WAYLAND

void StSearchMonitors::listEDID(std::vector<StEDIDParser>& theEdids) {
    theEdids.clear();
#if defined(_WIN32)
    WinMonDevInfo aWinEditReader(theEdids);
    if (!theEdids.empty())
        return;
#endif
}

namespace {

    static StMutex          THE_MON_MUTEX;
    static StSearchMonitors THE_MONS_CACHED;
    static int              THE_MON_NB_UPDATERS = 0;
    static int              THE_MON_WAIT_TO_UPDATE = 0;
#if !defined(__ANDROID__)
    static bool             THE_MON_IS_FIRST_CALL = true;
#endif
#if defined(ST_WINDOW_BOTH)
    static StWinBackend     THE_MON_BACKEND_HINT = ST_WIN_BACKEND_AUTO;
#endif

}

void StSearchMonitors::initGlobal() {
    myMonitors.clear();
    initFromSystem();
#if !defined(__ANDROID__)
    initFromConfig();
#endif
}

#if defined(ST_WINDOW_BOTH)
void StSearchMonitors::setBackendHint(const StWinBackend theBackend) {
    StMutexAuto aLock(THE_MON_MUTEX);
    if (THE_MON_BACKEND_HINT == theBackend) {
        return;
    }
    THE_MON_BACKEND_HINT = theBackend;
    THE_MONS_CACHED.initGlobal(); // re-enumerate displays to follow the new backend
#if !defined(__ANDROID__)
    THE_MON_IS_FIRST_CALL = false; // cache has been just re-enumerated - no need to repeat within init()
#endif
}
#endif

#if defined(__ANDROID__)
void StSearchMonitors::setupGlobalDisplay(const StMonitor& theDisplay) {
    StMutexAuto aLock(THE_MON_MUTEX);
    THE_MONS_CACHED.myMonitors.clear();
    THE_MONS_CACHED.myMonitors.push_back(theDisplay);
}
#endif

void StSearchMonitors::registerUpdater(const bool theIsUpdater) {
    if(myIsUpdater == theIsUpdater) {
        return;
    }
    myIsUpdater = theIsUpdater;

    StMutexAuto aLock(THE_MON_MUTEX);
    if(myIsUpdater) {
        ++THE_MON_NB_UPDATERS;
        THE_MON_WAIT_TO_UPDATE = 0;
    } else {
        --THE_MON_NB_UPDATERS;
        THE_MON_WAIT_TO_UPDATE = 0;
    }
}

void StSearchMonitors::init(const bool theForced) {
    myMonitors.clear();
    StMutexAuto aLock(THE_MON_MUTEX);
#if !defined(__ANDROID__)
    bool toUpdate = THE_MON_IS_FIRST_CALL;
    if(theForced && myIsUpdater) {
        ++THE_MON_WAIT_TO_UPDATE;
        if(THE_MON_WAIT_TO_UPDATE == 1) {
            // update within first listener in queue
            toUpdate = true;
        }
        if(THE_MON_WAIT_TO_UPDATE == THE_MON_NB_UPDATERS) {
            // all listeners received update event from system - reset counter
            THE_MON_WAIT_TO_UPDATE = 0;
        }
    }
    if(toUpdate) {
        THE_MONS_CACHED.initGlobal();
        THE_MON_IS_FIRST_CALL = false;
    }
#else
    (void)theForced;
#endif

    myMonitors = THE_MONS_CACHED.myMonitors;
}

static void readMonitor(const StString& thePrefix,
                        StSettings&     theConfig,
                        StMonitor&      theMon) {
    // read/override monitor properties
    const StString aRectKey  = thePrefix + stCString(".rect");
    const StString aScaleKey = thePrefix + stCString(".scale");
    theConfig.loadInt32Rect(aRectKey, theMon.changeVRect());

    float aScale = 1.0f;
    if(theConfig.loadFloat(aScaleKey, aScale)) {
        theMon.setScale(aScale);
    }
}

void StSearchMonitors::initFromConfig() {
    const StString ST_GLOBAL_SETTINGS_GROUP("sview");
    const StString ST_GLOBAL_SETTINGS_MONITORS("monitors");

    StSettings aGlobalSettings(std::make_shared<StResourceManager>(), ST_GLOBAL_SETTINGS_GROUP);
    StMonitor aMonDummy;
    for (size_t aParamIter = 0; aParamIter < 256; ++aParamIter) {
        const StString aPrefix     = ST_GLOBAL_SETTINGS_MONITORS + stCString(".") + aParamIter;
        const StString anActiveKey = aPrefix + stCString(".active");
        bool isActive = false;
        aGlobalSettings.loadBool(anActiveKey, isActive);
        if (!isActive) {
            break;
        }

        // read monitor(s) identifier
        const StString anIdKey   = aPrefix + stCString(".id");
        const StString aPnpIdKey = aPrefix + stCString(".pnpid");
        int32_t  aMonId = -1;
        StString aPnpId;
        aGlobalSettings.loadInt32 (anIdKey,   aMonId);
        aGlobalSettings.loadString(aPnpIdKey, aPnpId);
        if (aPnpId.getLength() == 7) {
            for (size_t aMonIter = 0; aMonIter < myMonitors.size(); ++aMonIter) {
                StMonitor& aMon = myMonitors[aMonIter];
                if (aMon.getPnPId() == aPnpId) {
                    readMonitor(aPrefix, aGlobalSettings, aMon);
                }
            }
        } else if (aMonId >= 0) {
            for (int aMonAddIter = (int )myMonitors.size(); aMonAddIter <= aMonId; ++aMonAddIter) {
                aMonDummy.setId(aMonAddIter);
                myMonitors.push_back(aMonDummy);
            }
            readMonitor(aPrefix, aGlobalSettings, myMonitors[(size_t )aMonId]);
        }
    }

    // save sample configuration to simplify manual edition
    const StString anActiveKey = ST_GLOBAL_SETTINGS_MONITORS + stCString(".999.active");
    bool isActive = false;
    if (aGlobalSettings.loadBool(anActiveKey, isActive)) {
        return;
    }

    aGlobalSettings.saveBool     (anActiveKey, false);
    aGlobalSettings.saveInt32    (ST_GLOBAL_SETTINGS_MONITORS + stCString(".999.id"),    999);
    aGlobalSettings.saveString   (ST_GLOBAL_SETTINGS_MONITORS + stCString(".999.pnpid"), "PNP0000");
    aGlobalSettings.saveInt32Rect(ST_GLOBAL_SETTINGS_MONITORS + stCString(".999.rect"),  StRect<int32_t>(0, 1080, 0, 1920));
    aGlobalSettings.saveFloat    (ST_GLOBAL_SETTINGS_MONITORS + stCString(".999.scale"), 1.2f);
}

void StSearchMonitors::initFromSystem() {
    myMonitors.clear();
#ifdef _WIN32
    findMonitorsWinAPI();
#elif defined(__APPLE__)
    findMonitorsCocoa();
#elif defined(__ANDROID__)
    findMonitorsBlind(1280, 720);
#elif defined(ST_HAVE_WAYLAND)
#if defined(ST_WINDOW_BOTH)
    if (THE_MON_BACKEND_HINT == ST_WIN_BACKEND_WAYLAND) {
        findMonitorsWayland();
    } else {
        findMonitorsXRandr(); // X11 is a default preference within both-backends build
    }
    if (myMonitors.empty()) {
        // the preferred backend has no display server - fallback to the other one
        if (THE_MON_BACKEND_HINT == ST_WIN_BACKEND_WAYLAND) {
            findMonitorsXRandr();
        } else {
            findMonitorsWayland();
        }
    }
#else
    findMonitorsWayland();
#endif
    if (myMonitors.empty()) {
        findMonitorsBlind(800, 800);
    }
#elif defined(__linux__)
    findMonitorsXRandr();
    if (myMonitors.empty()) {
        int aRootX(0), aRootY(0);
        if (!getXRootSize(aRootX, aRootY)) {
            ST_DEBUG_ASSERT(aRootX > 0 && aRootY > 0);
            aRootX = aRootY = 800;
        }
        findMonitorsBlind(aRootX, aRootY);
    }
#endif
}
