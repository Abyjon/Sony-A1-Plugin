# Usage Guide

[Home](../../README_EN.md) · [中文版](../Usage-Guide.md) · [Install Guide](Install-Guide.md) · [Uninstall & Restore](Uninstall-Guide.md) · [Troubleshooting](Troubleshooting.md)

After completing installation and performing a battery-pull cold boot with the card inserted, all plugin settings are available directly inside Sony's native camera menus.

---

## 1. Native Camera Menu: `MENU → Setup → Extension`

The plugin mounts an **`Extension`** group (`13 Extension`, right below `12 Setup Option`) directly inside Sony's native Setup tab. All **8 rows / 28 options** apply immediately and auto-save to dual-slot config files `A1EX2A.CFG / A1EX2B.CFG` on the card root (after changing settings, return to live view, release buttons, and wait a few seconds for the card write to finish):

![ILCE-1 4.00 Setup → Extension in QEMU (English)](../../images/menu-extension-en.png)

*Preview of `MENU → Setup → Extension` in QEMU (V2.50 expands to the 8 rows below).*

| Row | Setting | Options | First-Boot Default | Notes |
| :---: | :--- | :--- | :--- | :--- |
| 1 | **Pre-Capture** | `Off` / `0.1s` / `0.3s` / `0.5s` / `0.7s` / `1.0s` | **`Off`** (`0.5s` preset) | Picking any duration enables Pre-Capture; also toggled via an unassigned C button; auto-saved |
| 2 | **Pre-Cap Trigger** | `Half-press` / `AF-On Button` / `Both` | **`Both`** | Follows α1 II logic; for pure back-button trigger (`AF-On Button`), set camera `AF w/ Shutter = Off` |
| 3 | **Subject AI** | `Off` / `On` | **`On`** (when models present) | Master switch for on-camera AI Subject Recognition (grayed out if `A1MODELS/` is absent) |
| 4 | **Subject** | `Auto` / `Camera` / `Bird` / `Human` / `Animal` / `Insect` / `Plane` / `Car` / `Train` | **`Auto`** | Defaults to `Auto` (6-class) once `A1YOLO2.BIN` loads; `Camera` follows stock subject; single classes enable specialists and local eye/head refinement |
| 5 | **AI Speed** | `Normal` / `Hi-Res` | **`Normal`** | **`Hi-Res` (`256×160`) appears only on the 6 single-class specialists** (`Bird` / `Human` / `Animal` / `Insect` / `Plane` / `Car`) and is hidden on `Auto` / `Camera` / `Train` |
| 6 | **RT Assist** | `Native` / `Experimental` | **`Experimental`** | Enables AI-assisted Real-Time Tracking and `H10` re-anchor; switch back to `Native` anytime |
| 7 | **Full-Time DMF** | `Off` / `On` | **`On`** | Independent of AI — works even when Subject AI is Off or no models are on the card |
| 8 | **3rd-party 30fps** | `Off` / `On` | **`On`** | Controls the R21 3rd-party AF-C 30 fps unlock; turning it `Off` immediately stops requests and blocks automatic re-activation |

---

## 2. 30 fps Still Pre-Capture

### Required Camera Settings (One-Time)

| Setting | Required Value | Notes |
| :--- | :--- | :--- |
| **Mode Dial** | `P` / `A` / `S` / `M` (Still) | Pre-Capture operates in still shooting modes only |
| **Drive Mode** | **Continuous** (**`Hi+`** recommended) | Not active in Single, Self-timer, or Bracket modes |
| **Shutter Type** | **Electronic Shutter** | `MENU → Shooting → Shutter/Silent → Shutter Type → Electronic Shut.` |
| **Auto Review** | **Off** | `MENU → Shooting → Shooting Display → Auto Review → Off` (prevents blocking re-arming) |
| **File Format** | **All 5 formats supported** | `RAW`, `RAW+JPEG`, `RAW+HEIF`, `JPEG`, `HEIF` |
| **Quick Toggle Key** | Set **any one** of `C1`–`C4` to **`Not Set`** | `MENU → Setup → Operation Customize → Custom Key/Dial Set.` (Still) |

> **Custom Button Rule**
> - The plugin automatically binds the **first `Not Set` button** in **`C3 → C1 → C2 → C4`** order.
> - In still standby (shutter released, outside menu/playback), **press that button once** to toggle Pre-Capture ON/OFF with a localized left-aligned status banner (33 languages + English fallback). To change the `0.1s–1.0s` buffer window, use `MENU → Setup → Extension → Pre-Capture`.
> - **First-boot default is `Off`** (with `0.5s` preset ready) so casual single shots do not unnecessarily roll the buffer; once changed, your preference is remembered automatically.

### Shooting Workflow
1. **Arm & Roll**: Half-press the shutter (S1) or hold a logical `AF-ON` / Tracking+AF / Eye-AF button (according to `Pre-Cap Trigger`). Frames roll silently in RAM with **zero card writes**.
2. **Commit**: Full-press the shutter (S2) at the decisive moment — both the pre-buffered frames and the post-shutter burst write to the card.
3. **Zero-Write Cancel**: Release half-press / `AF-ON` without full-pressing to discard the buffer with zero files written.
4. **Seamless Re-Arm**: After a burst, lift back to half-press (or keep holding `AF-ON`) to immediately arm the next Pre-Capture round.
5. **Faster AF-C Start Tip**: If AF-C half-press starts slightly slower than MF, set `MENU → Focus → AF/MF → Priority Set in AF-C` to **`Release`**.

