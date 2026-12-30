protobuf_generate_cpp(PROTO_SRCS PROTO_HDRS ${CMAKE_CURRENT_SOURCE_DIR}/../protoFiles/neuronide.proto)

add_library(neuronide_proto STATIC ${PROTO_SRCS} ${PROTO_HDRS})
set_target_properties(neuronide_proto PROPERTIES CXX_CLANG_TIDY "")
target_include_directories(neuronide_proto SYSTEM PUBLIC ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(neuronide_proto PUBLIC protobuf::libprotobuf)

add_subdirectory(logging)
add_subdirectory(scripting)
add_subdirectory(scene)
add_subdirectory(parser)
add_subdirectory(config)
add_subdirectory(renderer)
add_subdirectory(lslreader)
add_subdirectory(datawriter)
add_subdirectory(ecs)
add_subdirectory(experiment)

add_library(runtime_core_archive STATIC
    Runtime.cpp
)
target_include_directories(runtime_core_archive PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../include)
target_link_libraries(runtime_core_archive PUBLIC
    logging
    scripting
    scene
    parser
    config
    renderer
    lslreader
    datawriter
    ecs
    experiment
)

# Components register themselves from static initializers (REGISTER_COMPONENT) in object files
# nothing else references. A plain static link drops those objects, and the parser then skips
# every component of that type without a word. Link `runtime_core`, never the archive itself.
add_library(runtime_core INTERFACE)
target_link_libraries(runtime_core INTERFACE "$<LINK_LIBRARY:WHOLE_ARCHIVE,runtime_core_archive>")

add_executable(NeuronIDE main.cpp)
target_link_libraries(NeuronIDE PRIVATE runtime_core)