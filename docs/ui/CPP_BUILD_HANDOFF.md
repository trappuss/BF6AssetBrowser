# C++ build handoff — from the interactive mockup to the shared core

Written at mockup **v34** for the session that does the C++ build (recommended: Opus 5.5, in a separate worktree). The design phase is finished enough to build from. This file says what to read, what to build first, and what the mockup fakes.

## Read these, in this order
1. `docs/ui/UI_SPEC.md` — the behaviour, region by region (92 named regions). This is the contract.
2. `docs/ui/GameAssetBrowser-Shell.html` — the same thing, interactive. Serve it (`python -m http.server --bind 127.0.0.1` in `docs/ui`) and click through it; when the spec and the mock disagree on a detail, the mock is the more recent. It is one file; its landmarks are `PS/pdump` (persistence), `SETTINGS` (every setting row), the hotkey registry, the list engine, the panel machinery (`PMETA/initStack`), `custXxx` (Customize).
3. `docs/ui/GAP_ANALYSIS.md` — what was missing and what was decided. **Section J holds 14 decisions already taken for the owner; do not reopen them.** The "Built in v…" paragraphs at the end say what is closed.
4. `docs/ASSETBROWSER_TEMPLATE.md` (the shared template) and `docs/customize/*.md` (`CUSTOMIZE_CORE_DESIGN.md` first).

## The owner's rules
- D4AssetBrowser is the gold standard for depth and quality of life; FOX is the reference for Customize and the Files tab. Each tool (D4, FOX, POE2, DR, BF6) must reach parity with its original with the redesigned UI.
- **A change to one tab carries to the others.** The Models and Customize viewports now share one outline helper in the mock; build it once in `core/gl`.
- Commits credit trappuss as author (or a Co-Authored-By line). Do not drive the real GUI to the foreground while the owner is working (use the headless harness: `--harness`, `--shot`, `--check`).

## Suggested order
1. **Shared list engine** (search language, facets with counts, chips, columns, grouping, accounting line, the View menu). Every tab uses it; the spec's "search language", "list keys" and "list accounting" sections define it.
2. **Cursor Pop** helper (the named motion; `popAt` / `popHere` in the mock) and the **toast / status-line** rules.
3. **Selection outline** — `GLModelWidget` already draws the red/blue stencil silhouette; expose it as a helper the Customize viewport can use, and wire hover, click-to-pick, double-click-opens-picker, right-click-slot-menu on top (spec › Customize).
4. **Panel machinery** (`NPanel`): icon strip, reorder, hide, collapse, slack-based heights. **A panel added by a later version must arrive after the remembered ones** (the mock had this bug; the layout memory only knows the panels it saw).
5. **Shell**: menus, Settings (Cancel reverts), the hotkey registry (unbound is valid; the F1 sheet is modeless), `confirmDlg` / `progressDlg` / `showReport`, start-up and first-run.
6. **Models tab** extras: Dependencies card (both directions, modeless), Motion overlays, CLOTH panel, Material panel, Info rows from the plugin.
7. **Customize** on `core::CustomizeTab` / `ICustomizeSource`: slots (Part | Look), the picker, the BUILD text, undo, then **the rule engine (four kinds), colour zones, ensembles**. Validate with **one real source early** (DR's assemble-character or D4's wardrobe): the mock's figure is made of primitives, so density and proportions are untested.
8. Per-game plugins, one at a time.

## What the mockup fakes (do not copy these)
- The 3D figure and every model are generated primitives. The skeleton is a stand-in rig built to the model's bone count; **ghost skeletons are the root pose at other times**; the real tool evaluates every bone.
- Root motion comes from the clip's *name*; the real tool reads it from the data.
- The outline is a mask render plus a full-screen pass; the real tool already has the stencil pass.
- Name data, downloads, audits, indexes, sweeps and recovery jobs are timers with plausible numbers.
- Ensemble art is rendered from the stand-in figure; the real tool snapshots the real viewport.
- Every game rule, option list, zone count and ensemble in Customize is sample data.

## Small things the mock learned the hard way
- A popover opened from a click must be marked so the global "click outside" handler does not close it (`data-menubtn`).
- Qt delivers press → release → DoubleClick → release: swallow the second release (template §11).
- A rule-breaking path is not only "pick": clear, preset, ensemble, Surprise me and Apply all go through one settling function that names what it removed. **A piece written just now wins over one that was already there.**
- "Not offered on this subject" is data, not a rule: it stays unavailable even when Unlocked.
- Disabled controls say why, in the control's tooltip or in a line beside it.
