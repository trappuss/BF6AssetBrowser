# BF6 Animation Reverse‑Engineering — Status

**Target:** Battlefield 6 (Frostbite), 3P soldier animation on the `ske_soldier_3p` rig.
**Goal:** decode a shipped animation clip and render a correct, recognizable full‑body soldier pose.
**Last updated:** 2026‑11‑06.
**Binary analyzed:** `…/Battlefield 6/SP/bf6.exe` (offline campaign), **static / emulation only** — never executed as the game. Image base `0x140000000`.

---

## TL;DR

| Piece | Status |
|---|---|
| Clip container + DCT decode (`4088BF7E`) | ✅ **Solved & validated** |
| Pose interpolation (NLERP, quaternion math) | ✅ **Solved & validated against the exe** |
| Skeleton parse (bones, hierarchy, bind matrices) | ✅ **Solved** |
| Lower‑body walk render | ✅ **Correct** |
| Arm/hand **grip pose** clip (`hposes_rifle`) | ✅ **Found & decoded** (240 channels) |
| **DOF → bone binding** (which channel drives which bone) | ❌ **Blocked** — runtime‑only, see below |
| Faithful **arm** render | ❌ Blocked on the binding |

**One‑sentence summary:** everything about reading and interpolating the animation data is understood and reproducible; the single missing piece is the per‑clip *channel → bone* table, which the engine computes at load time from a hash we cannot reproduce offline, and whose only ground‑truth source (the running game) sits behind EA Javelin **kernel anti‑cheat** — so capturing it is not ban‑safe and was declined.

---

## 1. Asset pipeline & formats

A playable pose is assembled from four assets, all extractable from `globals.toc` with `conformance/tools/bf6_tocprobe` (RIFF‑EBX; superbundles are signature‑headed, **not** encrypted — `Bf6Toc` skips 556 bytes):

1. **Animation clip** — resource type `4088BF7E` (DCT‑compressed curves) + its `.ebx` descriptor.
2. **Skeleton** — `common/characters/_soldier/ske_soldier_3p` (`.ebx`), 291 bones.
3. **DofSet / DofSetList** — defines which rig DOFs exist and their *slots*.
4. **ChannelToDofAsset (CTD)** — maps the clip's channels (by hash) to DOF order.

### Skeleton (`ske_soldier_3p.ebx`, 291 bones)
Array offsets inside the EBXD payload (all length 291):

| Offset | Content |
|---|---|
| `@2644` | per‑bone name hash = **FNV‑1 32** of the raw bone name (seed `0x811c9dc5`, prime `0x01000193`, *multiply‑then‑xor*) — verified 291/291 |
| `@3812` | **parent index** per bone (`u32`, `0xffffffff` = root) |
| `@4992` | **local bind** matrices (16×f32, column‑major; translation at elems `[12,13,14]`) |
| `@23632` | model‑space bind matrices |
| `@42272` | inverse‑bind matrices |
| `@62156` (**F**) / `@62472` (**G**) | 39 `(boneIndex, channelHash)` pairs each (weapon‑attach + key bones) |

Bone order (relevant ranges): **0–35** root/legs/spine, **36–42** armpit/neck/head, **43–~133** FACE (eyes, jaw, tongue, `Attachment_*`), **139–174** left arm+hand+fingers, **176–213** right arm+hand+fingers, **215–270** `Wep_*_ATT`. *The arms are high‑index; the face block sits between the body and the arms.*

**Skeleton table G is cracked:** `G = DJB2a(lower(boneName))` — `h = (h*33) ^ c`, seed `0x1505` (5381), lowercased, no suffix (39/39). **Table F is a different, uncracked hash** of the same names (non‑linear; not djb2/djb2a/fnv/murmur/multiplicative). Neither F, G, nor DJB2a overlaps the CTD namespace.

### DofSet model
* A **DofSet** (`.ds`) lists channel **names** (`LeftArm.q`, `LeftShoulder.t`, …) and **slots**. `slot = bone*2 + component`, **odd = `.q`** (rotation), **even = `.t`** (translation); `bone = slot//2`.
* A **DofSetList** (`.dsl`) stores an ordered **slot array** (a *mask/subset*) plus an EFIX import of a shared master `.DS` (GUID `b409be3d…`, imported by both `nowepparts.dsl` and `wepparts.dsl`).
* The walk clip's `soldier.fullbody.nowepparts.dsl` = **38 q‑slots, lower body + spine + camera only** (no arms). `wepparts.dsl` (the grip pose's DofSetList, self‑GUID `c7cacf81…`) = a near‑identical ~40‑slot lower‑body mask. **The `.dsl` is a blend mask, not the clip's full DOF→bone map.**

### ChannelToDofAsset (CTD)
Layout inside EBXD payload: `count @ +108` (`u32`), then `count` channel **hashes** `@ +112` (`u32` each) in **DOF order**, then the asset‑name string. Verified against the clip CTD (`ee393b1c`, count `0x7b`=123). The full soldier CTD (`9b5280be`) = **505 canonical channel hashes**; a clip's channels are a subset by hash value (not a contiguous/ordered slice — the 505 order is *not* bone/slot order).

