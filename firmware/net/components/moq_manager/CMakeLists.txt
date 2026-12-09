set(priv_requires
    pthread
    lwip
    wifi
    quicr
    storage
)

set (SOURCES
      moq_context.cc
      moq_track_reader.cc
      moq_track_writer.cc
      moq_session.cc
)

set(CMAKE_CXX_FLAGS "-mlongcalls  -Wno-error=format -Wno-error=pessimizing-move")

idf_component_register(SRCS ${SOURCES}
                    INCLUDE_DIRS . ../../../shared_inc/ ../../core/inc
                    PRIV_REQUIRES ${priv_requires}
                    REQUIRES wifi quicr nlohmann_json serial)

if(USE_LEGACY_LIBQUICR)
    target_compile_definitions(${COMPONENT_LIB} PUBLIC HACTAR_LEGACY_LIBQUICR=1)
else()
    target_compile_definitions(${COMPONENT_LIB} PUBLIC HACTAR_LEGACY_LIBQUICR=0)
endif()
