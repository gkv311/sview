/**
 * Copyright © 2012-2022 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __StGLContext_h_
#define __StGLContext_h_

#include <StTemplates/StHandle.h>
#include <StTemplates/StRect.h>

#include <StGL/StGLDeviceCaps.h>
#include <StGL/StGLVec.h>

#include <StStrings/StMsgQueue.h>
#include <StThreads/StResourceManager.h>

#ifdef __APPLE__
    #include <StLibrary.h>
#endif

#include <stack>

// forward declarations - you should include appropriate header to use required GL version
struct StGLFunctions;
struct StGLArbFbo;

struct StGLCore11;
struct StGLCore11Fwd;

class StDictionary;

template<typename theBaseClass_t> struct stglTmplCore12;
typedef stglTmplCore12<StGLCore11>     StGLCore12;
typedef stglTmplCore12<StGLCore11Fwd>  StGLCore12Fwd;

struct StGLCore13;
struct StGLCore13Fwd;

template<typename theBaseClass_t> struct stglTmplCore14;
typedef stglTmplCore14<StGLCore13>     StGLCore14;
typedef stglTmplCore14<StGLCore13Fwd>  StGLCore14Fwd;

template<typename theBaseClass_t> struct stglTmplCore15;
typedef stglTmplCore15<StGLCore14>     StGLCore15;
typedef stglTmplCore15<StGLCore14Fwd>  StGLCore15Fwd;

template<typename theBaseClass_t> struct stglTmplCore20;
typedef stglTmplCore20<StGLCore15>     StGLCore20;
typedef stglTmplCore20<StGLCore15Fwd>  StGLCore20Fwd;

template<typename theBaseClass_t> struct stglTmplCore21;
typedef stglTmplCore21<StGLCore20>     StGLCore21;
typedef stglTmplCore21<StGLCore20Fwd>  StGLCore21Fwd;

template<typename theBaseClass_t> struct stglTmplCore30;
typedef stglTmplCore30<StGLCore21>     StGLCore30;
typedef stglTmplCore30<StGLCore21Fwd>  StGLCore30Fwd;

template<typename theBaseClass_t> struct stglTmplCore31;
typedef stglTmplCore31<StGLCore30>     StGLCore31Back;
typedef stglTmplCore31<StGLCore30Fwd>  StGLCore31;

template<typename theBaseClass_t> struct stglTmplCore32;
typedef stglTmplCore32<StGLCore31Back> StGLCore32Back;
typedef stglTmplCore32<StGLCore31>     StGLCore32;

template<typename theBaseClass_t> struct stglTmplCore33;
typedef stglTmplCore33<StGLCore32Back> StGLCore33Back;
typedef stglTmplCore33<StGLCore32>     StGLCore33;

template<typename theBaseClass_t> struct stglTmplCore40;
typedef stglTmplCore40<StGLCore33Back> StGLCore40Back;
typedef stglTmplCore40<StGLCore33>     StGLCore40;

template<typename theBaseClass_t> struct stglTmplCore41;
typedef stglTmplCore41<StGLCore40Back> StGLCore41Back;
typedef stglTmplCore41<StGLCore40>     StGLCore41;

template<typename theBaseClass_t> struct stglTmplCore42;
typedef stglTmplCore42<StGLCore41Back> StGLCore42Back;
typedef stglTmplCore42<StGLCore41>     StGLCore42;

template<typename theBaseClass_t> struct stglTmplCore43;
typedef stglTmplCore43<StGLCore42Back> StGLCore43Back;
typedef stglTmplCore43<StGLCore42>     StGLCore43;

template<typename theBaseClass_t> struct stglTmplCore44;
typedef stglTmplCore44<StGLCore43Back> StGLCore44Back;
typedef stglTmplCore44<StGLCore43>     StGLCore44;

/**
 * Class provides access to OpenGL functions.
 */
class StGLContext {

        public:

    enum GlVendor {
        GlVendor_UNKNOWN,
        GlVendor_Mesa,
        GlVendor_NVIDIA,
        GlVendor_AMD,
        GlVendor_Intel,
        GlVendor_Qualcomm,
        GlVendor_ImaginationTechnologies,
    };

    enum GPU_Name {
        GPU_UNKNOWN,
        GPU_GEFORCE,
        GPU_QUADRO,
        GPU_RADEON,
        GPU_FIREGL,
        GPU_Adreno,
        GPU_PowerVR,
    };

