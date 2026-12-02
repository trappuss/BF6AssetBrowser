# BF6AssetBrowser

A desktop asset browser for **Battlefield 6** (DICE *Frostbite*) — browse, preview in 3D, and
export the game's cooked characters, weapons and vehicles straight from its own `TOC`/`CAS`
superbundles. Built on `abcore`, the shared **AssetBrowser** core (the same engine-neutral
framework behind the sibling `D4AssetBrowser` / `POE2AssetBrowser` / `FOXAssetBrowser` /
`DRAssetBrowser` projects); this repository carries the core plus the Battlefield 6 plugin.

![A gallery of Battlefield 6 characters, operators, helmets and gear browsed and rendered in BF6AssetBrowser](docs/images/gallery.png)

> **No game assets are included.** You point the browser at your own installed copy of Battlefield 6.
> This repo is source only — decoders, UI, and build files. The images above are models rendered by the
> tool from a local game install; nothing from the game ships here.

---

## What it does

- **Reads the Frostbite archives in place.** No bulk "dump everything" step — the browser opens the
  game's `layout.toc` + `cas_NN.cas` superbundles directly and decodes each asset on demand
  (raw / zstd / Oodle blocks). The storage format is fully documented in
  [`docs/BF6_STORAGE_FORMAT.md`](docs/BF6_STORAGE_FORMAT.md).
- **Three showpiece tabs — Characters, Weapons, Vehicles.** Each is a searchable, filterable grid of
  every shipped asset, classified by its *authored path* (never by guessing at names), with a live 3D
  preview and one-click export.
- **Assembled full operators.** The **Characters** tab lists every `cha####_set_###` as a single
  *full character* row that merges every cosmetic mesh — body, headgear, gear and, for operators that
  ship a single face variant, a **textured head and face** — onto the shared **291-bone soldier rig**.
- **Native 3D viewport.** MeshSets are decoded natively (positions, normals, UVs, up to 4 skin
  influences) and shown in a full Cook–Torrance PBR viewport with an optional skeleton overlay.
- **Faithful materials.** Base colour, roughness (`255 − _cs.alpha`), metalness, tangent normals (Z
  reconstructed, DX→glTF green flip) and IOR 1.45 are resolved from the game's own texture set —
  the mapping was reverse-engineered against a reference shader, not guessed.
- **In-app texture preview + full-resolution export.** The **Textures** tab decodes BC1–BC7 (incl. the
  streamed 4K HD mips) to an on-screen preview and exports complete, correct DX10 `.dds` files.
- **Browse everything.** The **Files** tab lists all ~469 000 resources in the loaded superbundles
  (name / type / area / size) with instant search — useful for raw extraction and spelunking.
- **Operator name layer.** Squad and operator names are mapped on top of the opaque `cha####`
  codenames so the roster reads in plain language where the identification is known.

### Textured heads & faces (new in 0.3.0)

![Two Battlefield 6 operator heads rendered with their textured face skin](docs/images/faces.png)

Single-face-variant operators now assemble with their head base, eyes and a **textured face skin**
mapped onto the soldier rig. Operators that ship *several* face variants stay headless by design —
there is no authored "default" face to pick, so the tool fails closed rather than guess. (Hair and
eye-iris textures are a documented follow-up.)

---

## Download & run (no build required)

