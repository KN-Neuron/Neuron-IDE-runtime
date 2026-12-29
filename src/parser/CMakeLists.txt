add_library(parser OBJECT
    ConfigParser.cpp
    SceneParser.cpp
)

target_include_directories(parser PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../../include/parser)

target_link_libraries(parser PUBLIC scene config)
target_link_libraries(parser PRIVATE logging nlohmann_json::nlohmann_json)
