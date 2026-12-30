/**
 * Copyright © 2009-2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#include <StThreads/StProcess.h>
#include <StFile/StFileNode.h>
#include <StLibrary.h>

#ifdef _WIN32
    #include <psapi.h>
    #include <process.h>
    #include <signal.h>
    #include <float.h>
#else
    #include <unistd.h>
    #include <sys/wait.h>

    #if !defined(__ANDROID__) // || __ANDROID_API__ >= 28
        #include <spawn.h> // posix_spawnp()
    #endif

    #ifdef __APPLE__
        #include <crt_externs.h> // _NSGetEnviron()
    #else
        extern char** environ; // declared by <unistd.h> on Linux, but not by every POSIX libc
    #endif
#endif

#if defined(__APPLE__)
    #include <mach-o/dyld.h>
#elif defined(__linux__)
    //
#endif

#include <sstream>

StString StProcess::getProcessFullPath() {
#ifdef _WIN32
    // TODO (Kirill Gavrilov#9) - implement correct method
    stUtfWide_t aBuff[MAX_PATH] = {};
    if(GetModuleFileNameW(NULL, aBuff, MAX_PATH) == 0) {
        return StString();
    }
    StString aProcessPath = StString(aBuff);
    if(StFileNode::isNtExtendedPath(aProcessPath)) {
        // probably got truncated path, try to retrieve full
        stUtfWide_t aBuffExt[32768]; // how we should determine enough length???
        if(GetModuleFileNameW(NULL, aBuffExt, 32768) == 0) {
            return StString();
        }
        aProcessPath = StString(aBuffExt);
    }
    return aProcessPath;
#elif defined(__APPLE__)
    // determine buffer size
    uint32_t aBytes = 0;
    _NSGetExecutablePath(NULL, &aBytes);
    if(aBytes == 0) {
        return StString();
    }

    // retrieve path to executable (probably link)
    stUtf8_t* aBuff = new stUtf8_t[aBytes + 1];
    _NSGetExecutablePath(aBuff, &aBytes);
    aBuff[aBytes] = '\0';

    // retrieve real path to executable (resolve links and normalize)
    stUtf8_t* aResultBuf = realpath(aBuff, NULL);
    if(aResultBuf == NULL) {
        delete[] aBuff;
        return StString();
    }

    StString aProcessPath = StString(aResultBuf);
    free(aResultBuf); // according to man for realpath()
    delete[] aBuff;
    return aProcessPath;
#elif defined(__linux__)
    // get info from /proc/PID/exe
    stUtf8_t aBuff[ST_MAX_PATH];
    stUtf8_t aSimLink[ST_MAX_PATH];
    stsprintf(aSimLink, ST_MAX_PATH, "/proc/%d/exe", getpid());
    ssize_t aBytes = readlink(aSimLink, aBuff, ST_MAX_PATH);
    if(aBytes > 0) {
        // got the full path for process
        aBuff[aBytes] = '\0';
        return StString(aBuff);
    }
    return StString();
#endif
}

StString StProcess::getProcessName() {
    StString aFullPath = getProcessFullPath();
    size_t aLastSplit = size_t(-1);
    for(StUtf8Iter anIter = aFullPath.iterator(); *anIter != 0; ++anIter) {
        if(*anIter == stUtf32_t(SYS_FS_SPLITTER)) {
            aLastSplit = anIter.getIndex();
        }
    }

    if(aLastSplit != size_t(-1)) {
        return aFullPath.subString(aLastSplit + 1, aFullPath.getLength());
    } else {
        return aFullPath;
    }
}

StString StProcess::getProcessFolder() {
    StString aFullPath = getProcessFullPath();
    size_t aLastSplit = size_t(-1);
    for(StUtf8Iter anIter = aFullPath.iterator(); *anIter != 0; ++anIter) {
        if(*anIter == stUtf32_t(SYS_FS_SPLITTER)) {
            aLastSplit = anIter.getIndex();
        }
    }

    if(aLastSplit != size_t(-1)) {
        return aFullPath.subString(0, aLastSplit + 1); // including trailing separator!
    } else {
        return StString();
    }
}

StString StProcess::getWorkingFolder() {
    StString aWorkingFolder;
#ifdef _WIN32
    // determine buffer length (in characters, including NULL-terminated symbol)
    DWORD aBuffLen = GetCurrentDirectoryW(0, NULL);
    stUtfWide_t* aBuff = new stUtfWide_t[size_t(aBuffLen + 1)];
    // take current directory
    GetCurrentDirectoryW(aBuffLen, aBuff);
    aBuff[aBuffLen - 1] = (aBuff[aBuffLen - 2] == L'\\') ? L'\0' : L'\\';
    aBuff[aBuffLen]     = L'\0';
    aWorkingFolder = StString(aBuff);
    delete[] aBuff;
#else
    char* aPath = getcwd(NULL, 0);
    if(aPath == NULL) {
        // allocation error - should never happens
        return StString();
    }
    aWorkingFolder = StString(aPath) + SYS_FS_SPLITTER;
    free(aPath); // free alien buffer
#endif
    return aWorkingFolder;
}

StString StProcess::getTempFolder() {
    StString aTempFolder;
#ifdef _WIN32
    // determine buffer length (in characters, including NULL-terminated symbol)
    DWORD aBuffLen = GetTempPathW(0, NULL);
    stUtfWide_t* aBuff = new stUtfWide_t[size_t(aBuffLen + 1)];
    GetTempPathW(aBuffLen, aBuff);
    aBuff[aBuffLen - 1] = (aBuff[aBuffLen - 2] == L'\\') ? L'\0' : L'\\';
    aBuff[aBuffLen]     = L'\0';
    aTempFolder = StString(aBuff);
    delete[] aBuff;
#else
    aTempFolder = StString("/tmp/");
#endif
    return aTempFolder;
}

StString StProcess::getAbsolutePath(const StString& thePath) {
    static constexpr StCString ST_FILE_PROTOCOL = stCString("file://");

    StString aPath;
    if(thePath.isStartsWith(ST_FILE_PROTOCOL)) {
        const StString aData = thePath.subString(ST_FILE_PROTOCOL.getLength(), thePath.getLength());
        aPath.fromUrl(aData);
    } else {
        aPath = thePath;
    }

    if(StFileNode::isAbsolutePath(aPath)) {
        return aPath;
    }
    return StProcess::getWorkingFolder() + aPath; // make absolute path
}

#ifdef _WIN32
StString StProcess::getWindowsFolder() {
    StString aWinFolder;
    stUtfWide_t aWndFldr[MAX_PATH] = {};
    GetWindowsDirectoryW(aWndFldr, MAX_PATH);
    aWndFldr[MAX_PATH - 1] = L'\0';
    aWinFolder = StString(aWndFldr) + SYS_FS_SPLITTER;
    return aWinFolder;
}

bool loadStringFromRegister(const StString& theRegisterPath, const StString& theParamPath, StString& theOutValue) {
    // TODO (Kirill Gavrilov) parse ERROR_MORE_DATA error (increase buffer)
    stUtfWide_t* aDataOut = new stUtfWide_t[4096U];
    HKEY hKey = NULL;
    DWORD aValueSize = sizeof(stUtfWide_t) * 4096U;
    RegOpenKeyExW(HKEY_CURRENT_USER, theRegisterPath.toUtfWide().toCString(), 0, KEY_READ, &hKey);
    if(RegQueryValueExW(hKey, theParamPath.toUtfWide().toCString(), NULL, NULL, (LPBYTE )aDataOut, &aValueSize) == ERROR_SUCCESS) {
        RegCloseKey(hKey);
        theOutValue = StString(aDataOut);
        delete[] aDataOut;
        return true;
    }
    RegCloseKey(hKey);
    delete[] aDataOut;
    return false;
}
#endif

/** Verify location of shared resources by searching for a texture. */
static bool isValidStSharePath(const StString& thePath) {
    static constexpr StCString TEST_TEXTURE = stCString("textures/actionBack16.png");
    return !thePath.isEmpty()
        && StFileNode::isFileExists(thePath + TEST_TEXTURE);
}

