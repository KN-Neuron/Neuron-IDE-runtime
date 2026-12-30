add_library(ecs OBJECT
        Common.cpp
        Component.cpp
        Resource.cpp
        ResourceStorage.cpp
        SystemScheduler.cpp
        Scene.cpp
)

target_include_directories(ecs PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/../../include
)

target_link_libraries(ecs PRIVATE logging)
