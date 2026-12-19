# OneShot — PS Vita Port (Public Beta)

An open-source PlayStation Vita port of the 2016 PC game **OneShot**, built on [mkxp-z-vita / HardRPG](https://github.com/) with native Vita replacements for all fourth-wall PC mechanics.

> **Disclaimer:** This repository and its releases contain **no copyrighted game assets**. You must own a legal copy of *OneShot* (2016 Steam / itch.io release — not *World Machine Edition*) and supply your own game files.

---

## Features
* **Standalone LiveArea Bubble (`ONESHOT01`)** with direct auto-launch.
* **Native PS Vita System Integration:** Reads your PS Vita system nickname, supports sleep/save/resume, and renders thread-safe in-game popup dialogs.
* **In-Game Documents & Wallpaper Viewer:** Read clue `.txt` / image files written by the game and view active `Wallpaper.set` clues without leaving the game.
* **Movable Clover / Journal Overlay:** Semi-transparent floating overlay that runs live over gameplay without pausing Niko.
* **Virtual Window Drag Mode:** Slide the rendered game frame off any screen edge to trigger `Sprite#obscured` puzzles natively on Vita hardware.

---

## Installation

1. Download **`OneShot-PSVita.vpk`** from the [Releases](../../releases) page and install it on your PS Vita via **VitaShell**.
2. On your PC, open your legal *OneShot* installation folder (e.g., `Steam/steamapps/common/OneShot/`).
3. Copy your game asset files and folders to `ux0:/data/oneshot/` on your PS Vita:
   * `Data/`
   * `Graphics/`
   * `Audio/`
   * `Fonts/`
   * `xScripts.rxdata`
   * *(Include `Wallpaper/`, `Journal/`, and `Languages/` if present in your install folder.)*
4. Launch the **OneShot** bubble from the LiveArea.

---

## PS Vita Controls

| Input | Action |
| :--- | :--- |
| **D-Pad / Left Stick** | Move |
| **Cross / Circle** | Interact / Cancel & Menu |
| **L + R + Triangle** | Open **Docs & Wallpaper Viewer** and launch **Window Drag Mode** |
| **Window Drag Mode** | **Left Stick / D-Pad / Touch** to slide frame off-edge · **Circle** to snap back |
| **L + R + Square** | Toggle movable **Clover / Journal Overlay** |
| **Journal Overlay** | **Right Stick / Touch** to move · **L + R + Up / Down** to adjust opacity |
| **L + R + Start** | Display & performance settings |

---

## Current Status & Known Notes
* **Status:** Public Beta — booted, tested, and verified on real PS Vita hardware through all core fourth-wall mechanics.
* Full playthrough testing (Base Route + Solstice) is ongoing. Please open a GitHub Issue with your location and exact error/behavior if you encounter any script or puzzle bugs.
* Outdoor areas with heavy lighting effects may dip below 60 FPS; `frameSkip` is enabled by default to preserve normal movement speed.

---

## Building from Source
Requires **VitaSDK**, `vitaGL`, and the `mkxp-z-vita` build dependencies inside Linux/WSL2:
1. Build the Vita binary with `ninja` using the project's VitaSDK toolchain setup.
2. Package the standalone VPK using `package-oneshot-vita.sh` (Title ID `ONESHOT01`).

---

## Credits & Acknowledgments
* **OneShot** by Future Cat (Eliza Velasquez, Nightmargin, GIRakaCHEEZER).
* **mkxp-oneshot** for the original open-source OneShot engine bindings.
* **mkxp-z** & **HardRPG (`mkxp-z-vita`)** for the RPG Maker XP / Vita engine foundation.
* **VitaSDK** & **vitaGL** teams.