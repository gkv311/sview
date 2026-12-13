/**
 * Copyright © 2014-2016 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#include <StThreads/StResourceManager.h>

#include <StThreads/StProcess.h>
#include <StFile/StFolder.h>
#include <StStrings/StLogger.h>

#include <limits>
#ifdef max
    #undef max
#endif

#if defined(_WIN32)
  #include <shlobj.h>
#elif defined(__ANDROID__)

#include <android/asset_manager.h>
#include <android/configuration.h>

/**
 * File resource.
 */
class StAssetResource : public StResource {

        public:

    /**
     * Default constructor.
     */
    ST_LOCAL StAssetResource(const StString& theName,
                             const StString& thePath,
                             AAsset*         theAsset)
    : StResource(theName, thePath),
      myAsset(theAsset) {
        //
    }

    /**
     * Destructor.
     */
    ST_LOCAL virtual ~StAssetResource() {
        if(myAsset != NULL) {
            AAsset_close(myAsset);
        }
    }

    /**
     * This is NOT a file.
     */
    ST_LOCAL virtual bool isFile() const { return false; }

    /**
     * Read file content.
     */
    ST_LOCAL virtual bool read() {
        if(myData != NULL) {
            return true;
        } else if(myAsset == NULL) {
            return false;
        }

        myData = (uint8_t* )AAsset_getBuffer(myAsset);
        mySize = AAsset_getLength(myAsset);
        return myData != NULL;
    }

        protected:

    AAsset* myAsset; //!< handle to asset

};

#endif

StResourceManager::StResourceManager(const StString& theAppName)
: myAppName(theAppName),
  myUserHomeFolder(StProcess::getEnv(StString("HOME"))),
  myResFolder(StProcess::getStShareFolder()),
  myLang("en") {
#if !defined(__ANDROID__)
    myFolders[FolderId_Documents] = myUserHomeFolder;
#endif
    myUserHomeFolder += SYS_FS_SPLITTER;
#if defined(_WIN32)
    StString anAppDataLocal, anAppDataLocalLow, anAppDataRoam;
    wchar_t* aPath = NULL;
    if(::SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, NULL, &aPath) == S_OK) {
        anAppDataLocal.fromUnicode(aPath);
        ::CoTaskMemFree(aPath);
    }
    if(::SHGetKnownFolderPath(FOLDERID_LocalAppDataLow, 0, NULL, &aPath) == S_OK) {
        anAppDataLocalLow.fromUnicode(aPath);
        ::CoTaskMemFree(aPath);
    }
    if(::SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, NULL, &aPath) == S_OK) {
        anAppDataRoam.fromUnicode(aPath);
        ::CoTaskMemFree(aPath);
    }
    if(::SHGetKnownFolderPath(FOLDERID_Documents, 0, NULL, &aPath) == S_OK) {
        myUserHomeFolder.fromUnicode(aPath);
        myFolders[FolderId_Documents] = myUserHomeFolder;
        myUserHomeFolder += "\\";
        ::CoTaskMemFree(aPath);
    }

    if(::SHGetKnownFolderPath(FOLDERID_Downloads, 0, NULL, &aPath) == S_OK) {
        myFolders[FolderId_Downloads].fromUnicode(aPath);
        ::CoTaskMemFree(aPath);
    }
    if(::SHGetKnownFolderPath(FOLDERID_Pictures, 0, NULL, &aPath) == S_OK) {
        myFolders[FolderId_Pictures].fromUnicode(aPath);
        ::CoTaskMemFree(aPath);
    }
    if(::SHGetKnownFolderPath(FOLDERID_Music, 0, NULL, &aPath) == S_OK) {
        myFolders[FolderId_Music].fromUnicode(aPath);
        ::CoTaskMemFree(aPath);
    }
    if(::SHGetKnownFolderPath(FOLDERID_Videos, 0, NULL, &aPath) == S_OK) {
        myFolders[FolderId_Videos].fromUnicode(aPath);
        ::CoTaskMemFree(aPath);
    }

    StString anAppData;
    if(!anAppDataLocal.isEmpty()) {
        anAppData = anAppDataLocal + "/"  + myAppName + "/";
        if(!StFolder::createFolder(anAppData)) {
            anAppData.clear();
        }
    }
    if(anAppData.isEmpty() && !anAppDataLocalLow.isEmpty()) {
        anAppData = anAppDataLocalLow + "/"  + myAppName + "/";
        if(!StFolder::createFolder(anAppData)) {
            //anAppData.clear();
        }
    }
    if(!anAppData.isEmpty()) {
        myUserDataFolder = anAppData + "share/";
        mySettingsFolder = anAppData + "config/";
        myCacheFolder    = anAppData + "cache/";
    }
