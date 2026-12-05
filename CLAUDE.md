# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

A kirikiri Z (吉里吉里Z) plugin (`krkreffekseer.dll`) that plays [Effekseer](https://effekseer.github.io/)
effect projects (`.efk` / `.efkefc`) on the **OpenGL ES context supplied by the host**.
The plugin never creates a GL/EGL context of its own — it receives a `GLGetProcAddress`
function pointer from a host object (e.g. `GLESAdaptor` of the sibling `../gles` plugin)
and renders into whatever is current.

The TJS class layout deliberately mirrors the Live2D plugin (`../live2d`):
`EffekseerDevice` (per GL context) / `EffekseerEffect` (shared resource) /
`EffekseerPlayer` (one playing instance).

## Build

```sh
cmake --preset x64-windows           # or x86-windows
cmake --build build/x64-windows --config Release
```

Effekseer is no longer a submodule — `cmake/EffekseerLib.cmake` pulls it in with
**FetchContent** (pinned commit, `GIT_SUBMODULES ""` so none of its nested 3rdParty
submodules are fetched) during configure, into `build/<preset>/_deps/effekseer-src`.
The source is the `sdlgpu` branch of the fork `wtnbgo/Effekseer` (upstream + the SDL_GPU renderer,
until it is contributed upstream).
To build against a local checkout instead, pass
`-DFETCHCONTENT_SOURCE_DIR_EFFEKSEER=<path>` and no download happens.

`Makefile` wraps the same (`make prebuild` / `make build` / `make clean`), auto-selecting
the preset from the OS. `VCPKG_ROOT` must be set. There is **no unit test suite and no
linter**; `manual.tjs` is API documentation, not runnable. `data/startup.tjs` *is* runnable
and is the actual smoke test (see "Verifying" below).

The `x86-windows` preset uses `"architecture": {"strategy": "external"}`, so CMake does
**not** switch toolchains — configure and build it from an x86 developer environment
(`vcvarsall.bat x86`). Building it from an x64 shell silently produces an x64 DLL in
`build/x86-windows/`, and kirikiri Z then fails with "プラグインを読み込めません".
Check with `dumpbin /headers <dll> | findstr machine`.

## Verifying

`data/startup.tjs` renders a sample effect and can screenshot itself:

```sh
python data/fetch_samples.py    # Laser01 + 3 textures (~28KB) into data/samples/ (untracked)
krkrz64 data -shot=verify
```

It writes `data/verify.png` (effect composited over a reference grid) and exits; the log
shows `backend=gl` / `backend=sdlgpu`. The render host is the engine's built-in `GLCompositor`
(works on GL and GPU-mode engines, Windows / Linux / macOS); only engines without it fall back to
`krkrgles.dll`'s `GLESAdaptor` (`createGLHost()`, also used by `motiontest.tjs`). The plugin DLL is
found through the engine's normal search (data → exe folder → `plugin64/`). The effect
(`Laser01.efkefc`) comes from `data/fetch_samples.py`, which downloads it from upstream
effekseer/Effekseer `Examples/Resources/` at a pinned commit (MIT) and checks size + sha256; the
textures are Git LFS objects, so they come from `media.githubusercontent.com`, not `raw`. If
`samples/` is empty, `startup.tjs` falls back to the FetchContent tree
`build/<preset>/_deps/effekseer-src` of both a standalone plugin build (`../build`) and the krkrz_dev
umbrella build (`../../../../build`) — not visible on hosts that build inside a Docker volume;
override with `-efkfile=`. Old SJIS-default engines need `-readencoding=UTF-8`.

Sibling directories required (not vendored): `../tp_stub` (provides `krkrz.cmake` and the
`krkrz_plugin()` macro; override with `-DTPSTUB_DIR=`) and `../ncbind`.

Both `x64-windows` and `x86-windows` must keep building — kirikiri Z ships as 32-bit in
many projects, and the 32-bit path is the one where the `khrplatform.h` typedef fix matters.

## Architecture

### Getting Effekseer onto GLES without patching it

This is the crux of the project. Effekseer's GL renderer, when `_WIN32` is defined, is
hard-wired to desktop GL: it includes `<GL/gl.h>`, `#pragma comment(lib, "opengl32.lib")`,
and resolves every extension through `wglGetProcAddress`. None of that works against
kirikiri's ANGLE-backed GLES 3 context.

`cmake/EffekseerLib.cmake` fetches Effekseer (FetchContent, `SOURCE_SUBDIR` pointed at a
CMakeLists-free directory so the upstream project is *populated but never* `add_subdirectory`d)
and builds the runtime as three targets (`efk_core` / `efk_renderer_common` / `efk_renderer_gl`)
from its sources — **not** via the upstream `CMakeLists.txt`, which drags in
Tool/Examples/DX/Vulkan/LLGI — and applies three substitutions. Nothing in the fetched
Effekseer tree (`build/<preset>/_deps/effekseer-src/`) is modified:

1. `compat/` goes first on the include path, so `<GLES3/gl3.h>` and `<GL/gl.h>` resolve to
   shims that pull in `glad/gles2.h`. Every GL call becomes a glad function pointer.
   (`<GL/gl.h>` still matters even in the GLES3 configuration because
   `EffekseerRendererGL.Base.h` includes `<GL/glu.h>`, which includes `<GL/gl.h>`.)
2. `compat/EffekseerGLHook.h` is force-included (`/FI`) into `efk_renderer_gl` and macro-
   replaces `wglGetProcAddress` with `TVPEffekseerGLGetProcAddress` (`src/GLHook.cpp`).
   The header includes `windows.h` *before* defining the macro, so wingdi's own declaration
   stays intact and only call sites are rewritten.
3. `__EFFEKSEER_RENDERER_GLES3__` is defined `PUBLIC`, which trips Effekseer's existing
   guards around desktop-only calls (`glDrawBuffer` in `GraphicsDevice.cpp`). It must be
   `PUBLIC` because the plugin's own TUs include the same headers and have to agree.

Note that even with `__EFFEKSEER_RENDERER_GLES3__` defined, `GLExtension.cpp` still takes
its `#if _WIN32` branch for the actual proc loading — that is intentional and is exactly
the path the `/FI` hook intercepts.

Verification that this worked: `dumpbin /dependents` on the built DLL lists only
`KERNEL32.dll`. If `opengl32.dll`, `libGLESv2.dll`, or `libEGL.dll` ever appear there,
one of the three substitutions has broken.

### Things that bite

- **The host's offscreen buffer has an uninitialized depth attachment.** `krkrgles`'
  `capture()` clears colour and stencil but *not* depth, and its FBO carries a
  `GL_DEPTH24_STENCIL8` renderbuffer. Effect nodes authored with ZTest on then fail the
  depth comparison and **nothing renders at all — with no GL errors**. `onBeginScene()`
  clears depth to 1.0 for this reason (`clearDepth` property). This cost a long debugging
  session; if effects ever go invisible again, check depth state first.
- **`krkrgles` readback does not preserve alpha** — the destination layer comes back with
  A=0 even for an opaque clear. Composite the result with `ltAdditive` / `omAdditive`.

- **`glMapBuffer` does not exist in GLES**, but Effekseer marks it `GET_PROC_REQ` and
  aborts initialization when it fails to resolve. `TVPEffekseerGLGetProcAddress` retries
  with `OES`/`EXT`/`ANGLE`/`ARB`/`NV` suffixes and, as a last resort, hands back a stub
  for `glMapBuffer`. This is safe only because `GLExt::IsSupportedMapBuffer()` is dead code
  in the renderer (only `IsSupportedBufferRange()` is consulted) — recheck if that changes.
- **Update/draw ordering.** `Manager::DrawHandle` reads `renderingDrawSetMaps_`, the
  snapshot produced by `Flip()` (called from `BeginUpdate`/`Update`). So parameters must be
  pushed to the handle *before* the update, and nothing shows until the first update after
  `play()`. That is why every placement setter in `EffekseerPlayer` calls `applyMatrix()`
  immediately rather than deferring to `render()`.
- **`onEndScene()` must run before the host reads the framebuffer back.** Effekseer batches
  sprites and flushes them in `EndRendering()`. Host integrations that follow the Live2D
  pattern call `endScene` once per frame from a global "gles end" hook, which
  happens *after* the readback — the geometry then lands in whatever framebuffer is current
  and nothing appears, with no GL error and a healthy-looking draw-call count. Close the
  scene inside the capture callback instead. (`AffineSourceEffekseer.tjs` in the
  makeworld engine does this.)
- **Draw-call counters are cumulative.** `Renderer::GetDrawCallCount()` is only reset by
  the explicit `ResetDrawCallCount()`, not by `BeginRendering()`. A monotonically rising
  count is normal and says nothing about begin/end pairing.
- **Coordinate mapping.** Placement is in **screen-centre-origin pixels** (X right, Y down),
  matching the Live2D plugin — not kirikiri's top-left layer coordinates.
  Centre-origin `(x, y)` ↔ Effekseer world `(x, -y)`, and the default camera sits at
  `(0, 0, d)` so no offset is needed in the model matrix. The 2×2 part of the placement
  affine is conjugated by `diag(1,-1)`, which preserves the determinant — the effect is not
  mirrored, only re-oriented. See `applyMatrix()` / `updateMatrices()`.
- **`OrthographicRH` from Effekseer maps z to 0..1 (D3D convention).** GL wants -1..1, so
  `MakeOrthographicRH_OpenGL()` in `Effect.cpp` builds the ortho matrix by hand. Perspective
  uses Effekseer's own `PerspectiveFovRH_OpenGL`.
- **ncbind requires the declared argument count.** `doInvoke` rejects calls with
  `numparams < ArgsCount`, so C++ default arguments do *not* become optional TJS arguments.
  Optional parameters (`load(file[, magnification])`, `play([startFrame])`) are implemented
  as `RawCallback` handlers that inspect `numparams` themselves.
- **TJS block comments nest.** A `/*` inside a `/** ... */` doc comment opens a second
  level and swallows the rest of the file ("comment not terminated at EOF"). Do not write
  glob patterns like `motion/*.json` inside block comments.
- **Sub-frame spawning samples an interpolated parent matrix.** When a node's position is
  driven per frame (dynamic parameter or FCurve) and the generation interval is under one
  frame, a few particles land off the intended path. It is identical whether the value comes
  from a formula or from a replayed timeline, so it is not a host-side bug.
- **`iTJSBinaryStream::GetPosition()` is declared but not defined in tp_stub.** `KrkrFileReader`
  tracks the position itself.
- **ncbind cannot bind `const ttstr&` parameters.** `paramsFunctor` fails to instantiate for
  reference-to-const arguments; take `ttstr` by value in anything registered with `NCB_METHOD`.
- **`player.effect` is only set when the player was given a shared `EffekseerEffect`.**
  `player.load()` builds a private one that has no TJS wrapper. `player.meta` /
  `player.readMeta()` / `setDynamicInputByName()` bridge to it so both load paths work;
  `player.effect` itself stays void.
- **Device rebuilds invalidate resources.** `setCapacity()` / `premultipliedAlpha` destroy
  and recreate the manager and renderer. `EffekseerDevice` carries a generation counter;
  `EffekseerEffect` records it at load time and drops its `EffectRef` when it no longer
  matches, so stale effects fail cleanly instead of crashing.
- **Unreadable assets render silently without them.** If a texture/model file exists but
  cannot be decoded (e.g. a Git LFS pointer left by a clone without LFS — FetchContent's
  Effekseer tree has exactly that for `Examples/Resources/Texture/*.png`), Effekseer just
  draws without it (particles become flat quads). `EffekseerDevice::create()` wraps the
  renderer's texture / model loaders in `WarnTextureLoader` / `WarnModelLoader`
  (`src/Effect.cpp`), which log `[krkreffekseer] cannot load texture|model: <path>` as a
  warning regardless of `verbose`. Missing files are reported separately by
  `KrkrFileInterface` (`resource not found`).
- **Vendored glad is modified** in two places (32-bit `khronos_ssize_t`, standalone loader
  disabled). Both are commented in-file and listed in README.md. Re-generating glad means
  re-applying them.

### Asset bundles (.efkzip)

An Effekseer effect is `.efkefc` + textures/models, so a single-file bundle matters for
packaging. `.efkzip` is a plain ZIP of the effect and its resources, mirroring how the
Live2D plugin handles `.l2d` (see `../live2d/zipinfo.{h,cpp}` — the minizip-ng I/O
callback approach here is copied from it).

A `.efkzip` may also carry **`effect.json`**, read automatically on load and exposed as
`effect.meta` (picojson -> TJS dictionary). Only two keys are given meaning — `dynamicInputs`
(registered as the name->index table behind `setDynamicInputByName`) and `motions` (a list of
side-car files readable with `readMeta()`); everything else is passed through untouched. This
exists because **an effect binary does not retain dynamic-parameter names** — only default
values and compiled bytecode — so names have to travel beside it. picojson is pulled in with
`find_path` rather than `find_package`: it is header-only and ships no CMake config, matching
how krkrz_dev consumes it.

`EffekseerZip` (`src/EffectZip.{h,cpp}`) drives minizip-ng through `iTJSBinaryStream`, so
a `.efkzip` inside an XP3 archive opens fine. On load, `materialPath` is set to
`"<zip storage name>/"`; Effekseer then requests resources with that prefix, and
`KrkrFileInterface` recognises the prefix and serves them from the registered zip.
The zip is only registered for the duration of `Effect::Create` / `ReloadResources`.

### GPU mode (SDL_GPU)

When the engine runs in GPU mode (`TVPGpuGetDevice()` non-null), `EffekseerDevice` skips glad and
builds `EffekseerRendererSDLGPU` (a renderer added to the Effekseer fork — SDL3 + Effekseer only,
meant to be upstreamable, so never put krkrz-specific code in it). `onBeginScene` borrows the
engine's command buffer (`TVPGpuBeginExternal`) and current target (`TVPGpuGetCurrentTarget`),
owns its own depth texture, and uses D3D-style projections (`PerspectiveFovRH` / `OrthographicRH`,
z 0..1); `onEndScene` calls `EndRendering` then `TVPGpuEndExternal`. Output is always premultiplied.
Built when `KRKREFFEKSEER_GPU` (default ON for KRKRZ_VARIANT=SDL except Apple/Android/wasm) and the
fetched Effekseer tree has `Dev/Cpp/EffekseerRendererSDLGPU`; otherwise it is dropped with a warning.
GL calls (`getGLError` etc.) must stay guarded by `mGpu` — glad is not loaded in GPU mode.

### File map

- `src/Effect.{h,cpp}` — the three TJS classes and all ncbind registration
- `src/EffectFile.{h,cpp}` — `Effekseer::FileInterface` over `TVPCreateStream`
  (XP3-aware, resolves `.efkzip` entries, falls back to basename lookup)
- `src/EffectZip.{h,cpp}` — ZIP reader for `.efkzip` (minizip-ng via vcpkg manifest)
- `src/GLHook.{h,cpp}` — glad load + `wglGetProcAddress` replacement
- `compat/` — include shims and the `/FI` hook header
- `cmake/EffekseerLib.cmake` — Effekseer runtime build definition
