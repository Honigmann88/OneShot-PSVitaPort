#!/usr/bin/env bash
# Package standalone OneShot-PSVita.vpk (VitaDB-ready, zero copyrighted Steam assets).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WS=""
OUT=""
TITLE_ID="ONESHOT01"
PROFILE="real-vita"
APP_VER="01.00"
while [[ $# -gt 0 ]]; do
    case "$1" in
        -h|--help) printf 'usage: %s [--ws DIR] [--profile real-vita|vita3k] [--out DIR] [--title-id ID]\n' "$0"; exit 0;;
        --ws|--profile|--out|--title-id)
            [[ $# -ge 2 && "$2" != --* && -n "$2" ]] || { printf 'missing value for %s\n' "$1" >&2; exit 2; } ;;
    esac
    case "$1" in
        --ws) WS="$2"; shift 2;;
        --out) OUT="$2"; shift 2;;
        --title-id) TITLE_ID="$2"; shift 2;;
        --profile) PROFILE="$2"; shift 2;;
        *) echo "usage: $0 [--ws DIR] [--out DIR] [--title-id ID] [--profile real-vita|vita3k]" >&2; exit 2;;
    esac
done
[[ "$TITLE_ID" =~ ^[A-Z0-9]{9}$ ]] || { echo 'TITLE_ID must be 9 uppercase letters/digits' >&2; exit 2; }
[[ "$PROFILE" == real-vita || "$PROFILE" == vita3k ]] || { echo 'invalid profile' >&2; exit 2; }

WS="${WS:-$ROOT/build/$PROFILE}"
OUT="${OUT:-$WS/packages}"
VITASDK="${VITASDK:?set VITASDK to the VitaSDK root}"
WS="$(realpath -m "$WS")"
OUT="$(realpath -m "$OUT")"
BIN="$VITASDK/bin"
ELF="$WS/build/mkxp-z-parity-$PROFILE/mkxp-z"
[[ -s "$ELF" ]] || { echo "missing engine ELF: $ELF" >&2; exit 1; }
for tool in arm-vita-eabi-strip vita-elf-create vita-make-fself vita-mksfoex vita-pack-vpk; do
    [[ -x "$BIN/$tool" ]] || { echo "missing tool: $BIN/$tool" >&2; exit 1; }
done

ART="$ROOT/launcher/livearea-oneshot"
for f in icon0.png bg.png startup.png template.xml; do
    [[ -s "$ART/$f" ]] || { echo "missing LiveArea asset: $ART/$f" >&2; exit 1; }
done

mkdir -p "$OUT"
STAGE="$(mktemp -d "$OUT/.oneshot-stage.XXXXXX")"
trap 'rm -rf -- "$STAGE"' EXIT

"$BIN/arm-vita-eabi-strip" --strip-debug "$ELF" -o "$STAGE/eboot-stripped.elf"
"$BIN/vita-elf-create" "$STAGE/eboot-stripped.elf" "$STAGE/eboot.velf"
"$BIN/vita-make-fself" -c "$STAGE/eboot.velf" "$STAGE/eboot.bin"

# Extended memory mode (ATTRIBUTE2=12) required for 160 MiB engine heap + Ruby Fibers + vitaGL pools.
"$BIN/vita-mksfoex" \
    -d ATTRIBUTE2=12 \
    -s "TITLE_ID=$TITLE_ID" \
    -s "APP_VER=$APP_VER" \
    -s "STITLE=OneShot" \
    "OneShot" \
    "$STAGE/param.sfo"

