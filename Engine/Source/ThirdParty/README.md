# Third-party libraries

Upstream files are unmodified. The `.vcxproj`, `.filters`, and `.props` files are ours.

| Library | Version | Commit | Source | License | Included | Notes |
|---|---|---|---|---|---|---|
| DirectXTex | may2026 | 4feb3e11a020f35b796fc769a74216a555d4f5ef | https://github.com/microsoft/DirectXTex | MIT | `DirectXTex/` library sources and `Common/d3dx12.h` (needed by `DirectXTexD3D12.cpp`) | Excluded: `BCDirectCompute.*`, `DirectXTexCompressGPU.cpp`, `DirectXTexD3D11.cpp` (need a D3D11 device). OpenMP is off. |
| fastgltf | v1.0.2 | b19b9b410bfe17be11cb64819b59ad1f6a9a18e2 | https://github.com/spnda/fastgltf | MIT | `include/`, `src/*.cpp` | Excluded: `src/fastgltf.ixx`. `src/exporter.cpp` is not built because it does not compile with `SIMDJSON_EXCEPTIONS=0`. Zero-copy file mapping on Windows is off. |
| ImGui | v1.93.1-docking | 144727fad6ded3055d388dadc4072c9c25ee1891 | https://github.com/ocornut/imgui | MIT | `im*.h`, `im*.cpp`, Win32 and DX12 backends | Excluded: other backends, `misc/`, examples, docs. Import `ImGui.props` in projects that include `imgui.h`. |
| ImGuizmo | 1.10 | b796ac3b861afc6e91ca74e4611effd9c9527367 | https://github.com/CedricGuillemet/ImGuizmo | MIT | `src/ImGuizmo.h`, `src/ImGuizmo.cpp` | Excluded: other widgets, example. Include `imgui.h` before `ImGuizmo.h`. |
| MikkTSpace | 1.0 | 3e895b49d05ea07e4c2133156cfa94369e19e409 | https://github.com/mmikk/MikkTSpace | zlib | `mikktspace.h`, `mikktspace.c` | `LICENSE` is a copy of the notice in the two files. |
| RenderDoc | v1.47 | b0e1370309f7d7bf986a73830446ca39d9b8c1fd | https://github.com/baldurk/renderdoc | MIT | `renderdoc/api/app/renderdoc_app.h` | Header only, no project |
| simdjson | v5.3.0 | 34f8a72e512a4b3e1c88797d4152b474b6a26dc2 | https://github.com/simdjson/simdjson | Apache-2.0 or MIT | Single-file release (`simdjson.h`, `simdjson.cpp`) | Version pinned by fastgltf. Built with `SIMDJSON_EXCEPTIONS=0`. Import `simdjson.props` in projects that include it. |
| simdutf | v9.3.3 | 59589cd3df6823cbfdbd253cde3377e7c3e1fe9b | https://github.com/simdutf/simdutf | Apache-2.0 or MIT | Single-file release (`simdutf.h`, `simdutf.cpp`) | Version pinned by fastgltf. Only base64 is enabled. Import `simdutf.props` in projects that include it. |

DXC is not in the repository. The headers and DLLs come from the Windows SDK.