#elif defined(__APPLE__)
    // OS X
    myUserDataFolder = myUserHomeFolder + "Library/Application Support/" + myAppName + "/";
    mySettingsFolder = myUserHomeFolder + "Library/Preferences/"         + myAppName + "/";
    myCacheFolder    = myUserHomeFolder + "Library/Caches/"              + myAppName + "/";

    myFolders[FolderId_Downloads] = myUserHomeFolder + "Downloads";
    myFolders[FolderId_Pictures]  = myUserHomeFolder + "Pictures";
    myFolders[FolderId_Music]     = myUserHomeFolder + "Music";
    myFolders[FolderId_Videos]    = myUserHomeFolder + "Movies";

    // make sure parent paths are also exist (on broken home)
    StFolder::createFolder(myUserHomeFolder + "Library");
    StFolder::createFolder(myUserHomeFolder + "Library/Application Support");
    StFolder::createFolder(myUserHomeFolder + "Library/Preferences");
    StFolder::createFolder(myUserHomeFolder + "Library/Caches");
#else
    // Linux world
    myUserDataFolder = StProcess::getEnv(StString("XDG_DATA_HOME"));
    if(myUserDataFolder.isEmpty()) {
        myUserDataFolder = myUserHomeFolder + ".local/share";
        StFolder::createFolder(myUserHomeFolder + ".local");
        StFolder::createFolder(myUserDataFolder);
    }
    myUserDataFolder = myUserDataFolder + "/" + myAppName + "/";

    mySettingsFolder = StProcess::getEnv(StString("XDG_CONFIG_HOME"));
    if(mySettingsFolder.isEmpty()) {
        mySettingsFolder = myUserHomeFolder + ".config";
        StFolder::createFolder(mySettingsFolder);
    }
    mySettingsFolder = mySettingsFolder + "/" + myAppName + "/";

    myCacheFolder = StProcess::getEnv(StString("XDG_CACHE_HOME"));
    if(myCacheFolder.isEmpty()) {
        myCacheFolder = myUserHomeFolder + ".cache";
        StFolder::createFolder(myCacheFolder);
    }
    myCacheFolder = myCacheFolder + "/" + myAppName + "/";

    myFolders[FolderId_Downloads] = myUserHomeFolder + "Downloads";
    myFolders[FolderId_Pictures]  = myUserHomeFolder + "Pictures";
    myFolders[FolderId_Music]     = myUserHomeFolder + "Music";
    myFolders[FolderId_Videos]    = myUserHomeFolder + "Videos";
#endif

    StFolder::createFolder(myUserDataFolder);
    StFolder::createFolder(mySettingsFolder);
    StFolder::createFolder(myCacheFolder);

#if !defined(__ANDROID__)
    // it seems handling "LANGUAGE" would be enough
    for (const char* aVarIter : {"LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"}) {
        StString aVal = StProcess::getEnv(StString(aVarIter));
        if (aVal.isEmpty()) {
            continue;
        }

        // LANGUAGE can be colon-separated (e.g., "ru:en"), take the first
        StUtf8Iter aColon = aVal.findFirst(':');
        if (*aColon != 0) {
            aVal = aVal.subString(0, *aColon);
        }
        aVal = aVal.lowerCased();

        // could be something like "en_US.UTF-8" or "ru"
        if (aVal.isStartsWith(stCString("ru"))) {
            myLang = "ru";
        } else if(aVal.isStartsWith(stCString("es"))) {
            myLang = "es";
        } else if(aVal.isStartsWith(stCString("fr"))) {
            myLang = "fr";
        } else if(aVal.isStartsWith(stCString("de"))) {
            myLang = "de";
        } else if(aVal.isStartsWith(stCString("ko"))) {
            myLang = "ko";
        } else if(aVal.isStartsWith(stCString("zh_tw"))) {
            myLang = "zh-tw";
        } else if(aVal.isStartsWith(stCString("zh"))) {
            myLang = "zh";
        } else if(aVal.isStartsWith(stCString("cs"))) {
            myLang = "cs";
        } else {
            continue;
        }
        break;
    }
