# ODFF tests

Configure CMake with a build directory named build first. From the source folder, compile each test with C++17. Keep assertions enabled.

```sh
g++ -std=c++17 -Isrc -Ibuild/_deps/stb-src tests/export_stream_tests.cpp src/DffExporter.cpp src/RenderWareReader.cpp src/CollisionBuilder.cpp -o export_tests
./export_tests
g++ -std=c++17 -Isrc -Ibuild/_deps/stb-src tests/project_tests.cpp src/RenderWareReader.cpp src/TxdReader.cpp -o project_tests
./project_tests
g++ -std=c++17 -Isrc -Ibuild/_deps/stb-src tests/mesh_tests.cpp src/RenderWareReader.cpp src/TxdReader.cpp -o mesh_tests
./mesh_tests
g++ -std=c++17 -Isrc -Ibuild/_deps/stb-src tests/map_light_tests.cpp -o map_light_tests
./map_light_tests
g++ -std=c++17 -Isrc -Ibuild/_deps/stb-src tests/vertex_editor_tests.cpp -o vertex_tests
./vertex_tests
g++ -std=c++17 -Isrc -Ibuild/_deps/stb-src tests/txd_regression.cpp src/TxdReader.cpp -o txd_tests
mkdir -p txd_test_output
./txd_tests txd_test_output
g++ -std=c++17 -Isrc -Ibuild/_deps/stb-src tests/effect_preview_regression.cpp -o light_tests
./light_tests
```

The mesh test also accepts paths to COL3 samples with a mesh named samp. It moves the first vertex, checks undo and redo, and reopens both exports and a temporary project.

The OpenGL test uses GLFW 3.4 with OSMesa.

```sh
g++ -std=c++17 -Isrc -Ibuild/_deps/stb-src tests/corona_render_regression.cpp src/OpenGLRenderer.cpp src/Camera.cpp src/TxdReader.cpp $(pkg-config --cflags --libs glfw3 osmesa) -o sprite_tests
./sprite_tests
```

## Ped poses

Configure CMake with a build directory named build first. From the source folder, use your own SA ped.ifp and two ped models.

```sh
g++ -std=c++17 -Isrc -Ibuild/_deps/stb-src tests/pose_tests.cpp src/DffExporter.cpp src/RenderWareReader.cpp src/PedPose.cpp src/CollisionBuilder.cpp -o testpose
./testpose ped.ifp army.dff second.dff
```

Build ifp_import_tests.cpp in place of main.cpp with assertions enabled. Pass an IFP, a COL3 file and a ped DFF in that order.