/** Find location of shared resources. */
static StString initStShareFolder() {
    static constexpr StCString ST_ENV_NAME_STSHARE = stCString("StShare");

    StString aShareEnvValue = StProcess::getEnv(ST_ENV_NAME_STSHARE);
#ifdef _WIN32
    if(aShareEnvValue.isEmpty()) {
        // read env. value directly from registry (before first log off / log in)
        const StString aRegisterPath = "Environment";
        loadStringFromRegister(aRegisterPath, ST_ENV_NAME_STSHARE, aShareEnvValue);
    }
#endif

    // repair filesystem splitter
    if(!aShareEnvValue.isEmpty() && !aShareEnvValue.isEndsWith(SYS_FS_SPLITTER)) {
        aShareEnvValue += StString(SYS_FS_SPLITTER);
    }

    if(isValidStSharePath(aShareEnvValue)) {
        // environment variable is correctly set
        return aShareEnvValue;
    }

    const StString aProcessPath = StProcess::getProcessFolder();
    if(isValidStSharePath(aProcessPath)) {
        return aProcessPath;
    }
#ifndef _WIN32
    if (aProcessPath.isEndsWith(stCString("/bin/")) || aProcessPath.isEndsWith(stCString("/lib/"))) {
        const StString aRelPath = aProcessPath + "../share/sView/";
        if (isValidStSharePath(aRelPath)) {
            return aRelPath;
        }
    }
#endif
    return StString();
}

