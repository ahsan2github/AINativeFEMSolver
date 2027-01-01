# QML module FEM3D.Workbench: the QML files and the view models they are bound to.
set_source_files_properties(Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(../icons/femi3d.png PROPERTIES QT_RESOURCE_ALIAS femi3d.png)

qt_add_library(fem3d_ui STATIC)
qt_add_qml_module(fem3d_ui
    URI FEM3D.Workbench
    VERSION 1.0
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/FEM3D/Workbench"
    QML_FILES
        Main.qml
        Theme.qml
        ButtonChrome.qml
        IconGlyph.qml
        PushButton.qml
        StyledTextField.qml
        StyledComboBox.qml
        StyledSpinBox.qml
        StyledCheckBox.qml
        SegmentedToggle.qml
        MainMenu.qml
        ContextTabBar.qml
        CommandForm.qml
        DefineSurface.qml
        FormField.qml
        ResultsPane.qml
        LlmSettings.qml
        SolverSettings.qml
        PathField.qml
        ArrowButton.qml
        ChatBox.qml
        Conversation.qml
        OutputDrawer.qml
        OutputScrollBar.qml
        PartView.qml
        ChatMessage.qml
    RESOURCES
        ../icons/femi3d.png
    SOURCES
        ../src/viewmodels/chatviewmodel.h ../src/viewmodels/chatviewmodel.cpp
        ../src/viewmodels/commandsviewmodel.h ../src/viewmodels/commandsviewmodel.cpp
        ../src/viewmodels/geometryviewmodel.h
        ../src/view/partviewitem.h ../src/view/partviewitem.cpp
        ../src/viewmodels/settingsviewmodel.h ../src/viewmodels/settingsviewmodel.cpp
)
target_include_directories(fem3d_ui PUBLIC ../src/viewmodels ../src/view)
target_link_libraries(fem3d_ui PUBLIC FEM3D::AppCore FEM3D::PartViewer Qt6::Quick Qt6::OpenGL)