---

## 2. Clip codec `4088BF7E` — **SOLVED**

Per‑file layout (walk/grip "simple" variant; the long idle uses a different, index‑table container — see §6):

```
header  : 8×u32  — [NumKeys, ktOff, _, dataEnd, subHdrOff, …]
subHdr  : 8×u16  — [NumKeys, Qc, V3c, Fc, quantMults…]   DofCount = Qc+V3c+Fc
desc    : DofCount bytes — high nibble = subblock count per DOF (0 = constant)
bitsPer : [animated][8] u16 — per‑subblock component bit‑widths (4 nibbles: X,Y,Z,W; 0xF ⇒ 4)
delta   : DofCount × 4×int16 — DC predictor (added to coeff[0] of every block)
data    : DCT blocks, 8 frames/block, each block dword‑aligned
```

DOF order within the clip: **`Qc` quaternions, then `V3c` vec3 (translations), then `Fc` floats.** Decode = exe‑exact port of `FUN_1408319c0` (BE MSB‑first 5‑byte‑window bit reader), `FUN_140837a30` (per‑DOF reader), `FUN_1408370e0` (8‑point IDCT, coeff table `@0x1491e7480`), `FUN_140836fa0` (block driver). Validated: per‑block dword budget exact; quaternions unit + frame‑to‑frame smooth. Reference impl: `famA_decode2.py`.

**Known clips:**
* `…/rifle/loco/c_3p_rifle_stand_walk_tinysteps1_01` — 149 keys, **87 q + 34 t + 1 f** (lower body + spine + head).
* `…/rifle/loco/l_3p_rifle_stand_idle_01` — different container (header `NumKeys=0`, two 123‑entry index‑permutation tables `@64`/`@310`, data from `~0x5c8e`); covers bones 0–61.
* `…/rifle/hpose/hposes_rifle` (+ `_angledgrip/_cantedgrip/_vertgrip/_bipod/_handstopgrip/_launcher`) — 36 keys, **145 q + 94 t + 1 f = 240 channels covering arms, hands, every finger.** This is the rifle **grip/hold pose**. Decodes cleanly (block bit budgets exact).

---

## 3. Pose interpolation & quaternions — **SOLVED (RE'd from exe, emulator‑validated)**

Eval chain: `1407ff860` (sample node) → `832d20` (setup; reads `Qc/V3c/Fc` at clip `+2/+4/+6`) + `832e20` (two‑keyblock manager) → `833140` (decode driver) → `836fa0`/`8370e0`. Interpolation in `833250` + `832120`.

* Quaternions are **4‑component (x,y,z,w) floats**, **NLERP'd** between the two bracketing keyblocks: `832120` computes `dot(q0,q1)` (SoA), flips `q1` when the dot is negative (`cmpltps` + `blendvps`, shortest path), lerps by the frame fraction, then normalizes. Floats are plain scalar‑lerp.
* **Block mix constant / order (this corrected a long‑standing bug in our Python):** the per‑block step is `h1 = (h1 + 0xFADDAF14) * 5` (**add‑then‑multiply**), *not* the standard Murmur `h1*5 + K`. Confirmed by executing the real function in a CPU emulator (see §7). Finalizer is standard Murmur `fmix` (`0x85ebca6b`, `0xc2b2ae35`).

The engine's generic string hash at `0x14087ec80` is plain **FNV‑1** feeding a name→id registry (field/type names) — not the channel hash. A second hash (`0x140c6a0e0`, a stateful *customized* Murmur3‑32 with the `(h1+K)*5` block + the `0xfaddaf14` constant) is the engine's generic name hash — but it matches neither the CTD nor the skeleton F/G tables, so it is used for *other* ids (resources), **not channel names**.

---

## 4. The core blocker — DOF → bone binding

To place a clip's channels on the rig you need, per DOF, the target bone+component. The clip gives this only indirectly: the **CTD lists the channels by opaque hash** in DOF order, and the engine resolves each hash to a rig slot **at load time**.

**The binding is hash‑based (confirmed in code):** `DofSetListToRigBinding` (ctor `0x1408a4ea0`; vtables `@0x148572eb0/ec0/ed0`) resolves via a **binary search over a sorted `u32` array** (`0x1408a5860`: `cmp [r9+rcx*4], r10d` + halving) — i.e. it hashes a channel name and binary‑searches it against the sorted CTD hashes. So `hash(shipped DofSet name)` *must* land in the CTD for binding to succeed.

