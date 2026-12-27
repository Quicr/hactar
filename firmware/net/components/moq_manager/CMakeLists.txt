idf_component_register(
    SRCS
        moq_channel.cc
        moq_context.cc
        moq_object_cache.cc
        moq_track_reader.cc
        moq_track_writer.cc
        moq_session.cc
    INCLUDE_DIRS
        "${CMAKE_CURRENT_LIST_DIR}"
        "${HACTAR_FIRMWARE_DIR}/shared/include"
        "${PROJECT_DIR}/main/include"
    PRIV_REQUIRES
        pthread
        lwip
        wifi
        quicr
        storage
    REQUIRES
        wifi
        quicr
        nlohmann_json
        serial
)

if(USE_LEGACY_LIBQUICR)
    target_compile_definitions(${COMPONENT_LIB} PUBLIC HACTAR_LEGACY_LIBQUICR=1)
else()
    target_compile_definitions(${COMPONENT_LIB} PUBLIC HACTAR_LEGACY_LIBQUICR=0)
endif()
