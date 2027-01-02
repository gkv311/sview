project (StCADViewer)

set (USED_SRCFILES
  main.cpp
  StAssetDocument.cpp
  StAssetImportGltf.cpp
  StAssetImportShape.cpp
  StAssetPresentation.cpp
  StAssetTexture.cpp
  StCADFrameBuffer.cpp
  StCADLoader.cpp
  StCADMsgPrinter.cpp
  StCADViewer.cpp
  StCADViewerGUI.cpp
  StCADViewerStrings.cpp
  StImageOcct.cpp
)
set (USED_MMFILES
)
set (USED_INCFILES
  StAssetDocument.h
  StAssetImportGltf.h
  StAssetImportShape.h
  StAssetNodeIterator.h
  StAssetPresentation.h
  StAssetTexture.h
  StCADFrameBuffer.h
  StCADLoader.h
  StCADMsgPrinter.h
  StCADPixMap.h
  StCADPluginInfo.h
  StCADViewer.h
  StCADViewerGUI.h
  StCADViewerStrings.h
  StCADWindow.h
  StGLMaterial.h
  StImageOcct.h
  StPrimArray.h
)
set (USED_JAVAFILES
  src/com/sview/cadviewer/StCADActivity.java
)

set (USED_MANFILES "")
set (USED_RESFILES
  StCADViewer.rc
  AndroidManifest.xml
)
if (WIN32)
  set (USED_MANFILES "../adm/cmake/dpiAware.manifest")
endif()

if (NOT APPLE)
  foreach (aFileIter ${USED_MMFILES})
    set_source_files_properties (${aFileIter} PROPERTIES HEADER_FILE_ONLY TRUE)
  endforeach()
endif()
if (NOT ANDROID)
  foreach (aFileIter ${USED_JNIFILES})
    set_source_files_properties (${aFileIter} PROPERTIES HEADER_FILE_ONLY TRUE)
  endforeach()
endif()
foreach (aFileIter ${USED_JAVAFILES})
  set_source_files_properties (${aFileIter} PROPERTIES HEADER_FILE_ONLY TRUE)
endforeach()
#set_source_files_properties (Resources/English.lproj/MainMenu.xib PROPERTIES HEADER_FILE_ONLY TRUE)
#set_source_files_properties (Contents/Info.plist PROPERTIES HEADER_FILE_ONLY TRUE)

source_group ("Source Files"   FILES ${USED_SRCFILES} ${USED_MMFILES})
source_group ("Header Files"   FILES ${USED_INCFILES})
source_group ("Resource Files" FILES ${USED_RESFILES} ${USED_MANFILES})
source_group ("Android Files"  FILES ${USED_JNIFILES} ${USED_JAVAFILES})

include_directories(${OpenCASCADE_INCLUDE_DIR})
link_directories   (${OpenCASCADE_LIBRARY_DIR})

# library to build
if (ANDROID)
  set (PROJECT_NAME "StCADViewer")
  add_library (${PROJECT_NAME} SHARED
    ${USED_SRCFILES} ${USED_JNIFILES} ${USED_INCFILES} ${USED_RESFILES} ${USED_JAVAFILES}
  )
else()
  add_executable (${PROJECT_NAME} WIN32
    ${USED_SRCFILES} ${USED_MMFILES} ${USED_INCFILES} ${USED_RESFILES} ${USED_MANFILES} ${USED_JNIFILES} ${USED_JAVAFILES}
  )
endif()
set_target_properties (${PROJECT_NAME} PROPERTIES FOLDER "Apps")
st_set_target_output_dirs(${PROJECT_NAME})

if (WIN32)
  set (PROJECT_NAME_COM "StCADViewer.com")
  add_executable (${PROJECT_NAME_COM}
    ${USED_SRCFILES} ${USED_MMFILES} ${USED_INCFILES} ${USED_RESFILES} ${USED_MANFILES}
  )
  set_target_properties (${PROJECT_NAME_COM} PROPERTIES FOLDER "Apps")
  st_set_target_output_dirs(${PROJECT_NAME_COM})

  set_target_properties (${PROJECT_NAME_COM} PROPERTIES OUTPUT_NAME "StCADViewer.com") 
endif()

# internal dependencies
set (aDeps StGLWidgets StOutAnaglyph StOutDual StOutIZ3D StOutInterlace StOutPageFlip StOutDistorted StCore StShared)
foreach (aDepIter ${aDeps})
  add_dependencies (${PROJECT_NAME} ${aDepIter})
  target_link_libraries (${PROJECT_NAME} PRIVATE ${aDepIter})
  if (WIN32)
    add_dependencies (${PROJECT_NAME_COM} ${aDepIter})
    target_link_libraries (${PROJECT_NAME_COM} PRIVATE ${aDepIter})
  endif()
endforeach()

# external dependencies
set (OpenCASCADE_LIBS
  TKXDESTEP TKSTEP TKSTEPAttr TKSTEP209 TKSTEPBase TKXSBase
  TKXDEIGES TKIGES
  TKRWMesh TKBinXCAF TKBin TKBinL TKXCAF TKVCAF TKCAF TKLCAF
  TKOpenGl TKV3d TKHLR TKMesh TKService TKShHealing TKPrim TKTopAlgo TKGeomAlgo TKBRep TKGeomBase TKG3d TKG2d TKMath TKernel)
target_link_libraries (${PROJECT_NAME} PRIVATE ${OpenCASCADE_LIBS} freetype ${ST_OPENGL_LIBRARIES})
if (WIN32)
  target_link_libraries (${PROJECT_NAME_COM} PRIVATE ${OpenCASCADE_LIBS} freetype ${ST_OPENGL_LIBRARIES})
endif()

if (ANDROID)
  target_link_libraries (${PROJECT_NAME} PRIVATE log android EGL GLESv2 c)
elseif (APPLE)
  target_link_libraries (${PROJECT_NAME} PRIVATE "-framework Appkit" objc)
elseif (USE_WAYLAND)
  target_link_libraries (${PROJECT_NAME} PRIVATE EGL)
endif()

if (APPLE)
  # pre-compile main menu at configuration time
  #find_program (IBTOOL ibtool REQUIRED)
  #execute_process (COMMAND ${IBTOOL} --compile ${CMAKE_CURRENT_BINARY_DIR}/MainMenu.nib ${CMAKE_CURRENT_SOURCE_DIR}/Resources/English.lproj/MainMenu.xib)
endif()

# install target
install (TARGETS "${PROJECT_NAME}"
         RUNTIME DESTINATION "${SVIEW_INSTALL_BIN}"
         PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
if (WIN32)
  install (TARGETS "${PROJECT_NAME_COM}"
           RUNTIME DESTINATION "${SVIEW_INSTALL_BIN}")
endif()
if (MSVC)
  install (FILES "$<TARGET_PDB_FILE:${PROJECT_NAME}>"     DESTINATION "${SVIEW_INSTALL_BIN}" OPTIONAL)
  install (FILES "$<TARGET_PDB_FILE:${PROJECT_NAME_COM}>" DESTINATION "${SVIEW_INSTALL_BIN}" OPTIONAL)
endif()