LAUNCHER_ARGS=(
    -a "$ROOT/launcher/native-backend.txt=launcher-backend.txt"
    -a "$ROOT/launcher/font-display.ttf=font-display.ttf"
    -a "$ROOT/LICENSES/Rajdhani.txt=licenses/Rajdhani.txt"
    -a "$ROOT/LICENSES/Vita-illustration.txt=licenses/Vita-illustration.txt"
)
for ui in "$ROOT"/launcher/ui/*.png; do
    LAUNCHER_ARGS+=(-a "$ui=ui/$(basename "$ui")")
done
for sfx in "$ROOT"/launcher/sfx/*.ogg; do
    LAUNCHER_ARGS+=(-a "$sfx=sfx/$(basename "$sfx")")
done

VPK="$OUT/OneShot-PSVita.vpk"
rm -f "$VPK"
(cd "$STAGE" && "$BIN/vita-pack-vpk" \
    -s param.sfo -b eboot.bin \
    -a "$ART/icon0.png=sce_sys/icon0.png" \
    -a "$ART/bg.png=sce_sys/livearea/contents/bg.png" \
    -a "$ART/startup.png=sce_sys/livearea/contents/startup.png" \
    -a "$ART/template.xml=sce_sys/livearea/contents/template.xml" \
    -a "$ROOT/launcher/mkxp.json=mkxp.json" \
    -a "$ROOT/launcher/legacy_ruby_compat.rb=legacy_ruby_compat.rb" \
    -a "$ROOT/launcher/rgss_extensions.rb=rgss_extensions.rb" \
    -a "$ROOT/launcher/essentials_compat.rb=essentials_compat.rb" \
    -a "$ROOT/launcher/essentials_natives.rb=essentials_natives.rb" \
    -a "$ROOT/launcher/json_natives.rb=json_natives.rb" \
    -a "$ROOT/launcher/time_strftime_guard.rb=time_strftime_guard.rb" \
    -a "$ROOT/launcher/safe_save.rb=safe_save.rb" \
    -a "$ROOT/launcher/save_backup.rb=save_backup.rb" \
    -a "$ROOT/launcher/performance_patch.rb=performance_patch.rb" \
    -a "$ROOT/launcher/sprite_fastpath.rb=sprite_fastpath.rb" \
    -a "$ROOT/launcher/xp_scene_switch.rb=xp_scene_switch.rb" \
    -a "$ROOT/launcher/native_events.rb=native_events.rb" \
    -a "$ROOT/launcher/vxace_map_speedups.rb=vxace_map_speedups.rb" \
    -a "$ROOT/launcher/vita_controls.rb=vita_controls.rb" \
    -a "$ROOT/launcher/vita_tap_to_walk.rb=vita_tap_to_walk.rb" \
    -a "$ROOT/launcher/crash_rescue.rb=crash_rescue.rb" \
    -a "$ROOT/launcher/cheats.rb=cheats.rb" \
    -a "$ROOT/assets/ca-certificates.crt=ca-certificates.crt" \
    -a "$ROOT/assets/TimGM6mb.sf2=TimGM6mb.sf2" \
    -a "$ROOT/LICENSES/FluidLite.txt=licenses/FluidLite.txt" \
    -a "$ROOT/LICENSES/TimGM6mb.txt=licenses/TimGM6mb.txt" \
    -a "$ROOT/assets/liberation.ttf=font.ttf" \
    -a "$ROOT/assets/wqymicrohei.ttf=font-cjk.ttf" \
    -a "$ROOT/LICENSES/WenQuanYi.txt=licenses/WenQuanYi.txt" \
    -a "$ROOT/THIRD-PARTY-NOTICES.md=THIRD-PARTY-NOTICES.md" \
    -a "$ROOT/COPYING=licenses/GPL-2.0.txt" \
    -a "$ROOT/LICENSES/GPL-3.0.txt=licenses/GPL-3.0.txt" \
    -a "$ROOT/LICENSES/LGPL-2.1.txt=licenses/LGPL-2.1.txt" \
    -a "$ROOT/LICENSES/LGPL-3.0.txt=licenses/LGPL-3.0.txt" \
    -a "$ROOT/LICENSES/Liberation.txt=licenses/Liberation.txt" \
    -a "$ROOT/LICENSES/Kosugi.txt=licenses/Kosugi.txt" \
    -a "$ROOT/LICENSES/math-neon.txt=licenses/math-neon.txt" \
    -a "$ROOT/LICENSES/curl.txt=licenses/curl.txt" \
    -a "$ROOT/LICENSES/MPL-2.0.txt=licenses/MPL-2.0.txt" \
    -a "$ROOT/src/display/libnsgif/COPYING=licenses/libnsgif.txt" \
    "${LAUNCHER_ARGS[@]}" \
    "$VPK")

sha256sum "$VPK"