StString StProcess::getStShareFolder() {
    static const StString ST_SHARE_FOLDER = initStShareFolder();
    return ST_SHARE_FOLDER;
}

#ifdef ST_SOVERSION
    #define ST_SOVERSION_SUFFIX "." + ST_SOVERSION
#else
    #define ST_SOVERSION_SUFFIX ""
#endif

/** Verify location of StCore folder by existence of the library. */
static bool isValidStCorePath(const StString& thePath) {
#ifdef _WIN32
    static const StString STCORE_NAME = StString("StCore")    + ST_DLIB_SUFFIX;
#else
    static const StString STCORE_NAME = StString("libStCore") + ST_DLIB_SUFFIX + ST_SOVERSION_SUFFIX;
#endif
    return !thePath.isEmpty()
        && StFileNode::isFileExists(thePath + STCORE_NAME);
}

StString StProcess::getStCoreFolder() {
#if defined(_WIN64) || defined(_LP64) || defined(__LP64__)
    static constexpr StCString ST_ENV_NAME_STCORE_PATH = stCString("StCore64");
#else
    static constexpr StCString ST_ENV_NAME_STCORE_PATH = stCString("StCore32");
#endif

    StString aCoreEnvValue = getEnv(ST_ENV_NAME_STCORE_PATH);
#ifdef _WIN32
    if(aCoreEnvValue.isEmpty()) {
        // read env. value directly from registry (before first log off / log in)
        const StString aRegisterPath = "Environment";
        loadStringFromRegister(aRegisterPath, ST_ENV_NAME_STCORE_PATH, aCoreEnvValue);
    }
#endif

    // repair filesystem splitter
    if(!aCoreEnvValue.isEmpty() && !aCoreEnvValue.isEndsWith(SYS_FS_SPLITTER)) {
        aCoreEnvValue += StString(SYS_FS_SPLITTER);
    }

    if(isValidStCorePath(aCoreEnvValue)) {
        // environment variable is correctly set
        return aCoreEnvValue;
    }

    const StString aProcessPath = getProcessFolder();
    if(isValidStCorePath(aProcessPath)) {
        return aProcessPath;
    }
    return StString();
}

