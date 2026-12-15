# Wayland protocols regeneration using wayland-scanner

include (FindPkgConfig)
if (REGEN_WAYLAND_PROTOCOLS)
  pkg_get_variable (WAYLAND_SCANNER wayland-scanner wayland_scanner)
  pkg_get_variable (WAYLAND_PROTOCOLS_DATADIR wayland-protocols pkgdatadir)
  if ("${WAYLAND_SCANNER}" STREQUAL "" OR "${WAYLAND_PROTOCOLS_DATADIR}" STREQUAL "")
    message (FATAL_ERROR "REGEN_WAYLAND_PROTOCOLS requires wayland-scanner and wayland-protocols packages")
  endif()
endif()

# Generates C++ wayland protocols from XML definition using wayland-scanner.
# theOutFolder - folder for generated files
# theProtocol  - protocol name defining output file names (<name>-client-protocol.pxx)
# theXmlPath   - path to protocol XML definition; relative to wayland-protocols pkgdatadir,
#                or to the repository root when the XML is provided within the repository
#                (e.g. when the protocol is missing in the installed wayland-protocols package)
macro (sview_generate_wayland_protocol theOutFolder theProtocol theXmlPath)
  if (EXISTS "${CMAKE_SOURCE_DIR}/${theXmlPath}")
    set (aProtXml "${CMAKE_SOURCE_DIR}/${theXmlPath}")
  else()
    set (aProtXml "${WAYLAND_PROTOCOLS_DATADIR}/${theXmlPath}")
  endif()
  set (aProtHpp "${theOutFolder}/${theProtocol}-client-protocol.pxx")
  set (aProtCpp "${theOutFolder}/${theProtocol}-client-protocol-impl.pxx")

  execute_process (COMMAND "${WAYLAND_SCANNER}" client-header "${aProtXml}" "${aProtHpp}"
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR} RESULT_VARIABLE isGenHpp
  )
  if (NOT ${isGenHpp} STREQUAL "0")
    message (FATAL_ERROR "${WAYLAND_SCANNER} is unable to generate ${aProtHpp} from ${aProtXml}")
  endif()
  message (STATUS "${WAYLAND_SCANNER} generated ${aProtHpp} from ${aProtXml}")
  execute_process (COMMAND "${WAYLAND_SCANNER}" private-code  "${aProtXml}" "${aProtCpp}"
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR} RESULT_VARIABLE isGenCpp
  )
  if (NOT ${isGenCpp} STREQUAL "0")
    message (FATAL_ERROR "${WAYLAND_SCANNER} is unable to generate ${aProtCpp} from ${aProtXml}")
  endif()
  message (STATUS "${WAYLAND_SCANNER} generated ${aProtCpp} from ${aProtXml}")
endmacro()
