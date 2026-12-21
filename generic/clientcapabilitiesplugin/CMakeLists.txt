cmake_minimum_required(VERSION 3.10)
project(clientcapabilitiesplugin LANGUAGES CXX)

get_filename_component(ABS_PLUGINS_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(PLUGINS_ROOT_DIR "${ABS_PLUGINS_ROOT_DIR}" CACHE STRING "Plugins root path")
list(APPEND CMAKE_MODULE_PATH "${ABS_PLUGINS_ROOT_DIR}/cmake/modules")
find_package(PsiPluginsApi REQUIRED)
include("${PsiPluginsApi_DIR}/variables.cmake")

# Other plugins can still be built against an older SDK.
if(NOT EXISTS "${PsiPluginsApi_INCLUDE_DIR}/contactcapabilitiesaccessor.h")
    message(STATUS "Skipping clientcapabilitiesplugin: Psi SDK lacks the optional capabilities interface")
    return()
endif()

if(USE_QT6 OR NOT DEFINED QT_DEFAULT_MAJOR_VERSION)
    set(QT_DEFAULT_MAJOR_VERSION 6)
endif()
find_package(Qt${QT_DEFAULT_MAJOR_VERSION} COMPONENTS Widgets REQUIRED)

if(NOT PLUGINS_INSTALL_PATH)
    if(CMAKE_VERSION GREATER_EQUAL 3.20)
        cmake_path(SET PLUGINS_INSTALL_PATH NORMALIZE "${CMAKE_INSTALL_PREFIX}/${PLUGINS_PATH}")
    else()
        set(PLUGINS_INSTALL_PATH "${CMAKE_INSTALL_PREFIX}/${PLUGINS_PATH}")
    endif()
endif()
set(CMAKE_AUTOMOC ON)
if(WIN32)
    set(LIB_TYPE MODULE)
else()
    set(LIB_TYPE SHARED)
endif()

add_library(${PROJECT_NAME} ${LIB_TYPE} clientcapabilitiesplugin.cpp)
target_include_directories(${PROJECT_NAME} PRIVATE "${PsiPluginsApi_INCLUDE_DIR}")
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_11)
target_link_libraries(${PROJECT_NAME} PRIVATE Qt${QT_DEFAULT_MAJOR_VERSION}::Widgets)
install(TARGETS ${PROJECT_NAME}
    LIBRARY DESTINATION "${PLUGINS_INSTALL_PATH}" COMPONENT plugins
    RUNTIME DESTINATION "${PLUGINS_INSTALL_PATH}" COMPONENT plugins
)

find_package(Qt${QT_DEFAULT_MAJOR_VERSION} COMPONENTS Test QUIET)
if(TARGET Qt${QT_DEFAULT_MAJOR_VERSION}::Test)
    add_executable(clientcapabilities_test EXCLUDE_FROM_ALL clientcapabilities_test.cpp)
    target_include_directories(clientcapabilities_test PRIVATE "${PsiPluginsApi_INCLUDE_DIR}")
    target_compile_features(clientcapabilities_test PRIVATE cxx_std_11)
    target_link_libraries(clientcapabilities_test PRIVATE Qt${QT_DEFAULT_MAJOR_VERSION}::Widgets
                                                       Qt${QT_DEFAULT_MAJOR_VERSION}::Test)
    add_dependencies(clientcapabilities_test ${PROJECT_NAME})
endif()
