add_executable(sample1 Shapes.cpp Shapes.h sample1.cpp)
target_link_libraries(sample1 lutra-3d)

if (LUTRA_3D_ENABLE_GLTF)
    add_executable(gltf-viewer gltf_viewer.cpp)
    target_link_libraries(gltf-viewer lutra-3d-gltf)
endif()
