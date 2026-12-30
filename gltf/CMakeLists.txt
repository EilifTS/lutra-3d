# cgltf, which has no CMakeLists.txt
FetchContent_Declare(
    cgltf
    GIT_REPOSITORY https://github.com/jkuhlmann/cgltf.git
    GIT_TAG v1.15
    GIT_SHALLOW ON
    EXCLUDE_FROM_ALL
    SYSTEM)
FetchContent_MakeAvailable(cgltf)

add_library(lutra-3d-gltf STATIC
    include/lutra-3d-gltf/Gltf.h
    include/lutra-3d-gltf/Model.h
    include/lutra-3d-gltf/internal/Triangles.h
    src/Accessors.h
    src/CgltfImplementation.cpp
    src/Extras.cpp
    src/Extras.h
    src/Gltf.cpp
    src/NodeReader.cpp
    src/NodeReader.h
    src/Triangles.cpp
)
target_include_directories(lutra-3d-gltf PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_include_directories(lutra-3d-gltf SYSTEM PRIVATE ${cgltf_SOURCE_DIR})
target_link_libraries(lutra-3d-gltf PUBLIC lutra-3d)
