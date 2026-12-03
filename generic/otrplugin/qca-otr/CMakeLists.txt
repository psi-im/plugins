# SPDX-FileCopyrightText: 2026 Sergei Ilinykh
# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.16)

project(qca-otr LANGUAGES CXX)

set(CMAKE_AUTOMOC ON)

if(NOT DEFINED QT_DEFAULT_MAJOR_VERSION)
    set(QT_DEFAULT_MAJOR_VERSION 6 CACHE STRING "Qt major version used by qca-otr")
endif()

if(NOT QT_DEFAULT_MAJOR_VERSION MATCHES "^[56]$")
    message(FATAL_ERROR "qca-otr supports Qt 5 or Qt 6")
endif()

find_package(Qt${QT_DEFAULT_MAJOR_VERSION} REQUIRED COMPONENTS Core)
set(QCA_PACKAGE_NAME "Qca3-qt${QT_DEFAULT_MAJOR_VERSION}")
if(NOT TARGET Qca3::Qca)
    find_package(${QCA_PACKAGE_NAME} 3.3.0 CONFIG REQUIRED)
endif()

add_library(qca-otr STATIC
    src/ake.cpp
    src/akesession.cpp
    src/codec.cpp
    src/crypto.cpp
    src/data.cpp
    src/negotiation.cpp
    src/persistence.cpp
    src/persistence_secret.cpp
    src/profile.cpp
    src/profilestore.cpp
    src/session.cpp
    src/smp.cpp
    src/tlv.cpp
    src/transport.cpp
)

add_library(QcaOtr::QcaOtr ALIAS qca-otr)

set_target_properties(qca-otr PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

target_compile_features(qca-otr PUBLIC cxx_std_20)
if(WIN32)
    # Qt/QCA headers may include windows.h before standard C++ headers.
    target_compile_definitions(qca-otr PUBLIC NOMINMAX)
endif()
target_include_directories(qca-otr
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_link_libraries(qca-otr
    PUBLIC
        Qt${QT_DEFAULT_MAJOR_VERSION}::Core
)

# A static QCA3 does not load providers from disk. Its crypto provider must be
# linked into every final binary and registered programmatically. Static
# consumers require the explicit provider discovery API (QCA 3.4.1 or newer).
set(_qca3_static FALSE)
set(_qca3_link_libraries Qca3::Qca)

# QCA bundled by Iris is exposed as an INTERFACE target over qca-core and
# qca-ossl. Use qca-core directly so the Qt plugin metadata of qca-ossl does
# not end up in the OTR plugin.
if(TARGET qca-core AND TARGET qca-ossl)
    set(_qca3_static TRUE)
    get_target_property(_qca3_location qca-core IMPORTED_LOCATION)
    get_target_property(_qca3_link_libraries Qca3::Qca INTERFACE_LINK_LIBRARIES)
    list(REMOVE_ITEM _qca3_link_libraries qca-ossl)
    get_target_property(_qca3_include_directories Qca3::Qca INTERFACE_INCLUDE_DIRECTORIES)
else()
    get_target_property(_qca3_type Qca3::Qca TYPE)
    if(_qca3_type STREQUAL "STATIC_LIBRARY")
        set(_qca3_static TRUE)
        get_target_property(_qca3_location Qca3::Qca LOCATION)
    endif()
endif()

if(_qca3_static)
    get_filename_component(_qca3_lib_dir "${_qca3_location}" DIRECTORY)
    get_filename_component(_qca3_lib_name "${_qca3_location}" NAME_WE)
    string(REGEX REPLACE "^lib" "" _qca3_lib_name "${_qca3_lib_name}")

    set(_qca3_ossl
        "${_qca3_lib_dir}/${_qca3_lib_name}/crypto/${CMAKE_STATIC_LIBRARY_PREFIX}qca-ossl-provider${CMAKE_STATIC_LIBRARY_SUFFIX}")
    if(NOT TARGET QcaProject AND NOT EXISTS "${_qca3_ossl}")
        message(FATAL_ERROR
            "Static QCA3 provider not found: ${_qca3_ossl}\n"
            "Build QCA3 with -DBUILD_SHARED_LIBS=OFF -DBUILD_PLUGINS=ossl")
    endif()
    if(TARGET QcaProject)
        add_dependencies(qca-otr QcaProject)
    endif()
    get_filename_component(_qca3_ossl_dir "${_qca3_ossl}" DIRECTORY)

    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/qca_static_provider.cpp"
        "#include <QtCrypto>\n"
        "extern \"C\" QCA::Provider *qca_ossl_create_provider();\n"
        "namespace {\n"
        "struct QcaOsslProviderRegistrar {\n"
        "    QCA::Initializer init{QCA::Practical, 64, QCA::ProviderDiscovery::ExplicitOnly};\n"
        "    QcaOsslProviderRegistrar() {\n"
        "        if (!QCA::insertProvider(qca_ossl_create_provider(), 100))\n"
        "            qFatal(\"OTR: failed to register private QCA provider\");\n"
        "    }\n"
        "};\n"
        "QcaOsslProviderRegistrar qcaOsslProviderRegistrar;\n"
        "}\n")

    target_sources(qca-otr INTERFACE
        "${CMAKE_CURRENT_BINARY_DIR}/qca_static_provider.cpp")
    target_compile_definitions(qca-otr INTERFACE QCA_STATIC QCA_STATIC_DEFINE)
    if(_qca3_include_directories)
        target_include_directories(qca-otr PUBLIC ${_qca3_include_directories})
    endif()

    # The provider must precede the QCA core in the link line so that the
    # core's moc object is pulled in for the provider's metaobject references.
    # Link it by name: for bundled QCA the archive is produced by QcaProject
    # and does not exist yet when the parent build graph is generated.
    target_link_directories(qca-otr PUBLIC "${_qca3_ossl_dir}")
    target_link_libraries(qca-otr PUBLIC qca-ossl-provider ${_qca3_link_libraries})

    if(TARGET OpenSSL::Crypto)
        target_link_libraries(qca-otr PUBLIC OpenSSL::Crypto OpenSSL::SSL)
    elseif(NOT WIN32)
        find_package(OpenSSL REQUIRED)
        target_link_libraries(qca-otr PUBLIC OpenSSL::Crypto OpenSSL::SSL)
    endif()
    if(WIN32)
        target_link_libraries(qca-otr PUBLIC crypt32 ws2_32 bcrypt ncrypt secur32)
    endif()
else()
    target_link_libraries(qca-otr PUBLIC Qca3::Qca)
endif()

if(PROJECT_IS_TOP_LEVEL)
    option(QCA_OTR_BUILD_TESTS "Build qca-otr tests" ON)
else()
    option(QCA_OTR_BUILD_TESTS "Build qca-otr tests" OFF)
endif()
option(QCA_OTR_BUILD_LIBOTR_INTEROP_TESTS "Build tests against libotr 4.1.1" OFF)

if(QCA_OTR_BUILD_LIBOTR_INTEROP_TESTS AND NOT QCA_OTR_BUILD_TESTS)
    message(FATAL_ERROR "QCA_OTR_BUILD_LIBOTR_INTEROP_TESTS requires QCA_OTR_BUILD_TESTS")
endif()

if(QCA_OTR_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
    add_subdirectory(adaptertest)
endif()
