
set(priv_requires
    pthread
    lwip
    mbedtls
)

idf_component_register(
    PRIV_INCLUDE_DIRS
    PRIV_REQUIRES ${priv_requires}
    REQUIRED_IDF_TARGETS esp32s3
)

set(MBEDTLS_ROOT_DIR ${IDF_PATH}/components/mbedtls/mbedtls)
set(MBEDTLS_INCLUDE_DIR ${IDF_PATH}/components/mbedtls/mbedtls ${IDF_PATH}/components/mbedtls/mbedtls/include ${IDF_PATH}/components/mbedtls/port/include)
set(MBEDTLS_LIBRARY mbedtls)
set(MBEDTLS_CRYPTO mbedcrypto)
set(MBEDTLS_X509 mbedx509)
set(MBEDTLS_INCLUDE_DIRS ${MBEDTLS_INCLUDE_DIR})
set(MBEDTLS_LIBRARIES mbedtls mbedcrypto mbedx509)
set(MBEDTLS_PREFIX ${IDF_PATH}/components/mbedtls/mbedtls)

if(USE_LEGACY_LIBQUICR)
    set(LIBQUICR_REF "fl-snapshot-APR_24_2026")
else()
    # expand-session-mgr, pinned so firmware builds do not change as the branch moves.
    set(LIBQUICR_REF "6282bc74f61b015a5bd3dc880b7ab96c53388792")
endif()

message(STATUS "Using libquicr ref: ${LIBQUICR_REF}")

CPMAddPackage(
    URI "gh:quicr/libquicr#${LIBQUICR_REF}"
    OPTIONS
        WITH_MBEDTLS ON
        WITH_SELECT ON
)

foreach(PICOQUIC_TARGET picoquic-core picoquic-log picohttp-core)
    if(TARGET ${PICOQUIC_TARGET})
        target_compile_options(${PICOQUIC_TARGET} PRIVATE -Wno-format)
    endif()
endforeach()

target_compile_options(picoquic-core PRIVATE -include "${CMAKE_CURRENT_SOURCE_DIR}/ipv6_compat.h")

target_link_libraries(${COMPONENT_LIB} INTERFACE quicr)
