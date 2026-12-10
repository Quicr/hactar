idf_component_register(
    PRIV_REQUIRES
        pthread
        lwip
        mbedtls
    REQUIRED_IDF_TARGETS
        esp32s3
)

set(MBEDTLS_COMPONENT_DIR ${IDF_PATH}/components/mbedtls/)
set(MBEDTLS_ROOT_DIR ${MBEDTLS_COMPONENT_DIR}/mbedtls)
set(MBEDTLS_INCLUDE_DIR ${MBEDTLS_ROOT_DIR} ${MBEDTLS_COMPONENT_DIR}/mbedtls/include ${MBEDTLS_COMPONENT_DIR}/port/include)
set(MBEDTLS_LIBRARY mbedtls)
set(MBEDTLS_CRYPTO mbedcrypto)
set(MBEDTLS_X509 mbedx509)
set(MBEDTLS_INCLUDE_DIRS ${MBEDTLS_INCLUDE_DIR})
set(MBEDTLS_LIBRARIES mbedtls mbedcrypto mbedx509)
set(MBEDTLS_PREFIX ${MBEDTLS_ROOT_DIR})

if(USE_LEGACY_LIBQUICR)
    set(LIBQUICR_REF "fl-snapshot-APR_24_2026")
else()
    # expand-session-mgr, pinned so firmware builds do not change as the branch moves.
    set(LIBQUICR_REF "aac8baed5f3b1f0a1f7542e16986c1fc22c3f76c")
endif()

message(STATUS "Using libquicr ref: ${LIBQUICR_REF}")

if(NOT USE_LEGACY_LIBQUICR)
    # Libquicr uses this cached feature-test result to select its formatting backend.
    set(QUICR_HAS_STD_FORMAT OFF CACHE INTERNAL "Force libquicr to use fmt" FORCE)
    set(FMT_OS OFF CACHE BOOL "Disable fmt OS-specific APIs" FORCE)
endif()

CPMAddPackage(
    URI "gh:quicr/libquicr#${LIBQUICR_REF}"
    OPTIONS
        WITH_MBEDTLS ON
        WITH_SELECT ON
)

if(NOT USE_LEGACY_LIBQUICR)
    target_compile_definitions(fmt PUBLIC
        FMT_BUILTIN_TYPES=0
        FMT_OPTIMIZE_SIZE=2
    )
    target_compile_definitions(quicr PUBLIC QUICR_ACTIVE_LOG_LEVEL=QUICR_LOG_OFF)
endif()

foreach(QUICR_TARGET quicr picoquic-core picoquic-log picohttp-core)
    if(TARGET ${QUICR_TARGET})
        target_compile_options(${QUICR_TARGET} PRIVATE -Wno-format)
        target_include_directories(
            ${QUICR_TARGET}
            PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/include"
        )
    endif()
endforeach()

target_compile_options(picoquic-core PRIVATE -include "${CMAKE_CURRENT_SOURCE_DIR}/include/ipv6_compat.h")

target_link_libraries(${COMPONENT_LIB} INTERFACE quicr)
