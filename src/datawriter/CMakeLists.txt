add_library(datawriter OBJECT
    CSVFormatStrategy.cpp
    DataFormatStrategyFactory.cpp
    DataWriter.cpp
    EDFFormatStrategy.cpp
    ExclusiveOutputFile.cpp
    FIFFFormatStrategy.cpp
    SampleTimeline.cpp
    VoltageUnits.cpp
)

target_include_directories(datawriter PUBLIC 
    ${CMAKE_CURRENT_SOURCE_DIR}/../../include/datawriter
    ${CMAKE_CURRENT_SOURCE_DIR}/../../include/data_structures
)

target_link_libraries(datawriter PRIVATE concurrentqueue logging)
# PUBLIC: an OBJECT library's private link dependencies do not reach the
# executables its objects end up in.
target_link_libraries(datawriter PUBLIC edflib)
