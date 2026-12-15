project (StCore)

set (USED_SRCFILES
  StAndroidGlue.cpp
  StApplication.cpp
  StDBusSession.cpp
  StKeysState.cpp
  StSearchMonitors.cpp
  StWindow.cpp
  StWindowImpl.cpp
  StWindowImplAnd.cpp
  StWindowImplLin.cpp
  StWindowImplWin.cpp
  StWindowImplWl.cpp
  StWindowImplWlCsd.cpp
  StWinHandles.cpp
  StWlDisplay.cpp
  StXDisplay.cpp
)
set (USED_MMFILES
  StCocoaView.mm
  StCocoaWin.mm
  StSearchMonitors.ObjC.mm
  StWindowImplMac.mm
  StWinHandles.ObjC.mm
)

set (USED_INCFILES
  ../include/StCore/StAndroidGlue.h
  ../include/StCore/StApplication.h
  ../include/StCore/StEDIDParser.h
  ../include/StCore/StEvent.h
  ../include/StCore/StKeysState.h
  ../include/StCore/StMonitor.h
  ../include/StCore/StNativeWin_t.h
  ../include/StCore/StOpenInfo.h
  ../include/StCore/StSearchMonitors.h
  ../include/StCore/StVirtualKeys.h
  ../include/StCore/StWindow.h
  ../include/StCore/StWinErrorCodes.h
  StCocoaView.h
  StCocoaWin.h
  StDBusSession.h
  StEventsBuffer.h
  stvkeysandroid.h
  stvkeyscarbon.h
  stvkeyswayland.h
  stvkeysxarray.h
  StWindowImpl.h
  StWinHandles.h
  StXDisplay.h
)
if (USE_WAYLAND)
  list (APPEND USED_INCFILES StWlDisplay.h xdg-shell-client-protocol.pxx xdg-shell-client-protocol-impl.pxx
                              xdg-decoration-client-protocol.pxx xdg-decoration-client-protocol-impl.pxx)
endif()
if (USE_WAYLAND AND NOT USE_XLIB)
  set_source_files_properties (StWindowImplLin.cpp PROPERTIES HEADER_FILE_ONLY TRUE)
  set_source_files_properties (StXDisplay.cpp PROPERTIES HEADER_FILE_ONLY TRUE)
endif()

set (USED_RESFILES "")
if (WIN32)
  set (USED_RESFILES "StCore.rc")
endif()

if (NOT APPLE)
  foreach (aFileIter ${USED_MMFILES})
    set_source_files_properties (${aFileIter} PROPERTIES HEADER_FILE_ONLY TRUE)
  endforeach()
endif()

source_group ("Source Files"   FILES ${USED_SRCFILES} ${USED_MMFILES})
source_group ("Header Files"   FILES ${USED_INCFILES})
source_group ("Resource Files" FILES ${USED_RESFILES})

# library to build
add_library (${PROJECT_NAME} SHARED
  ${USED_SRCFILES} ${USED_MMFILES} ${USED_INCFILES} ${USED_RESFILES}
)

set_target_properties (${PROJECT_NAME} PROPERTIES FOLDER "Core")
sview_set_target_output_dirs(${PROJECT_NAME})

# internal dependencies
set (aDeps StShared)
foreach (aDepIter ${aDeps})
  add_dependencies (${PROJECT_NAME} ${aDepIter})
  target_link_libraries (${PROJECT_NAME} PRIVATE ${aDepIter})
endforeach()

# external dependencies
include_directories (../3rdparty/include)
target_link_libraries (${PROJECT_NAME} PRIVATE freetype)
if (WIN32)
  target_link_libraries (${PROJECT_NAME} PRIVATE user32 gdi32 advapi32 comdlg32 shell32 winmm setupapi)
elseif (APPLE)
  target_link_libraries (${PROJECT_NAME} PRIVATE "-framework IOKit" "-framework CoreFoundation" "-framework CoreGraphics" "-framework Appkit" objc)
elseif (ANDROID)
  target_link_libraries (${PROJECT_NAME} PRIVATE avformat avcodec swscale avutil)
  target_link_libraries (${PROJECT_NAME} PRIVATE android)
endif()
target_link_libraries (${PROJECT_NAME} PRIVATE ${ST_OPENGL_LIBRARIES})
if (USE_WAYLAND)
  target_link_libraries (${PROJECT_NAME} PRIVATE PkgConfig::WAYLAND PkgConfig::XKBCOMMON)
endif()
if (USE_XLIB)
  target_link_libraries (${PROJECT_NAME} PRIVATE X11::Xrandr X11::Xext X11::Xpm X11::X11)
endif()
if (DBUS_FOUND)
  add_definitions (-DST_HAVE_DBUS)
  target_link_libraries (${PROJECT_NAME} PRIVATE PkgConfig::DBUS)
endif()
if (USE_LIBCONFIG)
  target_link_libraries (${PROJECT_NAME} PRIVATE libconfig++)
endif()
