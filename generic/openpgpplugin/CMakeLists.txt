unset(_HDRS)
unset(_UIS)
unset(_SRCS)
unset(_RSCS)
unset(PLUGIN)

set( PLUGIN openpgpplugin )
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
    src/options.h
    src/model.h
    src/gpgprocess.h
    src/gpgtransaction.h
    src/addkeydlg.h
    src/openpgpmessaging.h
    src/openpgpplugin.h
    src/openpgpencryptionprovider.h
    src/pgpkeydlg.h
    src/pgputil.h
    src/lineeditwidget.h
    src/datewidget.h
    src/showtextdlg.h
)
set( _SRCS
    src/options.cpp
    src/model.cpp
    src/gpgprocess.cpp
    src/gpgtransaction.cpp
    src/addkeydlg.cpp
    src/openpgpmessaging.cpp
    src/openpgpplugin.cpp
    src/openpgpencryptionprovider.cpp
    src/pgpkeydlg.cpp
    src/pgputil.cpp
    src/lineeditwidget.cpp
    src/datewidget.cpp
    src/showtextdlg.cpp
)
set( _UIS
    src/addkeydlg.ui
    src/pgpkey.ui
    src/options.ui
)
set( _RSCS
    resources/resources.qrc
)

find_package( Qt${QT_DEFAULT_MAJOR_VERSION} COMPONENTS Widgets Xml REQUIRED )
set(QT_DEPLIBS
    Qt${QT_DEFAULT_MAJOR_VERSION}::Widgets
    Qt${QT_DEFAULT_MAJOR_VERSION}::Xml
)
qt_wrap_ui(UIS ${_UIS})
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


add_executable(ox_rtt_replay_test EXCLUDE_FROM_ALL tests/oxrttreplaytest.cpp)
target_include_directories(ox_rtt_replay_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(ox_rtt_replay_test PRIVATE Qt${QT_DEFAULT_MAJOR_VERSION}::Core)

if(UNIX)
    add_executable(gpg_availability_test EXCLUDE_FROM_ALL tests/gpgavailabilitytest.cpp src/gpgprocess.cpp src/gpgprocess.h)
    target_include_directories(gpg_availability_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(gpg_availability_test PRIVATE Qt${QT_DEFAULT_MAJOR_VERSION}::Core)
endif()