bool StProcess::execProcessAny(const StString& theExecutablePath,
                               const std::vector<StString>& theArguments,
                               const bool theIsAbsolute) {
    if (theIsAbsolute && !StFileNode::isFileExists(theExecutablePath)) {
        return false;
    }
#ifdef _WIN32
    // convert to wide strings
    StStringUtfWide anExecutablePathW = theExecutablePath.toUtfWide();
    StStringUtfWide aSplitter = ' ';
    StStringUtfWide aCmdLineW = StStringUtfWide('\"') + anExecutablePathW + StStringUtfWide("\" ");
    for(size_t anElem = 0;;) {
        // TODO (Kirill Gavrilov#9) we should probably quote arguments with spaces...
        // how to correctly deal this in the same way for UNIX / Windows?
        aCmdLineW += theArguments[anElem++].toUtfWide();
        if(anElem >= theArguments.size()) {
            break;
        }
        aCmdLineW += aSplitter;
    }

    STARTUPINFOW aStartInfo;
    PROCESS_INFORMATION aProcessInfo;
    stMemSet(&aStartInfo, 0, sizeof(aStartInfo));
    aStartInfo.cb = sizeof(aStartInfo);
    stMemSet(&aProcessInfo, 0, sizeof(aProcessInfo));

    // start the process
    if(!CreateProcessW(anExecutablePathW.toCString(), (wchar_t* )aCmdLineW.toCString(),
        NULL, NULL, FALSE, 0, NULL, NULL, &aStartInfo, &aProcessInfo)) {
        return false;
    }

    // close process and thread handles
    CloseHandle(aProcessInfo.hProcess);
    CloseHandle(aProcessInfo.hThread);
    return true;
#elif defined(__ANDROID__) // && __ANDROID_API__ < 28
    // this function is not needed anyway
    (void)theArguments;
    return false;
#else
    // build the arguments list as pointers into theArguments strings,
    // which are guaranteed to be alive during the call
    std::vector<const char*> anArgList;
    anArgList.reserve(theArguments.size() + 2);
    anArgList.push_back(theExecutablePath.toCString());
    for (const StString& anArg : theArguments) {
        anArgList.push_back(anArg.toCString());
    }
    anArgList.push_back(nullptr);

    // a shared library must fetch the environment via _NSGetEnviron() on macOS,
    // the direct ::environ symbol gives a stale copy there
#ifdef __APPLE__
    char** anEnvList = *_NSGetEnviron();
#else
    char** anEnvList = environ;
#endif

    // a name without slashes is looked up in $PATH, a path with a slash is used as-is;
    // spawn errors including exec failure are reported as the return code instead of being silently swallowed
    pid_t aChildPid = -1;
    const int aSpawnResult = posix_spawnp(&aChildPid, theExecutablePath.toCString(),
                                          nullptr, nullptr,
                                          const_cast<char**>(anArgList.data()), anEnvList);
    return aSpawnResult == 0;
#endif
}

bool StProcess::execAndRead(int& theRes,
                            StString& theOutput,
                            const StString& theExecutable,
                            const StString& theArgs) {
#ifdef _WIN32
    (void)theRes;
    (void)theOutput;
    (void)theExecutable;
    (void)theArgs;
    return false;
#else
    const StString aCmd = theExecutable + theArgs;
    //ST_DEBUG_LOG(aCmd);
    FILE* aPipe = popen(aCmd.toCString(), "r");
    if (aPipe == NULL) {
        return false; // this should normally never happen
    }

    char aBuffer[4096] = {};
    if (fgets(aBuffer, sizeof(aBuffer), aPipe) != NULL) {
        aBuffer[4095] = '\0';
        theOutput = aBuffer;
    } else {
        theOutput.clear();
    }
    theRes = pclose(aPipe);
    if (WEXITSTATUS(theRes) == 127) {
        // 127 is returned by shell if command is not found or cannot be executed
        //ST_DEBUG_LOG(theExecutable + " is not found");
        return false;
    } else if (theRes == -1 && errno == ECHILD) {
        //ST_DEBUG_LOG("pclose() is unable to get exit status of a child process '" + theExecutable + "'");
    }
    return true;
#endif
}

size_t StProcess::getPID() {
#ifdef _WIN32
    return (size_t )GetCurrentProcessId();
#else
    return (size_t )getpid();
#endif
}

