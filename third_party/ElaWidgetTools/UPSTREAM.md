# ElaWidgetTools production source

- Upstream: https://github.com/Liniyous/ElaWidgetTools
- Pinned commit: `d4893194681999b76f03769ff5e49ffd8d17469c`
- Upstream archive SHA-256: `23e649125a78f5c8aa6e27ecc30eadf21d241d4863ff3d90adf5870deb1a9c2f`
- Upstream license: MIT; copyright (c) 2024 Liniyous. See `LICENSE`.

This directory vendors only the upstream `ElaWidgetTools/` production component,
including its private implementation, development helpers and Qt resources.
The upstream Example, documentation gallery, tests, root build project and
precompiled binaries are not included. `private/`, `Development/` and
`Development/Command/` are production build dependencies, despite their names.

## Qt 6.10 compatibility

The local source retains the verified Qt 6.10 compatibility patch in
`compat.patch`: 29 changed files, comprising 50 explicit enum-to-`QChar` casts
and two explicit includes. The patch uses the upstream repository-relative
`ElaWidgetTools/` path. It is already applied; do not apply it again to this
checkout. To reproduce it against an unmodified pinned source tree, apply it
from that tree's repository root (for example, `git apply compat.patch`).

AeroNest's root CMake project builds this production subdirectory directly,
enables Qt MOC/UIC/RCC locally, and links `Ela::WidgetTools`. It intentionally
does not use the upstream root CMake project or its example/default SDK path.
The supported build uses Qt **6.10.3 MSVC 2022 x64**, including matching Widgets
private development headers. Build and deploy the DLL with the same Qt SDK;
the library uses the private `qtabbar_p.h` API.

## Resources and icon attribution

Retain `ElaWidgetTools.qrc`, `Font/` and `Image/` when copying this source.
The resource collection includes the bundled font and images plus Fluent caret
icons. Microsoft Fluent UI System Icons is MIT-licensed, copyright (c) 2020
Microsoft Corporation. Original URLs, filenames and hashes remain in
`Image/Fluent/SOURCE.txt`, with the complete license in `LICENSE.txt` beside it.
AeroNest's portable package copies Ela's MIT license and the Fluent license and
source records into its `LICENSES/` directory.
