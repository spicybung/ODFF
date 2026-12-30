cmake_minimum_required(VERSION 3.20)
project(ODFF VERSION 0.3.7 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(ODFF_OPENGL "Use GLFW and OpenGL" OFF)

include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

FetchContent_Declare(imgui
    URL https://codeload.github.com/ocornut/imgui/zip/v1.91.9
    URL_HASH SHA256=3fe9e93066e37c630cbbada821a45812cd86df0f21a476cf74c925e1b649878d
    TLS_VERIFY ON)
FetchContent_Declare(stb
    URL https://codeload.github.com/nothings/stb/zip/21866938dc8288aec83f31bb02e655a0d3847cd7
    URL_HASH SHA256=29989d2654989c2212bbecfe689c36f54a77b383d02fdf647c90ea6c1ebca396
    TLS_VERIFY ON)
FetchContent_MakeAvailable(imgui stb)
set(IMGUI "${imgui_SOURCE_DIR}")

function(copy_license source name)
    add_custom_command(TARGET ODFF POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${source}" "$<TARGET_FILE_DIR:ODFF>/${name}"
        VERBATIM)
endfunction()

add_executable(ODFF
    src/main.cpp src/PedPose.cpp src/Application.cpp src/Camera.cpp src/FileDialog.cpp
    src/ColLibraryReader.cpp src/CollisionBuilder.cpp src/DffExporter.cpp
    src/ModelDocument.cpp src/RenderWareReader.cpp src/TxdReader.cpp
    ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp
    ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp)
target_include_directories(ODFF PRIVATE src "${IMGUI}" "${stb_SOURCE_DIR}")
copy_license("${IMGUI}/LICENSE.txt" LICENSE.txt)
copy_license("${stb_SOURCE_DIR}/LICENSE" LICENSE-stb.txt)
if(WIN32)
    enable_language(RC)
    target_sources(ODFF PRIVATE src/ODFF.rc)
    target_compile_definitions(ODFF PRIVATE NOMINMAX UNICODE _UNICODE)
    target_link_libraries(ODFF PRIVATE comdlg32 shell32 user32 gdi32 ole32 uuid)
    set_target_properties(ODFF PROPERTIES WIN32_EXECUTABLE ON)
    if(MSVC)
        target_compile_options(ODFF PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
        target_link_options(ODFF PRIVATE /ENTRY:mainCRTStartup)
    elseif(MINGW)
        target_link_options(ODFF PRIVATE -static)
    endif()
endif()
if(WIN32 AND NOT ODFF_OPENGL)
    target_sources(ODFF PRIVATE src/DX9Renderer.cpp ${IMGUI}/backends/imgui_impl_win32.cpp ${IMGUI}/backends/imgui_impl_dx9.cpp)
    target_link_libraries(ODFF PRIVATE d3d9 imm32 dwmapi)
else()
    set(GLFW_BUILD_DOCS OFF)
    set(GLFW_BUILD_TESTS OFF)
    set(GLFW_BUILD_EXAMPLES OFF)
    set(GLFW_INSTALL OFF)
    FetchContent_Declare(glfw
        URL https://codeload.github.com/glfw/glfw/zip/3.4
        URL_HASH SHA256=a133ddc3d3c66143eba9035621db8e0bcf34dba1ee9514a9e23e96afd39fd57a
        TLS_VERIFY ON)
    FetchContent_MakeAvailable(glfw)
    copy_license("${glfw_SOURCE_DIR}/LICENSE.md" LICENSE-glfw.md)
    find_package(OpenGL REQUIRED)
    target_compile_definitions(ODFF PRIVATE ODFF_OPENGL)
    target_sources(ODFF PRIVATE src/OpenGLRenderer.cpp ${IMGUI}/backends/imgui_impl_glfw.cpp ${IMGUI}/backends/imgui_impl_opengl2.cpp)
    target_link_libraries(ODFF PRIVATE glfw OpenGL::GL)
endif()
