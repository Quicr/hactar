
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

# add_subdirectory(lib)
CPMAddPackage(
    URI "gh:quicr/libquicr#expand-session-mgr"
    OPTIONS
        WITH_MBEDTLS ON
        WITH_SELECT ON
)

target_compile_options(picoquic-core PRIVATE -include "${CMAKE_CURRENT_SOURCE_DIR}/ipv6_compat.h")

target_link_libraries(${COMPONENT_LIB} INTERFACE quicr)