    enum VSync_Mode {
        VSync_OFF   =  0, //!< turn OFF VSync
        VSync_ON    =  1, //!< turn ON  VSync
        VSync_MIXED =  2, //!< wait for sync only when FPS is higher than monitor refresh rate
    };

    /**
     * Color + Depth + Stencil buffer bits.
     */
    struct BufferBits {
        GLint RGB = 0;      //!< red + green + blue bits
        GLint Alpha = 0;    //!< alpha bits
        GLint Depth = 0;    //!< depth bits
        GLint Stencil = 0;  //!< stencil bits

        GLint SizeX = 0;
        GLint SizeY = 0;
    };

        public:    //! @name OpenGL functions - core versions

    StGLCore11*     core11 = nullptr;     //!< OpenGL 1.1 core functionality
    StGLCore11Fwd*  core11fwd = nullptr;  //!< OpenGL 1.1 without deprecated entry points
    StGLCore20*     core20 = nullptr;     //!< OpenGL 2.0 core functionality (includes 1.5)
    StGLCore20Fwd*  core20fwd = nullptr;  //!< OpenGL 2.0 without deprecated entry points
    StGLCore32*     core32 = nullptr;     //!< OpenGL 3.2 core profile
    StGLCore32Back* core32back = nullptr; //!< OpenGL 3.2 backward compatibility profile
    StGLCore41*     core41 = nullptr;     //!< OpenGL 4.1 core profile
    StGLCore41Back* core41back = nullptr; //!< OpenGL 4.1 backward compatibility profile
    StGLCore42*     core42 = nullptr;     //!< OpenGL 4.2 core profile
    StGLCore42Back* core42back = nullptr; //!< OpenGL 4.2 backward compatibility profile
    StGLCore43*     core43 = nullptr;     //!< OpenGL 4.3 core profile
    StGLCore43Back* core43back = nullptr; //!< OpenGL 4.3 backward compatibility profile
    StGLCore44*     core44 = nullptr;     //!< OpenGL 4.4 core profile
    StGLCore44Back* core44back = nullptr; //!< OpenGL 4.4 backward compatibility profile

        public:    //! @name OpenGL functions - extensions

    StGLArbFbo*     arbFbo = nullptr; //!< GL_ARB_framebuffer_object
    bool            arbNPTW = false;    //!< GL_ARB_texture_non_power_of_two
    bool            arbTexRG = false;   //!< GL_ARB_texture_rg
    bool            arbTexFloat = false;//!< GL_ARB_texture_float (on desktop OpenGL - since 3.0 or as extension GL_ARB_texture_float; on OpenGL ES - since 3.0)
    bool            arbTexClear = false;//!< GL_ARB_clear_texture
    bool            hasHighp = false;   //!< highp in GLSL ES fragment shader is supported
    bool            hasTexRGBA8 = false;//!< always available on desktop; on OpenGL ES - since 3.0 or as extension GL_OES_rgb8_rgba8
    bool            extTexBGRA8 = false;//!< GL_EXT_texture_format_BGRA8888 for OpenGL ES
    bool            extTexR16 = false;  //!< GL_EXT_texture_norm16 on OpenGL ES
    bool            extEGLImage = false;//!< EGLImage import into GL texture (GL_OES_EGL_image, Android)
    StGLFunctions*  extAll = nullptr; //!< access to ALL extensions for advanced users
    bool            extSwapTear = false;//!< WGL_EXT_swap_control_tear/GLX_EXT_swap_control_tear
    bool            khrFlushControl = false; //!< GL_KHR_context_flush_control / WGL_ARB_context_flush_control / GLX_ARB_context_flush_control / EGL_KHR_context_flush_control

        public:    //! @name class interface

    /**
     * Empty constructor.
     */
    ST_CPPEXPORT StGLContext(const std::shared_ptr<StResourceManager>& theResMgr);

    /**
     * Default constructor.
     */
    ST_CPPEXPORT StGLContext(const bool theToInitialize);

    /**
     * Destructor.
     */
    ST_CPPEXPORT virtual ~StGLContext();

    /**
     * Flag indicating make current state.
     */
    ST_LOCAL bool isBound() const { return myIsBound; }

    /**
     * Setup make current state.
     */
    ST_LOCAL void setBound(const bool theIsBound) { myIsBound = theIsBound; }

    /**
     * File resources manager.
     */
    ST_LOCAL const std::shared_ptr<StResourceManager>& getResourceManager() const { return myResMgr; }

    /**
     * Setup messages queue.
     */
    ST_CPPEXPORT void setMessagesQueue(const std::shared_ptr<StMsgQueue>& theQueue);

