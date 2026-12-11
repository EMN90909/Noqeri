# Portable Noqeri SDK -> native installable packages with CPack.
# Used by BOTH full builds and NOQERI_GRAPHICS_PORTABLE_BUILD.
# Each release asset names its host ABI, not the compiler's codegen targets.
set(CPACK_PACKAGE_NAME "noqeri-sdk")
set(CPACK_PACKAGE_VENDOR "Noethric")
set(CPACK_RPM_PACKAGE_VENDOR "Noethric")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Noqeri SDK compiler, runtime, stdlib, registry manager and build tools")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/EMN90909/Noqeri")
set(CPACK_PACKAGE_CONTACT "Noethric <noqeri-report@noethric.xyz>")
# Apple productbuild requires license resources to have a recognized suffix
# (.txt/.rtf/.html), while the repository's canonical file is LICENSE.
configure_file("${CMAKE_SOURCE_DIR}/LICENSE"
 "${CMAKE_CURRENT_BINARY_DIR}/NoqeriLicense.txt" COPYONLY)
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_BINARY_DIR}/NoqeriLicense.txt")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "Noqeri SDK")
set(CPACK_VERBATIM_VARIABLES ON)

if(NOT NOQERI_PACKAGE_TARGET)
  # Local source builds have no matrix-provided artifact identity.
  string(TOLOWER "${CMAKE_SYSTEM_NAME}" _noqeri_system)
  string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _noqeri_cpu)
  set(NOQERI_PACKAGE_TARGET "${_noqeri_system}-${_noqeri_cpu}")
endif()
if(NOT NOQERI_PACKAGE_TARGET MATCHES "^[a-zA-Z0-9_-]+$")
  message(FATAL_ERROR "Invalid NOQERI_PACKAGE_TARGET (must be an OS-CPU identifier)")
endif()
set(CPACK_PACKAGE_FILE_NAME "noqeri-sdk-${PROJECT_VERSION}-${NOQERI_PACKAGE_TARGET}")

# Native Unix installs must go to system-managed locations. Using a relative
# install() DESTINATION allows --prefix / custom staging and CPack packaging.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
  set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Noethric <noqeri-report@noethric.xyz>")
  set(CPACK_DEBIAN_PACKAGE_SECTION "devel")
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/EMN90909/Noqeri")
  set(CPACK_RPM_PACKAGE_LICENSE "MIT OR Apache-2.0")
  set(CPACK_RPM_PACKAGE_GROUP "Development/Languages")
  set(CPACK_RPM_PACKAGE_URL "https://github.com/EMN90909/Noqeri")
  set(CPACK_RPM_PACKAGE_RELOCATABLE OFF)
  if(NOQERI_PACKAGE_TARGET MATCHES "linux-x86$")
    set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "i386")
    set(CPACK_RPM_PACKAGE_ARCHITECTURE "i686")
  elseif(NOQERI_PACKAGE_TARGET MATCHES "linux-x86_64$")
    set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
    set(CPACK_RPM_PACKAGE_ARCHITECTURE "x86_64")
  elseif(NOQERI_PACKAGE_TARGET MATCHES "linux-aarch64$")
    set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "arm64")
    set(CPACK_RPM_PACKAGE_ARCHITECTURE "aarch64")
  endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "FreeBSD")
  set(CPACK_PACKAGING_INSTALL_PREFIX "/usr/local")
  set(CPACK_FREEBSD_PACKAGE_ORIGIN "devel/noqeri")
  set(CPACK_FREEBSD_PACKAGE_MAINTAINER "Noethric <noqeri-report@noethric.xyz>")
  set(CPACK_FREEBSD_PACKAGE_LICENSE "MIT OR APACHE20")
elseif(APPLE)
  set(CPACK_PACKAGING_INSTALL_PREFIX "/usr/local")
  set(CPACK_PRODUCTBUILD_IDENTIFIER "xyz.noethric.noqeri")
elseif(WIN32)
  # ZIP and NSIS can package x86/x64/ARM64 CLI payloads. WiX supports
  # x86/x64 natively and ARM64 with a new enough toolset.
  set(CPACK_NSIS_DISPLAY_NAME "Noqeri SDK ${PROJECT_VERSION}")
  set(CPACK_NSIS_PACKAGE_NAME "Noqeri SDK")
  set(CPACK_NSIS_MUI_ICON "${CMAKE_SOURCE_DIR}/Brand/publisher/noqeri.ico")
  set(CPACK_NSIS_MUI_UNIICON "${CMAKE_SOURCE_DIR}/Brand/publisher/noqeri.ico")
  set(CPACK_WIX_PRODUCT_ICON "${CMAKE_SOURCE_DIR}/Brand/publisher/noqeri.ico")
  set(CPACK_NSIS_URL_INFO_ABOUT "https://github.com/EMN90909/Noqeri")
  set(CPACK_NSIS_CONTACT "noqeri-report@noethric.xyz")
  set(CPACK_NSIS_MODIFY_PATH ON)
  set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
  set(CPACK_WIX_VERSION "3")
  # Do not reference the historical GPL installer RTF. CPack uses the
  # canonical dual-license notice configured above until a dual-license RTF
  # resource is generated for a Windows installer.
  if(NOQERI_PACKAGE_TARGET MATCHES "windows-x86$")
    set(CPACK_WIX_ARCHITECTURE "x86")
    set(CPACK_WIX_UPGRADE_GUID "e7f99213-cb9a-4d25-b36c-b027ff11d024")
  elseif(NOQERI_PACKAGE_TARGET MATCHES "windows-aarch64$")
    set(CPACK_WIX_ARCHITECTURE "arm64")
    set(CPACK_WIX_UPGRADE_GUID "bc0c95da-7f45-4662-aec8-2415cf351ad4")
  else()
    set(CPACK_WIX_ARCHITECTURE "x64")
    set(CPACK_WIX_UPGRADE_GUID "9ed3d1c1-49d8-4d1f-a385-f5b3308252fd")
  endif()
endif()

# Archive generation is available everywhere without external packagers.
if(WIN32)
  set(CPACK_GENERATOR "ZIP")
else()
  set(CPACK_GENERATOR "TGZ")
endif()
include(CPack)
