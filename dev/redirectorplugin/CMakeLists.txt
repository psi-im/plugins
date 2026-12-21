unset(_HDRS)
unset(_UIS)
unset(_SRCS)
unset(_RSCS)
unset(PLUGIN)

set( PLUGIN redirectorplugin )
project(${PLUGIN} LANGUAGES CXX)
cmake_minimum_required(VERSION 3.10.0)
if(POLICY CMP0071)
    cmake_policy(SET CMP0071 NEW)
endif()
if(POLICY CMP0074)
    cmake_policy(SET CMP0074 NEW)
endif()
set( CMAKE_AUTOMOC TRUE )

if(CMAKE_VERSION GREATER_EQUAL 3.20)
    cmake_path(SET ABS_PLUGINS_ROOT_DIR NORMALIZE "${CMAKE_CURRENT_LIST_DIR}/../..")
else()
    get_filename_component(ABS_PLUGINS_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
endif()
set(PLUGINS_ROOT_DIR "${ABS_PLUGINS_ROOT_DIR}" CACHE STRING "Plugins root path. Path where include directory placed")
set( CMAKE_MODULE_PATH
    ${CMAKE_MODULE_PATH}
    ${PLUGINS_ROOT_DIR}/cmake/modules
)
find_package(PsiPluginsApi REQUIRED)
include(${PsiPluginsApi_DIR}/variables.cmake)
if(NOT EXISTS "${PsiPluginsApi_INCLUDE_DIR}/directmessageaccessor.h")
    message(STATUS "Skipping redirectorplugin: Psi SDK lacks the direct-message interface")
    return()
endif()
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

if(USE_QT6 OR (NOT DEFINED QT_DEFAULT_MAJOR_VERSION))
    set(QT_DEFAULT_MAJOR_VERSION 6)
else()
    set(QT_DEFAULT_MAJOR_VERSION 5)
endif()

set( _HDRS
    ${PLUGIN}.h
)

set( _SRCS
    ${PLUGIN}.cpp
)

set( _UIS
    options.ui
)

find_package( Qt${QT_DEFAULT_MAJOR_VERSION} COMPONENTS Widgets Xml REQUIRED )
add_definitions(
    ${Qt${QT_DEFAULT_MAJOR_VERSION}Widgets_DEFINITIONS}
    ${Qt${QT_DEFAULT_MAJOR_VERSION}Xml_DEFINITIONS}
)
set(QT_DEPLIBS
    Qt${QT_DEFAULT_MAJOR_VERSION}::Widgets
    Qt${QT_DEFAULT_MAJOR_VERSION}::Xml
)

qt_wrap_ui(UIS ${_UIS})

if(WIN32)
    set(LIB_TYPE "MODULE")
else()
    set(LIB_TYPE "SHARED")
endif()

add_library(
    ${PLUGIN}
    ${LIB_TYPE}
    ${UIS}
    ${_SRCS}
)
target_link_libraries(
    ${PLUGIN}
    ${QT_DEPLIBS}
)

install(
    TARGETS
    ${PLUGIN}
    LIBRARY
    DESTINATION
    ${PLUGINS_INSTALL_PATH}
    COMPONENT plugins
    RUNTIME DESTINATION
    ${PLUGINS_INSTALL_PATH}
    COMPONENT plugins
)

find_package(Qt${QT_DEFAULT_MAJOR_VERSION} COMPONENTS Test QUIET)
if(TARGET Qt${QT_DEFAULT_MAJOR_VERSION}::Test)
    add_executable(redirector_test EXCLUDE_FROM_ALL redirector_test.cpp)
    target_link_libraries(redirector_test PRIVATE Qt${QT_DEFAULT_MAJOR_VERSION}::Widgets Qt${QT_DEFAULT_MAJOR_VERSION}::Test)
    add_dependencies(redirector_test ${PLUGIN})
endif()
