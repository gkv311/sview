/**
 * This source is a part of sView program.
 *
 * Copyright © Kirill Gavrilov, 2011-2026
 */

#include "StAssetImportGltf.h"

#ifdef ST_HAVE_STCONFIG
    #include <stconfig.conf>
#endif

#include "StCADLoader.h"
#include "StCADPluginInfo.h"
#include "StAssetPresentation.h"
#include "StAssetImportShape.h"
#include "StAssetNodeIterator.h"

#include <StStrings/StLangMap.h>
#include <StFile/StRawFile.h>

const StString StCADLoader::ST_CAD_MIME_STRING(ST_CAD_PLUGIN_MIME_CHAR);
const StMIMEList StCADLoader::ST_CAD_MIME_LIST(StCADLoader::ST_CAD_MIME_STRING);
const std::vector<StString> StCADLoader::ST_CAD_EXTENSIONS_LIST(StCADLoader::ST_CAD_MIME_LIST.getExtensionsList());

StCADLoader::StCADLoader(const std::shared_ptr<StLangMap>&  theLangMap,
                         const std::shared_ptr<StPlayList>& thePlayList,
                         const bool theToStartThread)
: myLangMap(theLangMap),
  myPlayList(thePlayList),
  myEvLoadNext(false),
  myDefaultMat(Graphic3d_NOM_SILVER),
  myIsLoaded(false),
  myToQuit(false) {
    myPlayList->setExtensions(ST_CAD_EXTENSIONS_LIST);
    if (theToStartThread) {
        myThread = std::make_shared<StThread>(threadFunction, (void* )this);
    }
}

StCADLoader::~StCADLoader() {
    myToQuit = true;
    myEvLoadNext.set(); // stop the thread
    myThread->wait();
    myThread.reset();
    ///ST_DEBUG_LOG_AT("Destructor done");
}

bool StCADLoader::loadModel(const std::shared_ptr<StFileNode>& theSource) {
    const StMIME stMIMEType = theSource->getMIME();
    const StString aFileToLoadPath = theSource->getPath();
    const StString anExt = !stMIMEType.isEmpty() ? stMIMEType.getExtension() : StFileNode::getExtension(aFileToLoadPath);
    bool isGltf = false;
    StAssetImportShape::FileFormat aShapeFormat = StAssetImportShape::FileFormat_UNKNOWN;
    {
      StRawFile aRawFile;
      if(aRawFile.readFile(aFileToLoadPath, -1, 2048)) {
          aShapeFormat = StAssetImportShape::probeFormatFromHeader((const char* )aRawFile.getBuffer(), anExt);
      }
      isGltf = StAssetImportGltf::probeFormatFromHeader((const char* )aRawFile.getBuffer(), anExt);
    }

    myDoc = new StAssetDocument();
    bool isRead = false;
    if(isGltf) {
        StAssetImportGltf aReader;
        aReader.signals.onError.connect(this, &StCADLoader::doOnErrorRedirect);
        isRead = aReader.load(myDoc, aFileToLoadPath);
    } else {
        StAssetImportShape aReader;
        aReader.signals.onError.connect(this, &StCADLoader::doOnErrorRedirect);
        isRead = aReader.load(myDoc, aFileToLoadPath, aShapeFormat);
    }

    NCollection_Sequence<Handle(AIS_InteractiveObject)> aPrsList;
    if(isRead) {
        Handle(StAssetPresentation) aShapePrs = new StAssetPresentation();
        for(StAssetNodeIterator aMeshNodeIter(myDoc, StDocNodeType_Mesh); aMeshNodeIter.more(); aMeshNodeIter.next()) {
            Handle(StDocMeshNode) aMeshNode = Handle(StDocMeshNode)::DownCast(aMeshNodeIter.value());
            aShapePrs->AddMeshNode(aMeshNode, aMeshNodeIter.location());
        }
        aPrsList.Append(aShapePrs);
    }

    // setup new output shape
    myResultLock.lock();
        const bool isEmpty = aPrsList.IsEmpty();
        myPrsList.Assign(aPrsList);
        aPrsList.Clear();
        myIsLoaded = true;
    myResultLock.unlock();
    return !isEmpty;
}

bool StCADLoader::getNextDoc(NCollection_Sequence<Handle(AIS_InteractiveObject)>& thePrsList,
                             Handle(StAssetDocument)& theDoc) {
    if(!myResultLock.tryLock()) {
        return false;
    }

    bool hasNewShape = false;
    if(myIsLoaded) {
        thePrsList.Append(myPrsList);
        theDoc = myDoc;
        myPrsList.Clear();
        myDoc.Nullify();
        hasNewShape = true;
        myIsLoaded = false;
    }
    myResultLock.unlock();
    return hasNewShape;
}

void StCADLoader::mainLoop() {
    std::shared_ptr<StFileNode> aFileToLoad;
    std::shared_ptr<StStereoParams> aFileParams;

    StAssetImportShape::initStatic();

    for (;;) {
        myEvLoadNext.wait();
        if (myToQuit) {
            // exit the loop
            return;
        } else {
            // load next model (set as current in playlist)
            myEvLoadNext.reset();
            if (myPlayList->getCurrentFile(aFileToLoad, aFileParams)) {
                loadModel(aFileToLoad);
            }
        }
    }
}
