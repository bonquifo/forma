# ---------------------------------------------------------------- core library
add_library(forma_core STATIC
    core/Math.h core/Units.h
    core/Elements.h core/Elements.cpp
    core/Lattice.h core/Lattice.cpp
    core/Structure.h core/Structure.cpp
    core/SceneObjects.h core/SceneObjects.cpp
    core/Camera.h core/Camera.cpp
    core/Document.h core/Document.cpp
    core/Commands.h core/Commands.cpp
    science/Geometry.h science/Geometry.cpp
    science/Neighbors.h science/Neighbors.cpp
    science/Crystal.h science/Crystal.cpp
    science/Chemistry.h science/Chemistry.cpp
    science/ChemRDKit.h science/ChemRDKit.cpp
    science/Constraints.h science/Constraints.cpp
    science/Orbital.h science/Orbital.cpp
    science/Volume.h science/Volume.cpp
    science/Nucleus.h science/Nucleus.cpp
    science/Surface.h science/Surface.cpp
    science/Samples.h science/Samples.cpp
    io/Formats.h io/Formats.cpp io/CifFormat.cpp
    io/ProjectFile.h io/ProjectFile.cpp
    io/GlbExport.h io/GlbExport.cpp
    jobs/JobManager.h jobs/JobManager.cpp
)
target_include_directories(forma_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
file(GLOB FORMA_SAMPLE_FILES RELATIVE ${PROJECT_SOURCE_DIR}/resources/samples ${PROJECT_SOURCE_DIR}/resources/samples/*)
list(TRANSFORM FORMA_SAMPLE_FILES PREPEND ${PROJECT_SOURCE_DIR}/resources/samples/)
qt_add_resources(forma_core "forma_samples" PREFIX "/samples" BASE ${PROJECT_SOURCE_DIR}/resources/samples FILES ${FORMA_SAMPLE_FILES})
target_link_libraries(forma_core PUBLIC Qt6::Core Qt6::Concurrent Qt6::CorePrivate gemmi::gemmi_cpp)
target_compile_definitions(forma_core PUBLIC FORMA_VERSION="${PROJECT_VERSION}")
if(FORMA_WITH_RDKIT)
    target_compile_definitions(forma_core PUBLIC FORMA_HAVE_RDKIT=1)
    target_link_libraries(forma_core PRIVATE
        RDKit::SmilesParse RDKit::FileParsers RDKit::GraphMol RDKit::DistGeomHelpers RDKit::ForceFieldHelpers
        RDKit::ForceField RDKit::CIPLabeler RDKit::MolTransforms RDKit::SubstructMatch RDKit::RDGeneral RDKit::RDGeometryLib)
endif()

# ---------------------------------------------------------------- render + app
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/render/CMakeLists.txt)
    add_subdirectory(render)
endif()
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/app/CMakeLists.txt)
    add_subdirectory(app)
endif()