    /**
     * Push error message to the messages queue.
     */
    ST_CPPEXPORT void pushError(const StCString& theMessage);

    /**
     * Initialize class with currently bound context.
     */
    ST_CPPEXPORT bool stglInit();

    /**
     * Check string in GL extensions.
     */
    ST_CPPEXPORT bool stglCheckExtension(const char* theExtName) const;

    /**
     * Auxiliary template to retrieve GL function pointer + cast it to specified prototype.
     * Notice that not NULL pointer doesn't means success.
     * You should check extension availability before this!
     */
    template <typename Function_t>
    ST_LOCAL bool stglFindProc(const char* theName,
                               Function_t& theFunction) const {
        theFunction = (Function_t )stglFindProc(theName);
        return (theFunction != NULL);
    }

    /**
     * @return true if detected GL version is greater or equal to requested one.
     */
    ST_LOCAL bool isGlGreaterEqual(const GLint theMajor,
                                   const GLint theMinor) const {
        return (myVerMajor >  theMajor)
            || (myVerMajor == theMajor && myVerMinor >= theMinor);
    }

    /**
     * Return capabilities of currently active device.
     */
    ST_LOCAL const StGLDeviceCaps& getDeviceCaps() const { return myDevCaps; }

    ST_LOCAL GLint getVersionMajor() const {
        return myVerMajor;
    }

    ST_LOCAL GLint getVersionMinor() const {
        return myVerMinor;
    }

    ST_LOCAL GPU_Name getGPUName() const {
        return myGpuName;
    }

    /**
     * @return value for GL_MAX_TEXTURE_SIZE.
     */
    ST_LOCAL GLint getMaxTextureSize() const {
        return myDevCaps.maxTexDim;
    }

    /**
     * Return default buffer (window) bits.
     */
    ST_LOCAL const BufferBits& getWindowBits() const {
        return myWindowBits;
    }

    /**
     * Return TRUE if window buffer has deep color format (30-bit RGB).
     */
    ST_LOCAL bool isDeepColorWindow() const {
        return myWindowBits.RGB >= 30;
    }

    /**
     * Retrieve info from OpenGL context and create info string.
     */
    ST_CPPEXPORT static StString stglInfo();

    /**
     * Retrieve info from OpenGL context and create info string.
     */
    ST_CPPEXPORT StString stglFullInfo() const;

    /**
     * Retrieve info from OpenGL context and create info string.
     */
    ST_CPPEXPORT void stglFullInfo(StDictionary& theMap) const;

    /**
     * This method intended to synchronize current OpenGL state and local cache.
     */
    ST_CPPEXPORT void stglSyncState();

    /**
     * Enable scissor test for this context (glScissor).
     * @param thePushStack If true than current rectangle will be pushed into stack
     */
    ST_CPPEXPORT void stglSetScissorRect(const StGLBoxPx& theRect,
                                         const bool       thePushStack);

    /**
     * Disable scissor test for this context (glDisable(GL_SCISSOR_TEST)).
     * If stack of scissor rectangles is not empty than previous value will be restored instead.
     */
    ST_CPPEXPORT void stglResetScissorRect();

    /**
     * @return true if scissor test was activated
     */
    ST_LOCAL inline bool stglHasScissorRect() const {
        return !myScissorStack.empty();
    }

    /**
     * @return true if scissor test was activated
     */
    ST_LOCAL bool stglScissorRect(StGLBoxPx& theRect) const {
        if(myScissorStack.empty()) {
            return false;
        }
        theRect = myScissorStack.top();
        return true;
    }

    /**
     * Setup viewport.
     */
    ST_CPPEXPORT void stglResizeViewport(const StGLBoxPx& theRect);

    /**
     * Setup viewport.
     */
    ST_LOCAL void stglResizeViewport(const GLsizei theSizeX,
                                   const GLsizei theSizeY) {
        const StGLBoxPx aRect = {{ 0, 0, theSizeX, theSizeY }};
        stglResizeViewport(aRect);
    }

    /**
     * @return current viewport rectangle
     */
    ST_LOCAL const StGLBoxPx& stglViewport() const {
        return myViewport;
    }

    /**
     * Setup viewport.
     */
    ST_LOCAL void stglResize(const StRect<GLint>& theWinRect) {
        const StGLBoxPx aRect = {{ 0, 0, theWinRect.width(), theWinRect.height() }};
        stglResizeViewport(aRect);
    }