**Everything tried to reproduce that hash — all negative:**
* FNV‑1/1a, DJB2/DJB2a (incl. seed 5381), SDBM, Jenkins, ELF, SuperFast, CRC variants, and a broad multiplicative/rotate sweep — **0/505** across latin1 **and** UTF‑16, 3 cases, 12 path prefixes, with/without `.q/.t/.s`, over 2,640 candidate names.
* The corrected custom Murmur — **0/505** (and 0/39 vs F/G).
* **No CTD id is stored in any of the 80 shipped DofSet files** (so there's no baked bridge to read).
* **Emulation hunt (the definitive test):** built a validated Unicorn harness that executes the exe's real functions, enumerated **319,231** function starts, kept **21,451** hash‑shaped candidates, and executed **every one** on every form of the real channel names (`LeftArm.q` / `leftarm` / `Hips.q` …) with both calling conventions → **0 produce any CTD value.**

**Conclusion:** the channel‑id hash needs **runtime state** the isolated emulator can't supply (a `this`/hasher object or a table built at startup), **or** it hashes an authoring‑time string that was cooked out of the shipped data. Either way the DOF→bone map is **not recoverable by static + emulation analysis.**

A value‑anchoring fallback also fails: translation DC values are mostly `(0,0,0)` (deltas from bind, not absolute offsets), so they don't identify bones; and the "Nth deforming bone by index" heuristic mis‑orders the arms (the CTD order is not slot order).

---

## 5. Why the arms specifically are missing from the walk/idle

The walk clip (87 q) and the idle (123 ch) both cover **only bones ~0–61** (lower body + spine + neck/head + start of face). The arm bones are high‑index (`LeftArm`=140, `RightArm`=177, hands 149–213) and are **not** in those clips' channel sets. In‑game the 3P upper body is driven by a **separate, weapon‑specific grip‑pose layer + left‑hand IK** (gamestates `wep.grippose.enumgs`, `wep.griplayer.targetpose.additive.bool`, `wep.lefthandikfollowgrip.bool`). The pose data is `…/rifle/hpose/hposes_rifle` (§2) — found and decoded, but un‑renderable for the same §4 reason.

---

## 6. Live capture — **declined (not ban‑safe)**

The only remaining source of ground truth is the resolved binding table + applied bone quaternions from the **running** game (Frida/debugger/memory dump).

`SP/bf6.exe` has **no anti‑cheat imports** and **Denuvo** (DRM only; `.bind` section, entropy 7.96, TLS callbacks) — but the BF6 install ships **EA Javelin, a kernel‑level anti‑cheat** (`EAAntiCheat.GameServiceLauncher.exe`, `EAAntiCheatService`, `EAJavelinInstaller`). The service is stopped at rest but **starts when the game launches** — which is required to make the engine run the binding. Kernel anti‑cheat detects **process injection and external memory reads**, and EA can ban retroactively on telemetry. There is **no ban‑safe way** to capture the binding on this title, so — per the hard "no account ban" constraint — **live capture was not attempted. Do not run Frida/a debugger/a memory scanner against BF6.**

---

## 7. Tooling (CPU‑emulation harness)

`uemu.py` maps the full `bf6.exe` image into **Unicorn**, exposes `call(addr, rcx, rdx, …) → rax`, maps‑on‑fault (canonical addresses only), and catches `UcError`/`OSError`. This runs the exe's *real* functions in a sandbox — **no game launch, no Denuvo/anti‑cheat trigger** (the code is not VM‑obfuscated; it disassembles and executes cleanly). It is how the `(h1+K)*5` block order and the NLERP math were confirmed, and how all 21,451 hash candidates were tested. This is the reusable foundation for any further static work.

---

## 8. What would actually finish it

The project is blocked on exactly one datum: **the clip‑channel → bone table** (equivalently, the channel‑id hash of a known string). Ways it could be obtained, by ban‑safety:

* **Ban‑safe, static, still open:** find the exact hash **call site** inside the bind path (it's several sub‑levels below `0x1408a5730` → `0x1408a57a0`) and read the string + signature it passes — then emulate *that* function with proper context. Not yet located; open‑ended.
* **Ban‑safe, data:** a shipped asset or editor export that lists the 505 canonical channels by **name** in CTD order (none found so far; the master `.DS` `b409be3d` was not located/extracted).
* **NOT ban‑safe (declined):** dump the resolved binding from the running game (kernel anti‑cheat → ban risk).

Until then: **lower‑body locomotion is fully renderable; the arms are blocked by the anti‑cheat wall, not by missing understanding.**

---

## 9. Artifacts

Reference scripts (session scratchpad — copy into the repo if these should be preserved): `famA_decode2.py` (clip decoder), `uemu.py` (emulator harness), `render_pose.py`/`render2.py` (FK + SVG), `dsl_slots.py`/`ds_pairs.py` (DofSet parse), `murmur_v2.py` (corrected Murmur), `hunt.py`/`hunt2.py`/`map_from_hash.py` (hash hunt), plus `conformance/tools/bf6_tocprobe` (committed; TOC extractor, dumps EBX + RES).

Committed work: the `--bf6-anim-glb` harness and decode path in `games/bf6/Bf6Plugin.cpp` (commits `ffda8ce`, `83897cc`, `5aede16`). Full chronology in the scratchpad `MODLOG.md` (#18–#31).
