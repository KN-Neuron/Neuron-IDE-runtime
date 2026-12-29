add_library(config OBJECT
    ConfigValidation.cpp
)

target_include_directories(config PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../../include/config
)
