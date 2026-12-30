add_library(experiment OBJECT
    Experiment.cpp
    components/Blink.cpp
    components/Lifetime.cpp
    components/MarkerEmitter.cpp
    components/Sprite.cpp
    components/Text.cpp
    components/Transform.cpp
    systems/Visibility.cpp
)

target_include_directories(experiment PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../../include)
target_include_directories(experiment PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(experiment PUBLIC ecs scene)
target_link_libraries(experiment PRIVATE logging)