#endif
}

#if defined(__ANDROID__)
StResourceManager::StResourceManager(AAssetManager*  theAssetMgr,
                                     const StString& theAppName)
: myAppName(theAppName),
  myResFolder(StProcess::getStShareFolder()),
  myLang("en"),
  myAssetMgr(theAssetMgr) {
    const StString aRootInt = "/data/data/";
    const StString aRootExt = "/sdcard/Android/data/";
    const StString aRoot    = StFolder::isFolder(aRootExt) ? aRootExt : aRootInt;

    myUserDataFolder = aRoot + theAppName + "/databases/";
    mySettingsFolder = aRoot + theAppName + "/shared_prefs/";
    myCacheFolder    = aRoot + theAppName + "/cache/";

    // create folders when needed
    StFolder::createFolder(aRoot + theAppName);
    StFolder::createFolder(myUserDataFolder);
    StFolder::createFolder(mySettingsFolder);
    StFolder::createFolder(myCacheFolder);

    if(myAssetMgr == NULL) {
        return;
    }

    AConfiguration* aConfig = AConfiguration_new();
    AConfiguration_fromAssetManager(aConfig, myAssetMgr);
    char aLang[3], aCountry[3];
    AConfiguration_getLanguage(aConfig, aLang);
    AConfiguration_getCountry (aConfig, aCountry);
    aLang[2]    = '\0';
    aCountry[2] = '\0';
    myLang = aLang;
    AConfiguration_delete(aConfig);
}
#endif

StResourceManager::~StResourceManager() {
    //
}

bool StResourceManager::isResourceExist(const StString& theName) const {
    const StString aPath = myResFolder + theName;
    if(StFileNode::isFileExists(aPath)) {
        return true;
    }
#if defined(__ANDROID__)
    if(myAssetMgr != NULL) {
        AAsset* anAsset = AAssetManager_open(myAssetMgr, aPath.toCString(), AASSET_MODE_UNKNOWN);
        if(anAsset != NULL) {
            AAsset_close(anAsset);
            return true;
        }
    }
#endif
    return false;
}

std::shared_ptr<StResource> StResourceManager::getResource(const StString& theName) const {
    const StString aPath = myResFolder + theName;
    if (StFileNode::isFileExists(aPath)) {
        return std::make_shared<StFileResource>(theName, aPath);
    }
#if defined(__ANDROID__)
    if(myAssetMgr != NULL) {
        AAsset* anAsset = AAssetManager_open(myAssetMgr, aPath.toCString(), AASSET_MODE_UNKNOWN);
        if (anAsset != nullptr) {
            return std::make_shared<StAssetResource>(theName, aPath, anAsset);
        }
    }
#endif
    return std::shared_ptr<StResource>();
}

void StResourceManager::listSubFolders(const StString&        theFolder,
                                       std::vector<StString>& theSubFolders) const {
    const StString aPath = myResFolder + theFolder;
    StFolder aFileDir(aPath);
    std::vector<StString> anExtensions;
    aFileDir.init(anExtensions, 1, true);
    for(size_t aNodeId = 0; aNodeId < aFileDir.size(); ++aNodeId) {
        const StFileNode* aFileNode = aFileDir.getValue(aNodeId);
        if(aFileNode->isFolder()) {
            theSubFolders.push_back(aFileNode->getSubPath());
        }
    }
    if(aFileDir.size() != 0) {
        return;
    }
}

int StResourceManager::openFileDescriptor(const StString& thePath) const {
    (void )thePath;
    return -1;
}

StResource::StResource(const StString& theName,
                       const StString& thePath)
: myName(theName),
  myPath(thePath),
  myData(NULL),
  mySize(0) {
    //
}

StResource::~StResource() {
    //
}

StFileResource::StFileResource(const StString& theName,
                               const StString& thePath)
: StResource(theName, thePath) {
    //
}

StFileResource::~StFileResource() {
    //
}

bool StFileResource::read() {
    if(myData != NULL) {
        return true;
    } else if(!myFile.readFile(myPath)) {
        return false;
    } else if(myFile.getSize() > size_t(std::numeric_limits<int>::max())) {
        return false;
    }

    myData = myFile.getBuffer();
    mySize = (int )myFile.getSize();
    return true;
}
