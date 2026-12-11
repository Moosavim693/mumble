cmake_minimum_required(VERSION 3.21)

project(share-helper VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 6.8+: QWebEnginePermission. 6.7+: desktopMediaRequested (screen/window picker).
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Network WebEngineCore WebEngineWidgets WebChannel)
qt_standard_project_setup()

qt_add_executable(share-helper WIN32
    src/main.cpp
    src/HelperWindow.cpp src/HelperWindow.h
    src/ScreenPicker.cpp src/ScreenPicker.h
    src/IpcServer.cpp src/IpcServer.h
    src/AppSchemeHandler.cpp src/AppSchemeHandler.h
)

qt_add_resources(share-helper "pages"
    PREFIX "/pages"
    BASE "src/pages"
    FILES src/pages/capture-test.html src/pages/home.html
)

target_link_libraries(share-helper PRIVATE
    Qt6::Widgets
    Qt6::Network
    Qt6::WebEngineCore
    Qt6::WebEngineWidgets
    Qt6::WebChannel
)

target_compile_definitions(share-helper PRIVATE SHARE_HELPER_VERSION="${PROJECT_VERSION}")

install(TARGETS share-helper RUNTIME DESTINATION bin)