#if !(defined(__APPLE__))

void StProcess::openURL(const StString& theUrl) {
#if defined(_WIN32)
    ShellExecuteW(NULL, L"open", theUrl.toUtfWide().toCString(), NULL, NULL, SW_SHOWNORMAL);
#elif(defined(__linux__) || defined(__linux))
    // we use nice script tool from Xdg-utils package
    // http://portland.freedesktop.org/wiki/
    static const char ST_XDG_OPEN[] = "xdg-open"; // "/usr/bin/xdg-open"

    std::vector<StString> anArguments = { theUrl };
    if(!StProcess::execProcessInPath(ST_XDG_OPEN, anArguments)) {
        ST_ERROR_LOG(ST_XDG_OPEN + " is not found!");
    }
    // also we could use GTK function
    //gtk_show_uri(NULL, uri, gtk_get_current_event_time(), &err);
#endif
}

#endif // !__APPLE__

#ifdef _MSC_VER
/**
 * Auxiliary tools for SE (structured exceptions) on Windows platform.
 */
struct StSEHandler {
    /** Return operation code. */
    static const char* opCodeToString(const ULONG_PTR theOpCode) {
        switch (theOpCode) {
            case 0: return "read";
            case 1: return "write";
            case 8: return "user-mode data execution prevention (DEP) violation";
            default: return "unknown";
        }
    }

    /** Return string name fow specified SE code. */
    static const char* seCodeToString(DWORD theCode) {
        switch (theCode) {
            case EXCEPTION_ACCESS_VIOLATION:         return "EXCEPTION_ACCESS_VIOLATION";
            case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:    return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
            case EXCEPTION_BREAKPOINT:               return "EXCEPTION_BREAKPOINT";
            case EXCEPTION_DATATYPE_MISALIGNMENT:    return "EXCEPTION_DATATYPE_MISALIGNMENT";
            case EXCEPTION_FLT_DENORMAL_OPERAND:     return "EXCEPTION_FLT_DENORMAL_OPERAND";
            case EXCEPTION_FLT_DIVIDE_BY_ZERO:       return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
            case EXCEPTION_FLT_INEXACT_RESULT:       return "EXCEPTION_FLT_INEXACT_RESULT";
            case EXCEPTION_FLT_INVALID_OPERATION:    return "EXCEPTION_FLT_INVALID_OPERATION";
            case EXCEPTION_FLT_OVERFLOW:             return "EXCEPTION_FLT_OVERFLOW";
            case EXCEPTION_FLT_STACK_CHECK:          return "EXCEPTION_FLT_STACK_CHECK";
            case EXCEPTION_FLT_UNDERFLOW:            return "EXCEPTION_FLT_UNDERFLOW";
            case EXCEPTION_ILLEGAL_INSTRUCTION:      return "EXCEPTION_ILLEGAL_INSTRUCTION";
            case EXCEPTION_IN_PAGE_ERROR:            return "EXCEPTION_IN_PAGE_ERROR";
            case EXCEPTION_INT_DIVIDE_BY_ZERO:       return "EXCEPTION_INT_DIVIDE_BY_ZERO";
            case EXCEPTION_INT_OVERFLOW:             return "EXCEPTION_INT_OVERFLOW";
            case EXCEPTION_INVALID_DISPOSITION:      return "EXCEPTION_INVALID_DISPOSITION";
            case EXCEPTION_NONCONTINUABLE_EXCEPTION: return "EXCEPTION_NONCONTINUABLE_EXCEPTION";
            case EXCEPTION_PRIV_INSTRUCTION:         return "EXCEPTION_PRIV_INSTRUCTION";
            case EXCEPTION_SINGLE_STEP:              return "EXCEPTION_SINGLE_STEP";
            case EXCEPTION_STACK_OVERFLOW:           return "EXCEPTION_STACK_OVERFLOW";
            default:                                 return "UNKNOWN EXCEPTION";
        }
    }

