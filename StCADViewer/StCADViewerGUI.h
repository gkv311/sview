/**
 * This source is a part of sView program.
 *
 * Copyright © Kirill Gavrilov, 2011-2026
 */

#ifndef __StCADViewerGUI_h_
#define __StCADViewerGUI_h_

#include <StGL/StPlayList.h>
#include <StGLWidgets/StGLMessageBox.h>
#include <StGLWidgets/StGLRootWidget.h>
#include <StSettings/StTranslations.h>

class StCADViewer;
class StGLDescription;
class StGLFpsLabel;
class StGLMenu;
class StGLMenuItem;
class StGLPlayList;
class StGLSeekBar;
class StGLTextureButton;
class StGLMsgStack;

/**
 * Customized message box.
 */
class ST_LOCAL StInfoDialog : public StGLMessageBox {

        public:

    ST_LOCAL StInfoDialog(StCADViewer*    thePlugin,
                          StGLWidget*     theParent,
                          const StString& theTitle,
                          const int       theWidth,
                          const int       theHeight)
    : StGLMessageBox(theParent, theTitle, "", theWidth, theHeight), myPlugin(thePlugin) {}
    ST_LOCAL virtual ~StInfoDialog();

        private:

    StCADViewer* myPlugin;

};

/**
 * Root GUI widget for Tiny CAD Viewer application.
 */
class StCADViewerGUI : public StGLRootWidget {

        public: //!< StGLWidget overrides

    ST_LOCAL StCADViewerGUI(StCADViewer*    thePlugin,
                            StTranslations* theLangMap,
                            const std::shared_ptr<StPlayList>& thePlayList);
    ST_LOCAL virtual ~StCADViewerGUI();
    ST_LOCAL virtual void stglUpdate(const StPointD_t& theCursorZo,
                                     bool theIsPreciseInput) ST_ATTR_OVERRIDE;
    ST_LOCAL virtual void stglResize(const StGLBoxPx&  theViewPort,
                                     const StMarginsI& theMargins,
                                     float theAspect) ST_ATTR_OVERRIDE;
    ST_LOCAL virtual void stglDraw(unsigned int theView) ST_ATTR_OVERRIDE;

    ST_LOCAL void setVisibility(const StPointD_t& theCursorZo, bool );

    /**
     * @return relative path to the texture
     */
    ST_LOCAL StString getTexturePath(const StCString& theTextureName) const {
        return StString("textures" ST_FILE_SPLITTER) + theTextureName;
    }

    /**
     * @return relative path to the texture
     */
    ST_LOCAL StString iconTexture(const StCString& theName,
                                  const IconSize   theSize) const {
        return StGLRootWidget::iconTexture(StString("textures" ST_FILE_SPLITTER) + theName, theSize);
    }

    /**
     * @return translation for the string with specified id
     */
    ST_LOCAL const StString& tr(const size_t theId) const {
        return myLangMap->getValue(theId);
    }

    /**
     * @return translation for the string with specified id
     */
    ST_LOCAL const StString& tr(const StString& theId) const {
        return myLangMap->getValue(theId);
    }

        public: //!< callback Slots

    ST_LOCAL void doAboutProgram(const size_t );
    ST_LOCAL void doOpenLicense(const size_t );
    ST_LOCAL void doAction(const size_t theActionId,
                           const double theDuration);
    ST_LOCAL void doShowFPS(const bool );

    /**
     * Show settings dialog.
     */
    ST_LOCAL void doMobileSettings(const size_t );

    /**
     * Show open file dialog.
     */
    ST_LOCAL void doOpenFile(const size_t );

    /**
     * Show context menu.
     */
    ST_LOCAL void doShowMobileExMenu(const size_t );

    /**
     * Change ZFocus on mouse click.
     */
    ST_LOCAL void doZFocusSet(const int    theMouseBtn,
                              const double theValue);

    /**
     * Change ZFocus on mouse scroll.
     */
    ST_LOCAL void doZFocusScroll(const double theDelta);

    /**
     * Change IOD on mouse click.
     */
    ST_LOCAL void doStereoIODSet(const int    theMouseBtn,
                                 const double theValue);

    /**
     * Change IOD on mouse scroll.
     */
    ST_LOCAL void doStereoIODScroll(const double theDelta);

        private: //!< menus creation routines

    ST_LOCAL void      createMainMenu();         //!< Root (Main menu)
    ST_LOCAL StGLMenu* createViewMenu();         //!< Root -> View menu
    ST_LOCAL StGLMenu* createProjMenu();         //!< Root -> View menu -> Projection
    ST_LOCAL StGLMenu* createHelpMenu();         //!< Root -> Help menu
    ST_LOCAL StGLMenu* createLanguageMenu();     //!< Root -> Help -> Language menu

    /**
     * Define content of the top toolbar.
     */
    ST_LOCAL void createToolbarOnTop();

    /**
     * Define content of the bottom toolbar.
     */
    ST_LOCAL void createToolbarOnBottom();

        private:

    StCADViewer*      myPlugin = nullptr;       //!< link to the main class
    StTranslations*   myLangMap = nullptr;      //!< translated strings map

    StGLDescription*  myMouseDescr = nullptr;   //!< description shown near mouse cursor
    StGLMsgStack*     myMsgStack = nullptr;     //!< messages stack
    StGLPlayList*     myPlayList = nullptr;     //!< playlist widget
    StGLMenu*         myMenu0Root = nullptr;    //!< main menu
    StGLWidget*       myPanelUpper = nullptr;   //!< upper  toolbar
    StGLWidget*       myPanelBottom = nullptr;  //!< bottom toolbar
    StGLSeekBar*      myStereoIODBar = nullptr; //!< stereo IOD control
    StGLTextArea*     myStereoIODLab = nullptr; //!< stereo IOD value label
    StGLSeekBar*      myZFocusBar = nullptr;    //!< stereo ZFocus control
    StGLTextArea*     myZFocusLab = nullptr;    //!< stereo ZFocus value label
    StGLFpsLabel*     myFpsWidget = nullptr;    //!< FPS meter

    bool              myIsGUIVisible = true;

};

#endif //__StCADViewerGUI_h_
