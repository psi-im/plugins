cmake_minimum_required(VERSION 3.10.0)

unset(_HDRS)
unset(_UIS)
unset(_SRCS)
unset(_RSCS)
unset(PLUGIN)

set(PLUGIN otrplugin)
project(${PLUGIN})
if(POLICY CMP0071)
    cmake_policy(SET CMP0071 NEW)
endif()
if(POLICY CMP0074)
    cmake_policy(SET CMP0074 NEW)
endif()
set(CMAKE_AUTOMOC TRUE)
# Parent builds already provide USE_QT6. Standalone package builds can
# provide only QT_DEFAULT_MAJOR_VERSION, while the SDK reads USE_QT6.
if(NOT DEFINED USE_QT6)
    if(QT_DEFAULT_MAJOR_VERSION STREQUAL "5")
        set(USE_QT6 OFF)
    else()
        set(USE_QT6 ON)
    endif()
endif()

if(CMAKE_VERSION GREATER_EQUAL 3.20)
    cmake_path(SET ABS_PLUGINS_ROOT_DIR NORMALIZE "${CMAKE_CURRENT_LIST_DIR}/../..")
else()
    get_filename_component(ABS_PLUGINS_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
endif()
set(PLUGINS_ROOT_DIR "${ABS_PLUGINS_ROOT_DIR}" CACHE STRING "Plugins root path. Path where include directory placed")
list(APPEND CMAKE_MODULE_PATH
    "${CMAKE_CURRENT_LIST_DIR}/cmake"
    "${PLUGINS_ROOT_DIR}/cmake/modules"
    "${ABS_PLUGINS_ROOT_DIR}/cmake/modules"
)
find_package(PsiPluginsApi REQUIRED)
include(${PsiPluginsApi_DIR}/variables.cmake)
include_directories(
    ${CMAKE_CURRENT_BINARY_DIR}
    ${CMAKE_CURRENT_LIST_DIR}
    ${PsiPluginsApi_INCLUDE_DIR}
)
if(NOT PLUGINS_INSTALL_PATH)
    if(CMAKE_VERSION GREATER_EQUAL 3.20)
        cmake_path(SET PLUGINS_INSTALL_PATH NORMALIZE "${CMAKE_INSTALL_PREFIX}/${PLUGINS_PATH}")
    else()
        set(PLUGINS_INSTALL_PATH "${CMAKE_INSTALL_PREFIX}/${PLUGINS_PATH}")
    endif()
endif()

include_directories(
    ${CMAKE_CURRENT_BINARY_DIR}
    ${PLUGINS_ROOT_DIR}/include
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/src
)

set(_HDRS
    src/psiotrplugin.h
    src/otrmessaging.h
    src/otrinternal.h
    src/psiotrconfig.h
    src/psiotrclosure.h
    src/htmlnormalizer.h
)
set(_SRCS
    src/psiotrplugin.cpp
    src/otrmessaging.cpp
    src/otrinternal.cpp
    src/psiotrconfig.cpp
    src/psiotrclosure.cpp
    src/htmlnormalizer.cpp
)
set(_RSCS ${PLUGIN}.qrc)

find_package(Qt${QT_DEFAULT_MAJOR_VERSION} COMPONENTS Widgets Xml REQUIRED)
set(QT_DEPLIBS
    Qt${QT_DEFAULT_MAJOR_VERSION}::Widgets
    Qt${QT_DEFAULT_MAJOR_VERSION}::Xml
)

set(QCA_OTR_BUILD_TESTS OFF CACHE BOOL "Build qca-otr tests" FORCE)
set(QCA_OTR_BUILD_LIBOTR_INTEROP_TESTS OFF CACHE BOOL "Build qca-otr libotr oracle tests" FORCE)
add_subdirectory(qca-otr qca-otr-build EXCLUDE_FROM_ALL)

qt_add_resources(RSCS ${_RSCS})

if(WIN32)
    set(LIB_TYPE "MODULE")
else()
    set(LIB_TYPE "SHARED")
endif()

add_library(
    ${PLUGIN}
    ${LIB_TYPE}
    ${_SRCS}
    ${UIS}
    ${RSCS}
)
target_link_libraries(
    ${PLUGIN}
    ${QT_DEPLIBS}
    QcaOtr::QcaOtr
)

# Only Qt's loader entry points form the ELF plugin ABI. In particular, a
# statically linked QCA/provider must never interpose another QCA in Psi.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(_otr_exports "${CMAKE_CURRENT_LIST_DIR}/otrplugin.exports")
    set_property(TARGET ${PLUGIN} APPEND_STRING PROPERTY LINK_FLAGS
        " -Wl,--version-script,\"${_otr_exports}\"")
    set_property(TARGET ${PLUGIN} APPEND PROPERTY LINK_DEPENDS "${_otr_exports}")
endif()

install(
    TARGETS
    ${PLUGIN}
    LIBRARY DESTINATION ${PLUGINS_INSTALL_PATH}
    COMPONENT plugins
    RUNTIME DESTINATION ${PLUGINS_INSTALL_PATH}
    COMPONENT plugins
)