---

## 3. On-Camera AI Subject Recognition

1. **Models on Card**: Place `A1MODELS/` (19 core `.BIN` files, 18.25 MiB) on the card root via `install-card`.
2. **Recommended Usage**:
   - **General shooting**: Use **`Auto`** (`A1YOLO2.BIN`, 6 classes simultaneously) for fast all-round detection.
   - **Dedicated wildlife / aviation / motorsport / macro**: Pick the matching single-class specialist (`Bird`, `Human`, `Animal`, `Insect`, `Plane`, `Car`) for higher accuracy, local `L0` eye/head refinement, and optional **`Hi-Res`** (`256×160`) for distant small subjects.
   - **Spot / Zone Focus**: Automatically runs a centered `2×` HD crop and ROI filter around the focus point before tracking starts, then unlocks full-frame tracking as soon as Real-Time Tracking locks on.
   - **Portrait & Camera Rotation (`0° / 90° / 180° / 270°`)**: Fully automatic in all orientations with matching portrait HUD overlays.
   - **Experimental RT Assist**: Enabled by default (`RT Assist = Experimental`) for AI-assisted Real-Time Tracking and re-anchoring. *(During heavy `S2` burst card writes, occasional tracking-box flicker may still occur; switch `RT Assist` to `Native` anytime if preferred.)*
3. **Active Models by `Subject` × `AI Speed`**:

| Subject | AI Speed | Stage-1 Primary Model | Resolution | Local Refiner / Verifier | Notes |
| :--- | :--- | :--- | :---: | :--- | :--- |
| **Auto** *(default)* | `Normal` only | `A1YOLO2.BIN` (`2.58 MiB`) | `192×128` | None | 6 classes simultaneously (Bird/Animal/Human/Plane/Car/Train; **excludes Insect**); resident 0 ms switch |
| **Camera** | `Normal` only | Follows stock menu: `BIRD_V6.BIN` / `ANIMAL_V6.BIN` / `HUMAN_V6.BIN` | `192×128` | Matching `*_L0_V6.BIN` (`45 KB`) + `*_L0_FAST7.BIN` (`195 KB`) | Follows Sony's native `Face/Eye Subject` (Bird/Animal/Human); `Hi-Res` hidden |
| **Bird** | `Normal` / `Hi-Res` | `BIRD_V6.BIN` (`2.38 MiB`) | `192×128` / `256×160` | `BIRD_L0_V6.BIN` + `BIRD_L0_FAST7.BIN` | Dedicated specialist; `Hi-Res` helps distant small birds |
| **Human** | `Normal` / `Hi-Res` | `HUMAN_V6.BIN` (`2.38 MiB`) | `192×128` / `256×160` | `HUMAN_L0_V6.BIN` + `HUMAN_L0_FAST7.BIN` | Dedicated specialist with local eye/head refinement |
| **Animal** | `Normal` / `Hi-Res` | `ANIMAL_V6.BIN` (`2.38 MiB`) | `192×128` / `256×160` | `ANIMAL_L0_V6.BIN` + `ANIMAL_L0_FAST7.BIN` | Dedicated specialist with local eye/head refinement |
| **Insect** | `Normal` / `Hi-Res` | `INSECT_V6.BIN` (`2.38 MiB`) | `192×128` / `256×160` | `INSECT_L0_V6.BIN` + `INSECT_L0_FAST7.BIN` | **Required for insects** (`Auto` does not include Insect) |
| **Plane** | `Normal` / `Hi-Res` | `PLANE_V6.BIN` (`2.38 MiB`) | `192×128` / `256×160` | `PLANE_L0_V6.BIN` + `PLANE_L0_FAST7.BIN` | Dedicated specialist with local nose/cockpit refinement |
| **Car** | `Normal` / `Hi-Res` | `CAR_V6.BIN` (`2.38 MiB`) | `192×128` / `256×160` | `CAR_L0_V6.BIN` + `CAR_L0_FAST7.BIN` | Dedicated specialist with local front/helmet refinement |
| **Train** | `Normal` only | `A1YOLO2.BIN` (filtered to Train) | `192×128` | None | Reuses resident multi-class model; no V6 specialist so `Hi-Res` is hidden |

> Both `Normal` and `Hi-Res` share the same `*_V6.BIN` weights and differ only in input resolution (`192×128` vs `256×160`). Without `A1MODELS/`, Subject AI disables cleanly while Pre-Capture, FL2/FL3, 3rd-Party 30fps, Full-Time DMF, and Movie Eye AF continue working normally.

