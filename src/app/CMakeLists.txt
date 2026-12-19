# ---------------------------------------------------------------- FORMA application
# Controller, models and file/action logic live in a static library so the
# integration tests can drive exactly the code the application runs.
add_library(forma_appcore STATIC
    AppController.h AppController.cpp
    AppInspector.cpp AppActions.cpp AppFiles.cpp AppGraphics.cpp
    SceneTreeModel.h SceneTreeModel.cpp
    SavedViewsModel.h SavedViewsModel.cpp
    Updater.h Updater.cpp UpdateInstall.h UpdateInstall.cpp
)
target_include_directories(forma_appcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(forma_appcore PUBLIC forma_render forma_core
    Qt6::Quick Qt6::QuickControls2 Qt6::Svg Qt6::Concurrent Qt6::Network Qt6::GuiPrivate)
target_compile_definitions(forma_appcore PRIVATE FORMA_UPDATE_URL="${FORMA_UPDATE_URL}")
if(WIN32)
    target_link_libraries(forma_appcore PUBLIC dwmapi psapi)
endif()

# version resource from project(FORMA VERSION ...), the single source of the version number
configure_file(${PROJECT_SOURCE_DIR}/packaging/forma.rc.in ${CMAKE_CURRENT_BINARY_DIR}/forma.rc @ONLY)
qt_add_executable(forma WIN32
    main.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/forma.rc
)
set_target_properties(forma PROPERTIES OUTPUT_NAME "FORMA")
target_link_libraries(forma PRIVATE forma_appcore)

file(GLOB FORMA_QML_FILES CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/qml/controls/*.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/qml/inspectors/*.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/qml/dialogs/*.qml)
set_source_files_properties(qml/Theme.qml qml/Actions.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# QML files live in sub-folders on disk but are served flat inside the module
foreach(f ${FORMA_QML_FILES})
    get_filename_component(n ${f} NAME)
    set_source_files_properties(${f} PROPERTIES QT_RESOURCE_ALIAS ${n})
endforeach()

qt_add_qml_module(forma
    URI FormaUI
    VERSION 1.0
    QML_FILES ${FORMA_QML_FILES}
    NO_RESOURCE_TARGET_PATH
    RESOURCE_PREFIX /qt/qml
)

# icons and bundled documents
file(GLOB FORMA_ICON_FILES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/resources/icons/*.svg)
qt_add_resources(forma "forma_icons" PREFIX "/icons" BASE ${PROJECT_SOURCE_DIR}/resources/icons FILES ${FORMA_ICON_FILES})
set(FORMA_DOC_FILES)
foreach(doc USER_GUIDE.md SHORTCUTS.md THIRD_PARTY_NOTICES.md PROJECT_SCHEMA.md)
    if(EXISTS ${PROJECT_SOURCE_DIR}/docs/${doc})
        list(APPEND FORMA_DOC_FILES ${PROJECT_SOURCE_DIR}/docs/${doc})
    endif()
endforeach()
if(FORMA_DOC_FILES)
    qt_add_resources(forma "forma_docs" PREFIX "/docs" BASE ${PROJECT_SOURCE_DIR}/docs FILES ${FORMA_DOC_FILES})
endif()

install(TARGETS forma RUNTIME DESTINATION .)
