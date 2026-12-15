# Fragmentoy

Fragmentoy is just another [Shadertoy](https://www.shadertoy.com/)-compatible desktop application for Windows and Linux. It is a lightweight, local playground for writing, running, and experimenting with fragment shaders, with a particular focus on developer workflows and collaboration between humans and AI agents. Fully vibe-coded, questionable amounts of human review.

Fragmentoy is an independent project and is not affiliated with Shadertoy.

## Scope

The following areas define the direction of the project, including features still under development:

- **Git-friendly projects.** Shader sources are stored in separate, plain-text GLSL files, while project settings are stored in JSON. This makes projects easy to version, diff, review, and edit with external tools.
- **Shader passes.** Image, Common, Buffer A–D, generated Cube A and generated Volume A, and procedural Sound can be combined in a project.
- **Shader debugging.** Beyond compilation diagnostics, the goal is to make it easier to inspect intermediate shader values and understand what happens at individual pixels.
- **GPU debugging and profiling.** Enable shader developers to use established GPU debugging and profiling tools, such as RenderDoc and NVIDIA Nsight Graphics, with Shadertoy-compatible projects.
- **MCP integration.** A local Model Context Protocol (MCP) server allows compatible agents to interact with the editor, manage projects, edit shader code, and retrieve compilation diagnostics. See [MCP documentation](doc/MCP.md) for setup and available tools.
- **Usability for both humans and agents.** Fragmentoy aims to be comfortable for manual shader development while providing straightforward file formats and programmatic access for agent-assisted workflows. Neither workflow should come at the expense of the other.

The experimental [Firefox Browser Bridge extension](browser-extension/README.md) exchanges projects with the native application over a local connection.

## Out of scope

- Automated downloading, scraping, or bulk collection of shaders from Shadertoy.
- Automated publishing or mass uploading of shaders to Shadertoy.
- Extensive integration with the online Shadertoy API. Little to no support for the Shadertoy web API is planned.

Fragmentoy is a local creative tool, not an automation client for the Shadertoy website.

## Build

Requirements:

- Git
- CMake 3.25 or newer
- Python 3 (for SPIRV-Tools build-time code generation)
- A C++20-compatible compiler
- GNU Make and a POSIX shell (`sh`) for the FFmpeg build
- NASM for FFmpeg's x86/x86-64 assembly optimizations
- An OpenGL 4.3 Core-capable graphics driver
- Platform development dependencies required by GLFW and the native file dialog library

Most third-party dependencies are included as Git submodules.

```sh
git clone --recurse-submodules --shallow-submodules https://github.com/sergeyext/fragmentoy.git
cd fragmentoy
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

If you already have a clone, initialize and update its submodules with:

```sh
git submodule update --init --recursive
```

On Linux, `FT_X11` and `FT_WAYLAND` select the window backends. Each accepts
`ON` (require its development dependencies), `OFF`, or `AUTO` (enable when
available). Defaults are `FT_X11=ON` and `FT_WAYLAND=AUTO`. Both backends can
be enabled in one build; at least one must be enabled. For example, configure
with `-DFT_X11=ON -DFT_WAYLAND=OFF` for an X11-only build.

FFmpeg's minimal static decoding libraries are built in the CMake build directory,
not in its submodule. The FFmpeg link test uses them directly; no FFmpeg
command-line tools are needed at runtime. On Windows, use MSYS2's
POSIX shell and GNU Make (put its `usr/bin` on PATH along with NASM).
For MSVC builds, also use a Visual Studio developer environment with
`cl.exe` and the Microsoft linker available. FFmpeg requires source and
build paths without spaces.

With GNU Make as the CMake generator, FFmpeg inherits the parent make
jobserver and its parallelism limit. With other generators, set
`CMAKE_BUILD_PARALLEL_LEVEL` to a positive integer to pass the same job
limit to FFmpeg, for example:

```sh
CMAKE_BUILD_PARALLEL_LEVEL=8 cmake --build build --config Release
```

In PowerShell, set `$env:CMAKE_BUILD_PARALLEL_LEVEL = "8"` before running
the build. A command-line `--parallel N` alone is not propagated to FFmpeg
by non-Make generators; without the environment variable, FFmpeg uses
one job. The separate schedulers do not share a global job budget.

### SPIR-V compilation

SPIR-V compilation is off by default. Enable it in the Tools menu to save the preference,
then Fragmentoy will use it when the current OpenGL driver supports OpenGL 4.6 or
`GL_ARB_gl_spirv` with the required shader binary format and functions. Otherwise it uses GLSL.
Use `--spirv` to enable the backend for one launch, or `--no-spirv` to disable it for one
launch. These options do not change the saved preference and cannot be combined. If
`--spirv` is requested on unsupported hardware, Fragmentoy prints a warning and starts with GLSL.

### Portable distribution

Copy the built executable together with its staged resources directory to the target computer:

```text
Fragmentoy/
    fragmentoy[.exe]
    resources/
```

Launch the executable from that directory or any other working directory. Keep the complete
`resources/` tree beside it. The target computer needs a compatible OS and architecture,
an OpenGL 4.3 Core driver, and the system runtime libraries used by the build. On Linux this
includes the selected X11/Wayland and native dialog libraries; on Windows it includes the
runtime libraries required by the compiler and build configuration. These libraries and GPU
drivers are not bundled by the build.

### Instrumented builds

Developers using GCC or Clang can enable AddressSanitizer (ASan) and UndefinedBehaviorSanitizer (UBSan) with the `SANITIZE` CMake option:

```sh
cmake -S . -B build-sanitize -DCMAKE_BUILD_TYPE=Debug -DSANITIZE=ON -DBUILD_TESTING=ON
cmake --build build-sanitize --config Debug --parallel
ctest --test-dir build-sanitize -C Debug --output-on-failure
```

GPU tests require a working desktop OpenGL context.

The in-process project integration suite can be run separately with
`ctest --test-dir build -C Debug -R '^fragmentoy_project_integration_tests$' --output-on-failure`.
On image mismatch it writes `actual.png`, `expected.png`, and `diff.png` under
`build/test_artifacts/`, in directories unique to the test. The diff amplifies component errors fourfold;
alpha errors are visible in RGB, and non-overlapping pixels are magenta or cyan.

## Contributing

Issues, pull requests, bug reports, feature suggestions, documentation improvements, and feedback are all welcome. We appreciate any help, whether you are a shader artist, a graphics programmer, or simply someone who enjoys experimenting with shaders.

- [Report an issue or suggest a feature](https://github.com/sergeyext/fragmentoy/issues)
- [Submit a pull request](https://github.com/sergeyext/fragmentoy/pulls)

For development guidelines, see [AGENTS.md](AGENTS.md) and [ARCHITECTURE.md](ARCHITECTURE.md).

## Responsible use

Please respect the spirit of the Shadertoy community. It is a place for creativity, experimentation, learning, and sharing ideas.

Use AI as a creative and technical tool, not as a substitute for curiosity, understanding, or artistic intent. Experiment, learn from the results, refine your work, and give credit where it is due.

Please do not flood Shadertoy with AI slop generated from a single prompt and published without meaningful human input or refinement. Share work that you have thoughtfully developed and that brings something of value to the community.

When publishing on Shadertoy, please honestly indicate the extent of AI involvement by selecting the appropriate AI usage category.

## Security and disclaimer

The application includes network-facing functionality, such as an MCP server and an HTTP/WebSocket server. These components increase the application's attack surface and have not undergone a formal security audit.

Potential vulnerabilities may result in unauthorized access, arbitrary code execution with the privileges of the running application, disclosure of local data, modification or corruption of shader projects, or other unintended consequences.

Both servers listen exclusively on the local loopback interface. However, this does not eliminate security risks posed by local processes or browser extensions. Enable network services only when needed, do not run Fragmentoy with elevated privileges, and keep backups of important projects.

## License and third-party assets

Fragmentoy's own source code is licensed under the [MIT License](LICENSE). Third-party dependencies and assets retain their respective licensing terms.

The bundled Shadertoy texture files were obtained from the [brisingre/shadertoy-media](https://github.com/brisingre/shadertoy-media) repository.

The packaged video previews are first frames derived from the bundled videos. The source and licensing of those videos have not been independently verified; `resources/LICENSE` contains an unverified claim about the resources.

All textures originate from the Shadertoy media library and are included solely for shader compatibility. They are not part of Fragmentoy, remain the property of their respective copyright holders, and are not relicensed by this project.