4. **Model Families (3-Thread Custom Cortex-A35 NEON INT8 Engine)**:
   - **`A1YOLO2.BIN` (1 file, `2.58 MiB`)**: Unpruned stock **YOLO11n** INT8 PTQ (156 layers, `194.51 MMAC`, C3k2/SPPF/PAN-FPN/C2PSA + 16-bin DFL) powering `Auto` and `Train`.
   - **`*_V6.BIN` (6 files, `2.38 MiB` each)**: Single-class **YOLO11n-derived INT8 specialists** (159 layers, `189.36 MMAC` at `192×128`) trained with YOLO11l distillation, hard-negative mining, long-range curriculum learning, and a P3 part/eye head.
   - **`*_L0_V6.BIN` (6 files, `45 KB` each)**: Compact **14-layer INT8 local refiners** (`12.46 MMAC`, `96×96` crop from `L0 640×426`) for fine eye/head/nose/cockpit localization.
   - **`*_L0_FAST7.BIN` (6 files, `195 KB` each)**: Fast **16-layer INT8 local verifiers** (`15.11 MMAC`, `96×96` crop around the previous box, ~1/12 the compute of full-frame detection) for low-overhead tracking verification.

---

## 4. AF-S / AF-C Full-Time DMF

With `MENU → Setup → Extension → Full-Time DMF` set to `On` (default), you can turn the focus ring anytime without switching the camera to DMF or MF:

- **AF-C**: Turning the focus ring past the `~15°` anti-bump threshold immediately clears the green focus box and pauses AF without fighting the lens motor, gives smooth zero-deadzone micro-adjustments, and automatically resumes AF-C `~0.50 s` after you stop turning.
- **AF-S**: Works both idle and after focus lock — clears the green box and holds your manual focus position with zero pull-back until you release half-press.
- **Anti-Bump Deadzone**: Slight accidental touches (`< 30 ticks`) are masked in the CP layer so AF is not accidentally interrupted.

---

## 5. Native `FL2` / `FL3` Creative Looks

`FL2` and `FL3` are injected directly into Sony's native Creative Look list (`VV2 ↔ FL ↔ FL2 ↔ FL3 ↔ IN`, preserving all 10 stock looks and 6 custom slots) with **no extra toggle needed**:

- **Three native entry points**:
  1. `MENU → Exposure/Color → Color/Tone → Creative Look`;
  2. **`Fn` quick menu** (select `FL2` / `FL3` and adjust all 8 sub-parameters);
  3. **Standby control dials**.
- **Independent parameters, EXIF & playback**: `FL`, `FL2`, and `FL3` each keep independent 8-parameter tuning; RAW and JPEG write proper Creative Look EXIF (`FL2 / 22`, `FL3 / 23`) and show look icons in playback across landscape and portrait orientations.
- **Photo & standard Movie**: Automatically syncs across still and standard movie modes (respects stock disable rules when Picture Profile is active or in AUTO mode).
- **Auto-persistence**: Saved in dual-slot files **`A1FL23A.CFG`** and **`A1FL23B.CFG`** on the card root (keep them when upgrading the plugin).

---

## 6. 3rd-Party Lens AF-C 30 fps Unlock

Powered by the **R21** core engine contributed by [@bblabu123](https://github.com/bblabu123), lifting the 15 fps scheduling cap on 3rd-party lenses:

- **Toggle**: `MENU → Setup → Extension → 3rd-party 30fps` (default **`On`**, auto-saved in `A1EX2A/B.CFG`). Turning it **`Off`** immediately stops requests and prevents automatic re-activation across lens swaps, focus mode changes, and sleep/wake cycles.
- **Active shooting conditions**: **Compressed RAW + Electronic Shutter + `Hi+` + `AF-C`** (`Auto Review = Off` recommended).
- **Notes**: Do not stack external R21 plugins or diagnostics that occupy `CP Page 4 (0x00118000)`. Actual burst rate and AF tracking still depend on the specific lens hardware and camera timing.

---

## 7. Movie Human / Animal / Bird Eye AF

Unlocks Sony's native Animal and Bird Eye AF pipeline in Movie mode without any extra menu:

1. Switch the camera to **Movie mode** and set Focus Mode to **`AF-C`**.
2. Open `MENU → Focus → Face/Eye AF`, turn **`Face/Eye Prior. in AF`** and **`Face/Eye Frame Disp.`** ON, and choose **`Human`**, **`Animal`**, or **`Bird`** under **`Face/Eye Subject`**.

---

## 8. Daily Operation Notes

- **Normal Power Switch (Sleep / Wake)**: Supports Suspend-to-RAM automatically — no repeated battery pulls needed.
- **USB Photo Transfer**: Connecting USB automatically pauses and yields cleanly; unplugging resumes automatically.
- **Updating the Plugin or Formatting the Card**:
  - After replacing `A1PLUGIN.SO` / `A1PLUGIN.SHA`, always perform **one battery-pull cold boot** so the new binary loads (normal power-off suspends RAM and keeps the old binary).
  - Formatting a card in-camera erases `A1PLUGIN.SO`, `A1PLUGIN.SHA`, and `A1MODELS/` — re-run `install-card` afterwards.
- **Before Official Sony Firmware Updates**: Always follow the **[Uninstall & Restore Guide](Uninstall-Guide.md)** to return to pure stock 4.00 first.