1. Go to the [**Releases**](https://github.com/trappuss/BF6AssetBrowser/releases) page and download
   the latest `BF6AssetBrowser-<version>-win64.zip`.
2. Extract it anywhere (keep the `.exe` together with the `Qt6*.dll` files and the `platforms/`,
   `imageformats/`, `styles/`, `iconengines/` folders beside it).
3. Run **`BF6AssetBrowser.exe`**.
4. On first launch it asks for your game folder:
   > *Pick your Battlefield 6 install folder (the one with `bf6.exe`) or its `Data` folder.*

   Point it at your installed copy — either the game root (`…\Battlefield 6`) or its `Data`
   subfolder. The browser reads the superbundles **in place**; it never modifies the game.
5. Wait a second while it indexes (≈150k–470k resources depending on which superbundles load), then
   browse.

> **You need an installed copy of Battlefield 6.** The tool loads the game's own
> `oo2core_9_win64.dll` (Oodle) from that folder to decompress assets, so it must point at a real
> install. Nothing is downloaded and nothing in the game is changed.

### Using the browser

- **Pick a tab** — *Characters*, *Weapons*, *Vehicles*, *Textures*, *Models*, or *Files*.
- **Search** with the box at the top: space = AND, `-foo` excludes, `#type` matches metadata only,
  `a|b` is OR within a term. The left **funnel** narrows by Character/Set/Mode/Part (or
  Class/Weapon/Skin, etc.) — tick the facets you want.
- **Select** a row to load it into the 3D viewport. Orbit with the mouse; the **Render** and
  **Camera** panels control lighting, shading mode and the skeleton overlay.
- **Export** by right-clicking a row (or using the Export menu / `Ctrl+E`):
  - **Export model (glTF `.glb`)** — mesh + embedded textures + the 291-bone rig in one file. This is
    the recommended, dependency-free path.
  - **Export FULL character** — every cosmetic mesh of an operator merged on the shared rig.
  - **Export texture (DDS, full-res)** — on the Textures tab; multi-select supported.
  - **Export mesh (SMD + ASCII)** — Valve `.smd` + XNALara `.ascii`, via the optional reshax tool
    (see below).

### Optional: SMD / XNALara export

The **glTF** path needs nothing extra. If you also want `.smd` / `.ascii` output, point
**Settings → Directories → Export tools folder** at the extracted reshax *"Battlefield 6 tools"*
folder (the one containing `Fb_bf6_mesh.exe`). Those tools are **not** included here.

---

## Export formats

| Format | What it carries | How |
| --- | --- | --- |
| glTF **`.glb`** | mesh + UVs + normals + embedded textures + 291-bone skin, one file | row menu / `Ctrl+E` |
| **`.dds`** (DX10) | full-resolution BC1–BC7 textures incl. 4K HD mips | Textures tab |
| Valve **`.smd`** + XNALara **`.ascii`** | geometry + weights + skeleton | via reshax tool (optional) |
| raw resource | the decompressed EBX / RES / CHUNK bytes | Bulk / Files tab |

---

## Build from source

Windows, MSVC + Qt 6 via vcpkg (manifest `vcpkg.json`):

```
cmake --preset windows-msvc-release
cmake --build build/release --target BF6AssetBrowser
```

The Qt runtime is not auto-deployed next to the exe; copy the Qt DLLs + the
`platforms` / `imageformats` / `styles` / `iconengines` plugin folders beside `BF6AssetBrowser.exe`
(the `Build and Verify.bat` `:deploy` step does this).

Headless self-test (no game needed): `BF6AssetBrowser.exe --check` runs the core self-tests and exits.

---

## Requirements

- Windows 10/11, 64-bit, with a GPU capable of OpenGL (for the 3D viewport).
- An installed, legitimate copy of **Battlefield 6** (the tool reads its archives and loads its Oodle
  DLL in place).

## Repository layout

```
core/                 abcore — the shared, engine-neutral framework (types, store, export, viewport, shell, tabs)
games/bf6/            the Battlefield 6 plugin (TOC/CAS store, MeshSet/DxTexture/skeleton decoders, UI, export)
docs/                 BF6_STORAGE_FORMAT.md, BF6_ANIMATION_RE_STATUS.md, and the shared design template
CMakeLists.txt        builds core + whichever game folders are present
```

The build gates each game on its folder being present, so this core-plus-BF6 checkout configures and
builds on its own; the other AssetBrowser games live in their own repositories.

## Documentation

- [`docs/BF6_STORAGE_FORMAT.md`](docs/BF6_STORAGE_FORMAT.md) — the Frostbite `TOC`/`CAS` superbundle
  layout, block compression, and chunk/resource addressing, as reverse-engineered and verified.
- [`docs/BF6_ANIMATION_RE_STATUS.md`](docs/BF6_ANIMATION_RE_STATUS.md) — status of the (experimental)
  `4088BF7E` DCT animation-clip decode: the codec and interpolation math are solved and validated; the
  runtime channel→bone binding is characterised as the remaining blocker.

---

## Disclaimer

Unofficial and not affiliated with, endorsed by, or supported by EA or DICE. *Battlefield* is a
trademark of its respective owners. This is a fan-made research and asset-inspection tool; use it only
with a copy of the game you own, and respect the game's EULA. No game files or extracted assets are
distributed in this repository.
