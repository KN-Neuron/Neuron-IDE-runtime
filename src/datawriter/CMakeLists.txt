add_library(datawriter OBJECT
    CSVFormatStrategy.cpp
    DataFormatStrategyFactory.cpp
    DataWriter.cpp
    ExclusiveOutputFile.cpp
    MATFormatStrategy.cpp
)

target_include_directories(datawriter PUBLIC 
    ${CMAKE_CURRENT_SOURCE_DIR}/../../include/datawriter
    ${CMAKE_CURRENT_SOURCE_DIR}/../../include/data_structures
    ${CMAKE_CURRENT_SOURCE_DIR}/../../include/logging
)

target_link_libraries(datawriter PRIVATE concurrentqueue logging PUBLIC PkgConfig::MATIO)