    /**
     * @return currently bound FBO for drawing operations
     */
    ST_LOCAL GLuint stglFramebufferDraw() const {
        return myFramebufferDraw;
    }

    /**
     * @return currently bound FBO for reading operations
     */
    ST_LOCAL GLuint stglFramebufferRead() const {
        return myFramebufferDraw;
    }

    /**
     * Setup new FBO for drawing operations
     */
    ST_CPPEXPORT void stglBindFramebufferDraw(const GLuint theFramebuffer);

    /**
     * Setup new FBO for reading operations
     */
    ST_CPPEXPORT void stglBindFramebufferRead(const GLuint theFramebuffer);

    /**
     * Setup new FBO for both - drawing and reading operations
     */
    ST_CPPEXPORT void stglBindFramebuffer(const GLuint theFramebuffer);

    /**
     * Fill bits information from currently bound FBO.
     */
    ST_CPPEXPORT void stglFillBitsFBO(const GLuint theBuffId,
                                      const GLint  theSizeX,
                                      const GLint  theSizeY);

    /**
     * Control VSync.
     */
    ST_CPPEXPORT bool stglSetVSync(const VSync_Mode theVSyncMode);

    /**
     * @return string representation for known GL error code.
     */
    ST_CPPEXPORT static StString stglErrorToString(const GLenum theError);

    /**
     * Clean up errors stack for this GL context (glGetError() in loop).
     */
    ST_CPPEXPORT void stglResetErrors();

    /**
     * Proceed OpenGL debug message.
     */
    ST_CPPEXPORT virtual void stglDebugCallback(unsigned int theSource,
                                                unsigned int theType,
                                                unsigned int theId,
                                                unsigned int theSeverity,
                                                int          theLength,
                                                const char*  theMessage);

        public:

    /**
     * Return auxiliary temporary image buffer.
     */
    ST_LOCAL StImagePlane& getTmpImagePlane1() { return myTmpPlane1; }

    /**
     * Return auxiliary temporary image buffer.
     */
    ST_LOCAL StImagePlane& getTmpImagePlane2() { return myTmpPlane2; }

        public: //! @name auxiliary methods

    /**
     * Calls system function to retrieve GL function pointer by name.
     */
    ST_CPPEXPORT void* stglFindProc(const char* theName) const;

    /**
     * Check string in specified string
     * (old way with huge string for all extensions).
     */
    ST_CPPEXPORT static bool stglCheckExtension(const char* theStringList,
                                                const char* theName);

    /**
     * Read OpenGL version information from active context.
     */
    ST_CPPEXPORT void stglReadVersion();

        private:   //! @name copying is forbidden

    StGLContext           (const StGLContext& theCopy);
    StGLContext& operator=(const StGLContext& theCopy);

        protected: //! @name class fields

#ifdef __APPLE__
    StLibrary mySysLib; //!< optional handle to system GL library (MacOS X specific)
#endif
    std::shared_ptr<StGLFunctions>     myFuncs;    //!< mega structure for all GL functions
    std::shared_ptr<StResourceManager> myResMgr;   //!< file resources manager
    std::shared_ptr<StMsgQueue>        myMsgQueue; //!< messages queue

    StGLDeviceCaps          myDevCaps;            //!< device caps
    GlVendor                myGlVendor = GlVendor_UNKNOWN; //!< GPU vendor
    GlVendor                myGlDriverVendor = GlVendor_UNKNOWN; //!< driver vendor
    GPU_Name                myGpuName = GPU_UNKNOWN; //!< GPU name
    GLint                   myVerMajor = 0;       //!< cached GL version major number
    GLint                   myVerMinor = 0;       //!< cached GL version minor number
    BufferBits              myWindowBits;         //!< default buffer (window) bits
    BufferBits              myFBOBits;            //!< FBO bits
    bool                    myWasInit = false;    //!< initialization state

    StImagePlane            myTmpPlane1;          //!< auxiliary temporary image buffer
    StImagePlane            myTmpPlane2;          //!< auxiliary temporary image buffer

        protected: //! @name current state

    std::stack<StGLBoxPx>   myScissorStack;        //!< cached stack of scissor rectangles
    StGLBoxPx               myViewport;            //!< cached viewport rectangle
    GLuint                  myFramebufferDraw = 0; //!< bound draw buffer
    GLuint                  myFramebufferRead = 0; //!< bound read buffer
    bool                    myIsBound = false;     //!< flag indicating make current state

};

#endif // __StGLContext_h_
