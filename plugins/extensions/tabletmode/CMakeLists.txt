# Tablet Mode: a touch-friendly layout for drawing on a tablet (C++ port of the tablet_mode Python plugin).
set(kritatabletmode_SOURCES
    TabletModePlugin.cpp
    TmController.cpp
    TmSettings.cpp
    TmTheme.cpp
    TmIcons.cpp
    TmTopBar.cpp
    TmSidebar.cpp
    TmKapi.cpp
    TmWheel.cpp
    TmPopup.cpp
    TmPen.cpp
    TmTrTouch.cpp
    TmGestures.cpp
    TmNodes.cpp
    TmLayers.cpp
    TmLayerMenus.cpp
    TmDPad.cpp
    TmMeasure.cpp
    TmLasso.cpp
    TmGradient.cpp
    TmSmoothing.cpp
    TmAfterStroke.cpp
    TmDock.cpp
    TmToolGroups.cpp
    TmActions.cpp
    TmPreviews.cpp
    TmLibrary.cpp
    TmBrushEditor.cpp
    TmTlBridge.cpp
    TmOnion.cpp
    TmTimeline.cpp
    TmDocks.cpp
    TmFloatPanels.cpp
    TmReference.cpp
    TmNewDoc.cpp
    TmGallery.cpp
    TmSettingsPanel.cpp
    TmDialogs.cpp
    TmWebRefs.cpp
    )

# The test bridge (simulated finger / pen input for the automatic tests) is left out of Android builds.
if (NOT ANDROID)
    list(APPEND kritatabletmode_SOURCES TmTestBridge.cpp)
endif()

qt_add_resources(kritatabletmode_SOURCES
    tabletmode.qrc
)

kis_add_library(kritatabletmode MODULE ${kritatabletmode_SOURCES})
target_link_libraries(kritatabletmode kritaui kritalibkis Qt${QT_MAJOR_VERSION}::Svg Qt${QT_MAJOR_VERSION}::Sql)
if (NOT ANDROID)
    target_link_libraries(kritatabletmode Qt${QT_MAJOR_VERSION}::Test)
    target_compile_definitions(kritatabletmode PRIVATE TM_TEST_BRIDGE)
    target_include_directories(kritatabletmode PRIVATE ${Qt${QT_MAJOR_VERSION}Gui_PRIVATE_INCLUDE_DIRS})
endif()
if (ANDROID)
    target_link_libraries(kritatabletmode Qt${QT_MAJOR_VERSION}::AndroidExtras)
endif()
install(TARGETS kritatabletmode DESTINATION ${KRITA_PLUGIN_INSTALL_DIR})

# F9 turns Tablet Mode on and off. On Android F9 belongs to the S Pen plugin; there the mode is switched by touch.
if (ANDROID)
    set(TM_SHORTCUT "")
else()
    set(TM_SHORTCUT "F9")
endif()
configure_file(tabletmode.action.in ${CMAKE_CURRENT_BINARY_DIR}/tabletmode.action @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/tabletmode.action DESTINATION ${KDE_INSTALL_DATADIR}/krita/actions)