    /** Generate SE description. */
    static std::string getDescription(EXCEPTION_POINTERS* theExcPtr, DWORD theCode) {
        const void* anAddr = theExcPtr != NULL ? theExcPtr->ExceptionRecord->ExceptionAddress : 0;
        const void* aModAddr = theExcPtr != NULL ? anAddr : (const void*)&getDescription;

        HMODULE aModule = NULL;
        ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, static_cast<const wchar_t*>(aModAddr), &aModule);
        MODULEINFO aModInfo = {};
        ::GetModuleInformation(::GetCurrentProcess(), aModule, &aModInfo, sizeof(aModInfo));
        char aModName[MAX_PATH] = {};
        ::GetModuleFileNameExA(::GetCurrentProcess(), aModule, aModName, MAX_PATH);

        std::ostringstream aStr;
        aStr << seCodeToString(theCode) << " at address 0x" << std::hex << anAddr << std::dec
             << " inside " << aModName << " loaded at base address 0x" << std::hex << aModInfo.lpBaseOfDll << "\n";

        if (theExcPtr != NULL) {
            if (theCode == EXCEPTION_ACCESS_VIOLATION || theCode == EXCEPTION_IN_PAGE_ERROR) {
                const ptrdiff_t anExcOpCode = theExcPtr->ExceptionRecord->ExceptionInformation[0];
                const ptrdiff_t anExcAddr   = theExcPtr->ExceptionRecord->ExceptionInformation[1];
                aStr << "Invalid operation: " << opCodeToString(anExcOpCode)
                     << " at address 0x" << std::hex << anExcAddr << std::dec << "\n";
            }
            if (theCode == EXCEPTION_IN_PAGE_ERROR) {
                aStr << "Underlying NTSTATUS code that resulted in the exception " << theExcPtr->ExceptionRecord->ExceptionInformation[2] << "\n";
            }

            const int aStackLength = 10;
            const int aStackBufLen = stMax(aStackLength * 200, 2048);
            char* aStackBuffer = aStackLength != 0 ? (char*)alloca(aStackBufLen) : NULL;
            if (aStackBuffer != NULL) {
                memset(aStackBuffer, 0, aStackBufLen);
                StThread::addStackTrace(aStackBuffer, aStackBufLen, aStackLength, theExcPtr->ContextRecord);
                aStr << aStackBuffer;
            }
        }

        return aStr.str();
    }

    /** Structured Exception handler. */
    static LONG WINAPI seHandler(EXCEPTION_POINTERS* theExcPtr) {
        StString aDesc = getDescription(theExcPtr, theExcPtr->ExceptionRecord->ExceptionCode).c_str();
        stErrorConsole(aDesc);
        stError(aDesc);
        //DebugBreak();
        //return EXCEPTION_EXECUTE_HANDLER;
        return EXCEPTION_CONTINUE_SEARCH; // keep application crashing
    }

    /** Signal handler. */
    static void sigHandler(int theSig, int theSubCode) {
        (void)theSubCode;
        DWORD anSECode = theSig == SIGSEGV ? EXCEPTION_ACCESS_VIOLATION
                       : (theSig == SIGILL ? EXCEPTION_ILLEGAL_INSTRUCTION : -1);
        if (signal(theSig, (void(*)(int))&sigHandler) == SIG_ERR) {
            std::cout << "signal error" << std::endl;
        }

        StString aDesc = getDescription(NULL, EXCEPTION_ACCESS_VIOLATION).c_str();
        stErrorConsole(aDesc);
        stError(aDesc);
        DebugBreak(); // keep application crashing
        exit(-1);
    }
};
#endif

void StProcess::setupProcessSignals() {
#ifdef _MSC_VER
    // has no effect after calling SetUnhandledExceptionFilter() later on
    signal(SIGSEGV, (void(*)(int))&StSEHandler::sigHandler);
    signal(SIGILL, (void(*)(int))&StSEHandler::sigHandler);

    // should set handler for all current and future threads
    SetUnhandledExceptionFilter(&StSEHandler::seHandler);
#endif
}
