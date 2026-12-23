# Third-party components

### Workspace references and optional services

- [Toprail](https://github.com/CuO-kokomi/toprail): design, [Windows backdrop architecture](https://github.com/CuO-kokomi/toprail/blob/c735b050e2010fe6fa0e76bbf68ad4389eead38c/crates/toprail-platform/src/windows_backdrop.rs) and local status format reference. The glass surface is independently implemented in C++/WinRT and Qt. This package does not include a Toprail binary or require a running Toprail installation.
- [Google Translate](https://translate.google.com/) and [MyMemory](https://mymemory.translated.net/doc/spec.php) by Translated: optional online machine translation. No translation service is contacted on opening the panel.
- [LM Studio](https://lmstudio.ai/docs/developer/openai-compat/chat-completions) and [Ollama](https://docs.ollama.com/api/chat): optional locally operated model services. No model or server is bundled.
- [DeepSeek](https://api-docs.deepseek.com/) and [OpenAI](https://developers.openai.com/api/reference/resources/chat/subresources/completions/methods/create/): optional API services for translation with the user's own API key. Usage charges may apply. Review the [workspace guide](docs/CODEX.md) and the selected service's terms before submitting text.
- [Git for Windows](https://gitforwindows.org/) is optional for detailed repository status. AeroNest does not redistribute it.

### Agent marks

AeroNest uses these original assets only to identify the corresponding integrations. They are embedded locally, are not AeroNest branding and remain the property of their respective owners. No affiliation or endorsement is implied.

- Codex: [OpenAI](https://openai.com/brand/), white OpenAI Blossom from the [OpenAI brand kit](https://assets.ctfassets.net/kftzwdyauwt9/1HZOG40P2AQ264b9J2jklX/c16adce3ceff2f2c98669a1c5e100dd9/OpenAI-logos.zip) (PNG).
- Claude Code: [Claude official site icon](https://claude.com/icon.png) by Anthropic.
- Antigravity: [Google Antigravity logo](https://antigravity.google/assets/image/antigravity-logo.png).
- Hermes: [Hermes Agent](https://hermesagent.com/), [official site icon](https://web-assets.nousresearch.com/marketing/c4633ba9c7a6b3ed2eebe9b054bef96733aa7f23/assets/hermes-agent/icon.png) by Nous Research.
- DeepSeek Harness: [DeepSeek site icon](https://www.deepseek.com/favicon.ico).

## Optional settings host: Microsoft Edge WebView2

The default native settings panel does not use a browser. With AERONEST_WEBVIEW2_PACKAGE, the Windows x64 executable links the static
WebView2 loader from Microsoft.Web.WebView2 1.0.4402.50. The WebView2 browser
runtime is not redistributed. The package includes the SDK license as
`LICENSES/WebView2.txt` when built with this option. Source of the unmodified
SDK: https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.4402.50 .

## Qt

AeroNest uses dynamically linked Qt 6.10.3 (Core, Gui, Widgets, Network, Qt SVG and deployed plugins). Qt source and build instructions: https://code.qt.io/cgit/qt/qtbase.git/?h=v6.10.3 . Qt licensing: https://doc.qt.io/qt-6.10/licensing.html . The Qt LGPLv3/GPL texts and third-party terms are in LICENSES/. These files describe third-party components, not a newly selected license for AeroNest itself.

Windows system ICU (icuuc.dll/icu.dll) is supplied by Windows and is not copied from the author’s OS. Microsoft Visual C++ app-local runtime components deployed by the Qt tool remain Microsoft components; redistribution information: https://learn.microsoft.com/en-us/cpp/windows/redistributing-visual-cpp-files .

Qt shared libraries may be replaced with compatible LGPL builds. Rebuild AeroNest using the documented CMake process. No changes have been made to Qt.

## Optional weather and geocoding

Weather data by [Open-Meteo](https://open-meteo.com/) / [forecast API](https://open-meteo.com/en/docs).
Place names by [GeoNames](https://www.geonames.org/) via [Open-Meteo geocoding](https://open-meteo.com/en/docs/geocoding-api).
Data attribution: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
AeroNest rounds Celsius values, localizes weather codes, draws its own symbols and combines the place and region names.
These are optional data services, not code bundled in the application. This coursework build uses the non-commercial endpoints; see [Open-Meteo terms](https://open-meteo.com/en/terms) when planning a different deployment.

## ElaWidgetTools and bundled Fluent icons

AeroNest dynamically links ElaWidgetTools 2.0.0, built from the production source in `third_party/ElaWidgetTools/`. Upstream: https://github.com/Liniyous/ElaWidgetTools , pinned commit `d4893194681999b76f03769ff5e49ffd8d17469c`. Copyright (c) 2024 Liniyous; MIT License. The complete notice is retained at `third_party/ElaWidgetTools/LICENSE` in source and `LICENSES/ElaWidgetTools/LICENSE` in the runtime package.

The vendored source includes a 29-file Qt 6.10 compatibility patch (50 explicit enum-to-QChar casts and two explicit includes), documented in `third_party/ElaWidgetTools/UPSTREAM.md` and `compat.patch`. Ela is built against the same Qt 6.10.3 SDK and private development headers as AeroNest. No upstream Example or test programs are included. The library's `private/` and `Development/` directories are production dependencies.

The embedded Fluent caret icons are from Microsoft Fluent UI System Icons, https://github.com/microsoft/fluentui-system-icons . Copyright (c) 2020 Microsoft Corporation; MIT License. Original filenames, source URLs and SHA-256 values are preserved at `third_party/ElaWidgetTools/Image/Fluent/SOURCE.txt`, alongside `LICENSE.txt`. The runtime package includes these as `LICENSES/FluentSystemIcons/SOURCE.txt` and `LICENSE.txt`. Ela's bundled font and image resources remain in its Qt resource collection; the source package retains all resources required by `ElaWidgetTools.qrc`.

## Qt SDK attribution inventory
This inventory is a superset from the Qt 6.10.3 SDK SBOM; it is not a declaration that every SDK component is deployed. Runtime manifest.json lists the actual shipped files.

### Bootstrap_Attribution_pcre2
Copyright (c) 1997-2007 University of Cambridge
Copyright (c) 2007-2024 Philip Hazel
Copyright (c) 2010-2024 Zoltan Herczeg
Source: https://github.com/PCRE2Project/pcre2/releases/download/pcre2-10.47/pcre2-10.47.tar.bz2
License: LicenseRef-BSD-3-Clause-with-PCRE2-Binary-Like-Packages-Exception

### Bootstrap_Attribution_pcre2-sljit
Copyright Zoltan Herczeg
Source: https://github.com/PCRE2Project/pcre2/releases/download/pcre2-10.47/pcre2-10.47.tar.bz2
License: BSD-2-Clause

### BundledPcre2_Attribution_pcre2-sljit
Copyright Zoltan Herczeg
Source: https://github.com/PCRE2Project/pcre2/releases/download/pcre2-10.47/pcre2-10.47.tar.bz2
License: BSD-2-Clause

### Core_Attribution_unicode-character-database
Copyright (C) 1991-2025 Unicode, Inc.
Source: https://www.unicode.org/ucd/
License: Unicode-3.0

### Core_Attribution_unicode-cldr
Copyright (C) 2004-2025 Unicode, Inc.
Source: https://cldr.unicode.org/
License: Unicode-3.0

### Core_Attribution_tlexpected
To the extent possible under law, Sy Brand has waived all copyright and related or neighboring rights to the expected library. This work is published from: United Kingdom.
Source: https://github.com/TartanLlama/expected/blob/41d3e1f48d682992a2230b2a715bca38b848b269/include/tl/expected.hpp
License: CC0-1.0

### Core_Attribution_siphash
Copyright (C) 2012-2014 Jean-Philippe Aumasson
Copyright (C) 2012-2014 Daniel J. Bernstein <djb@cr.yp.to>
Copyright (C) 2016 Intel Corporation
Source: https://raw.githubusercontent.com/veorq/SipHash/adcbf09b1684a718f594faa650ffc56bacdb0777/siphash24.c
License: CC0-1.0

### Core_Attribution_blake2
Copyright 2012, Samuel Neves <sneves@dei.uc.pt>
Source: https://github.com/BLAKE2/BLAKE2/tree/ed1974ea83433eba7b2d95c5dcd9ac33cb847913
License: CC0-1.0 OR Apache-2.0

### Core_Attribution_md4
Written by Alexander Peslyak - better known as Solar Designer <solar@openwall.com> - in 2001, and placed in the public domain. There's absolutely no warranty.
Source: NOASSERTION
License: CC0-1.0

### Core_Attribution_md5
Written by Colin Plumb in 1993, no copyright is claimed. Ian Jackson <ian@chiark.greenend.org.uk>.
Source: NOASSERTION
License: CC0-1.0

### Core_Attribution_sha1
Copyright (C) Dominik Reichl <dominik.reichl@t-online.de>
Copyright (C) 2016 The Qt Company Ltd
Source: http://www.dominik-reichl.de/projects/csha1/
License: LicenseRef-SHA1-Public-Domain

### Core_Attribution_sha3_endian
Copyright (c) 1998-2013, Brian Gladman, Worcester, UK. All rights reserved.
Source: NOASSERTION
License: BSD-2-Clause

### Core_Attribution_sha3_keccak
Guido Bertoni, Joan Daemen, Michaël Peeters and Gilles Van Assche.
To the extent possible under law, the implementers have waived all copyright
and related or neighboring rights to the source code in this file.
Source: NOASSERTION
License: CC0-1.0

### Core_Attribution_rfc6234
Copyright (c) 2011 IETF Trust and the persons identified as authors of the code.
Source: NOASSERTION
License: BSD-3-Clause

### Core_Attribution_tinycbor
Copyright (C) 2015-2025 Intel Corporation
Source: https://github.com/intel/tinycbor/archive/v7.0/tinycbor-7.0.tar.gz
License: MIT

### Core_Attribution_doubleconversion
Copyright 2006-2012, the V8 project authors
Source: https://github.com/google/double-conversion/releases/tag/v3.4.0
License: BSD-3-Clause

### Core_Attribution_easing
Copyright (c) 2001 Robert Penner
Source: http://robertpenner.com/easing/
License: BSD-3-Clause

### Core_Attribution_tika-mimetypes
Copyright 2026 The Apache Software Foundation
Source: https://github.com/apache/tika/blob/408c26e1e03e018a623e732dff6fb047a2fb8e19/tika-core/src/main/resources/org/apache/tika/mime/tika-mimetypes.xml
License: Apache-2.0

### Core
Copyright (C) The Qt Company Ltd. and other contributors.
Source: git://code.qt.io/qt/qtbase.git@7ddbc87d8e14ce51d2957ea72d0a6077593d5ff4
License: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only

### BundledFreetype_Attribution_freetype-zlib
Copyright (C) 1995-2024 Jean-loup Gailly and Mark Adler
Source: https://download.savannah.gnu.org/releases/freetype/freetype-2.14.3.tar.gz
License: Zlib

### BundledFreetype_Attribution_freetype-bdf
Copyright (c) 2000 Computing Research Labs, New Mexico State University
Copyright (c) 2001-2014 Francesco Zappa Nardelli
Source: https://download.savannah.gnu.org/releases/freetype/freetype-2.14.3.tar.gz
License: MIT

### BundledFreetype_Attribution_freetype-pcf
Copyright (c) 2001, 2012 David Turner, Robert Wilhelm, and Werner Lemberg
Copyright (c) 2000-2014 Francesco Zappa Nardelli
Copyright (c) 1990, 1994, 1998 The Open Group
Source: https://download.savannah.gnu.org/releases/freetype/freetype-2.14.3.tar.gz
License: MIT AND MIT-open-group

### FreetypePrivate_Attribution_freetype-zlib
Copyright (C) 1995-2024 Jean-loup Gailly and Mark Adler
Source: https://download.savannah.gnu.org/releases/freetype/freetype-2.14.3.tar.gz
License: Zlib

### FreetypePrivate_Attribution_freetype-bdf
Copyright (c) 2000 Computing Research Labs, New Mexico State University
Copyright (c) 2001-2014 Francesco Zappa Nardelli
Source: https://download.savannah.gnu.org/releases/freetype/freetype-2.14.3.tar.gz
License: MIT

### FreetypePrivate_Attribution_freetype-pcf
Copyright (c) 2001, 2012 David Turner, Robert Wilhelm, and Werner Lemberg
Copyright (c) 2000-2014 Francesco Zappa Nardelli
Copyright (c) 1990, 1994, 1998 The Open Group
Source: https://download.savannah.gnu.org/releases/freetype/freetype-2.14.3.tar.gz
License: MIT AND MIT-open-group

### Network_Attribution_zlib
(C) 1995-2026 Jean-loup Gailly and Mark Adler
Source: https://github.com/madler/zlib/releases/download/v1.3.2/zlib-1.3.2.tar.gz
License: Zlib

### Network_Attribution_psl-data
The list was originally provided by Jo Hermans <jo.hermans@gmail.com>.
It is now maintained on github (https://github.com/publicsuffix/list).
Source: https://publicsuffix.org/list/public_suffix_list.dat
License: MPL-2.0

### Network_Attribution_libpsl
Copyright 2014-2016 The Chromium Authors. All rights reserved.
Source: https://github.com/rockdaboot/libpsl
License: BSD-3-Clause

### DBus_Attribution_libdbus-1-headers
Copyright (C) 2002, 2003 CodeFactory AB
Copyright (C) 2004, 2005 Red Hat, Inc.
Source: https://www.freedesktop.org/wiki/Software/dbus/
License: AFL-2.1 OR GPL-2.0-or-later

### Gui_Attribution_rhi-miniengine-d3d12-mipmap
Copyright (c) 2015 Microsoft
Source: https://github.com/microsoft/DirectX-Graphics-Samples
License: MIT

### Gui_Attribution_opengl-headers
Copyright (c) 2013-2014 The Khronos Group Inc.
Source: https://www.khronos.org/
License: MIT

### Gui_Attribution_opengl-es2-headers
Copyright (c) 2013-2014 The Khronos Group Inc.
Source: https://www.khronos.org/
License: MIT

### Gui_Attribution_grayraster
Copyright 2000-2016 by David Turner, Robert Wilhelm, and Werner Lemberg.
Source: http://www.freetype.org
License: FTL OR GPL-2.0-only

### Gui_Attribution_smooth-scaling-algorithm
Copyright (C) 2004, 2005 Daniel M. Duley.
(C) Carsten Haitzler and various contributors.
(C) Willem Monsuwe <willem@stack.nl>
Source: NOASSERTION
License: BSD-2-Clause AND Imlib2

### Gui_Attribution_xserverhelper
Copyright (c) 1987, 1988 X Consortium
Copyright 1987, 1988 by Digital Equipment Corporation, Maynard, Massachusetts.
Source: https://www.x.org/
License: X11 AND HPND

### Gui_Attribution_aglfn
Copyright 2002, 2003, 2005, 2006, 2008, 2010, 2015 Adobe Systems
Source: https://github.com/adobe-type-tools/agl-aglfn
License: BSD-3-Clause

### Gui_Attribution_vulkanmemoryallocator
Copyright (c) 2017-2025 Advanced Micro Devices, Inc. All rights reserved.
Source: https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator
License: MIT

### Gui_Attribution_emoji-segmenter
Copyright 2019 Google LLC
Source: https://github.com/google/emoji-segmenter/releases/tag/0.4.0
License: Apache-2.0

### Gui_Attribution_webgradients
Copyright (c) 2017 itmeo
Source: https://webgradients.com/
License: MIT

### Gui_Attribution_icc-srgb-color-profile
Copyright International Color Consortium, 2015
Source: http://www.color.org/
License: LicenseRef-ICC-License

### Gui_Attribution_d3d12memoryallocator
Copyright (c) 2019-2022 Advanced Micro Devices, Inc. All rights reserved.
Source: https://github.com/GPUOpen-LibrariesAndSDKs/D3D12MemoryAllocator
License: MIT

### Gui_Attribution_md4c
Copyright © 2016-2024 Martin Mitáš
Source: https://github.com/mity/md4c/releases/tag/release-0.5.2
License: MIT

### Gui_Attribution_zlib
(C) 1995-2026 Jean-loup Gailly and Mark Adler
Source: https://github.com/madler/zlib/releases/download/v1.3.2/zlib-1.3.2.tar.gz
License: Zlib

### Gui_Attribution_vulkan-xml-spec
Copyright (c) 2015-2025 The Khronos Group Inc.
Source: https://www.khronos.org/
License: Apache-2.0 OR MIT

### Gui
Copyright (C) The Qt Company Ltd. and other contributors.
Source: git://code.qt.io/qt/qtbase.git@7ddbc87d8e14ce51d2957ea72d0a6077593d5ff4
License: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only

### Widgets
Copyright (C) The Qt Company Ltd. and other contributors.
Source: git://code.qt.io/qt/qtbase.git@7ddbc87d8e14ce51d2957ea72d0a6077593d5ff4
License: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only

### TestInternalsPrivate_Attribution_cmake-runcmake-test-modules
Copyright © 2000-2024 Kitware, Inc. and Contributors
Source: https://cmake.org/
License: BSD-3-Clause

### Test_Attribution_catch2
Copyright (c) 2022 Two Blue Cubes Ltd. All rights reserved.
Source: https://github.com/catchorg/Catch2
License: BSL-1.0

### Test_Attribution_cycle
Copyright (c) 2003, 2007-14 Matteo Frigo
Copyright (c) 2003, 2007-14 Massachusetts Institute of Technology
Source: http://fftw.org/
License: MIT

### Test_Attribution_linuxperf
Copyright (C) 2008-2009, Thomas Gleixner <tglx@linutronix.de>
Copyright (C) 2008-2011, Red Hat, Inc., Ingo Molnar
Copyright (C) 2008-2011, Red Hat, Inc., Peter Zijlstra
Source: https://www.kernel.org
License: GPL-2.0-only WITH Linux-syscall-note

### Test_Attribution_valgrind
Copyright (C) 2000-2017 Julian Seward
Copyright (C) 2003-2017 Josef Weidendorfer.
Source: http://valgrind.org/
License: BSD-4-Clause

### QSQLiteDriverPlugin_Attribution_sqlite
The authors disclaim copyright to the source code. However, a license can be obtained if needed.
Source: https://www.sqlite.org/2026/sqlite-amalgamation-3510300.zip
License: blessing

### QWindowsIntegrationPlugin_Attribution_wintab
Copyright 1991-1998 by LCS/Telegraphics.
Source: NOASSERTION
License: LicenseRef-Lcs-Telegraphics

### Platform_Attribution_extra-cmake-modules
Copyright © 2011-2018 The KDE community
Source: https://api.kde.org/ecm/
License: BSD-3-Clause

### Platform_Attribution_kwin
Copyright 2014 Alex Merry <alex.merry@kde.org>
Copyright 2014 Martin Gräßlin <mgraesslin@kde.org>
Copyright (c) 2006,2007 Laurent Montel, <montel@kde.org>
Source: https://www.kde.org/
License: BSD-3-Clause

### Svg_Attribution_xsvg
Copyright 2002 USC/Information Sciences Institute
Source: NOASSERTION
