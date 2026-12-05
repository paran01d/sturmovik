#!/usr/bin/env bash
# Renders the store artwork (Steam library: packaging/steam/; the RecompLauncher store page:
# packaging/recomplauncher/) and the README screenshots (docs/screenshots/) with the game itself:
# headless, silent, from your own game files.
#   tools/make-art.sh [art|shots]...     (default: both)
# Needs: build/cmake/sturmovik, the game files in su25/ (or DATA=dir), ImageMagick (convert),
# python3 and the URW base35 fonts (Debian/Ubuntu: fonts-urw-base35) for the title.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BIN="${BIN:-$ROOT/build/cmake/sturmovik}"
DATA="${DATA:-$ROOT/su25}"
STEAM="$ROOT/packaging/steam"
RL="$ROOT/packaging/recomplauncher"
SHOTS="$ROOT/docs/screenshots"
FONTS=/usr/share/fonts/opentype/urw-base35
NODATE="-strip"   # no time stamps: the same files on every run
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
[ -x "$BIN" ] || { echo "no $BIN: build first (cmake --build build/cmake)" >&2; exit 1; }
command -v convert >/dev/null || { echo "needs ImageMagick (convert)" >&2; exit 1; }
what="${*:-art shots}"
# High-res frames keep the original's tall pixels: a --res N frame is N*320 wide per 4:3 of picture
# and N*200 high, shown 6/5 taller (--res 4 --aspect 16:9 is 1704x800 on disk, 16:9 on screen).
TALL=(-resize '100%x120%!')

# ---------------------------------------------------------------- store artwork
# The take-off script of the flight-model tests (tests/fm/takeoff.fly) flown to frame 1000: the
# Su-25 climbing out of a banked turn, seen at dusk (--tod 1) by a free camera ahead and to the
# right of it, tilted up so the plane is against the sky. Every format is cropped from two renders.
art() {
    [ -f "$FONTS/NimbusSans-BoldItalic.otf" ] || { echo "needs $FONTS (fonts-urw-base35)" >&2; exit 1; }
    mkdir -p "$STEAM" "$RL"
    local r=(--fly-script "$ROOT/tests/fm/takeoff.fly" --frames 1000 --data "$DATA" --headless
             --pos 134,1480,2779 --hpr 312,120,0 --zoom 8 --tod 1 --view-dist 8 --res 8)
    "$BIN" "${r[@]}" --aspect 16:9 --shot "$TMP/a.ppm" >/dev/null 2>&1
    "$BIN" "${r[@]}" --aspect 4:1 --shot "$TMP/b.ppm" >/dev/null 2>&1
    # the last 8 rows (the 200th line at 8x) are not drawn; then square pixels: a is 3408x1910
    # (16:9), b 7680x1910 (4:1), the plane in both about 940x640, its middle at y 1410 and
    # x 1690 (a) / 3826 (b)
    convert "$TMP/a.ppm" -crop 3408x1592+0+0 +repage "${TALL[@]}" "$TMP/a.png"
    convert "$TMP/b.ppm" -crop 7680x1592+0+0 +repage "${TALL[@]}" "$TMP/b.png"

    # title: red star, STURMOVIK, SU-25 ATTACK AIRCRAFT
    local star
    star=$(python3 -c "import math
c=150;print(' '.join(f'{c+(c if i%2==0 else c*.382)*math.sin(math.pi*i/5):.1f},{c-(c if i%2==0 else c*.382)*math.cos(math.pi*i/5):.1f}' for i in range(10)))")
    convert -size 300x300 xc:none -fill '#d81e1e' -stroke '#ffd84a' -strokewidth 10 -draw "polygon $star" "$TMP/star.png"
    convert -background none -fill white -font "$FONTS/NimbusSans-BoldItalic.otf" -pointsize 300 -kerning 6 \
        label:STURMOVIK -bordercolor none -border 30 PNG32:"$TMP/tt.png"
    convert "$TMP/tt.png" \( +clone -fill black -colorize 100 -background none -shadow 85x8+12+12 \) +swap \
        -background none -layers merge +repage -trim +repage PNG32:"$TMP/title.png"
    convert -background none -fill '#ffd84a' -font "$FONTS/NimbusSansNarrow-Bold.otf" -pointsize 110 -kerning 18 \
        label:"SU-25  ATTACK  AIRCRAFT" -trim +repage PNG32:"$TMP/sub.png"
    # one line (logo, header) and stacked (portrait capsule)
    convert -background none "$TMP/star.png" -resize 250x250 "$TMP/title.png" -gravity center +append PNG32:"$TMP/t1.png"
    convert -background none "$TMP/t1.png" -gravity center \( -size 1x40 xc:none \) "$TMP/sub.png" -append \
        -trim +repage -bordercolor none -border 40 PNG32:"$TMP/logo.png"
    convert -background none \( "$TMP/star.png" -resize 220x220 \) \( -size 1x30 xc:none \) "$TMP/title.png" \
        \( -size 1x50 xc:none \) "$TMP/sub.png" -gravity center -append -trim +repage PNG32:"$TMP/stack.png"

    # Steam: library capsule 600x900, wide capsule 920x430, page hero 3840x1240 (no text: Steam puts
    # the logo on it). RecompLauncher uses the capsule as its cover, the hero as its banner
    # (1920x620 or bigger) and the logo; its backdrop is 16:9, 3840x2160, the plane right of middle.
    convert "$TMP/a.png" -crop 1273x1910+1054+0 +repage -resize '600x900!' \
        \( "$TMP/stack.png" -resize 540x \) -gravity north -geometry +0+50 -composite $NODATE "$STEAM/capsule.png"
    convert "$TMP/b.png" -crop 2781x1300+1935+610 +repage -resize '920x430!' \
        \( "$TMP/logo.png" -resize 470x \) -gravity northwest -geometry +18+22 -composite $NODATE "$STEAM/header.png"
    convert "$TMP/b.png" -crop 5265x1700+140+210 +repage -resize '3840x1240!' $NODATE "$STEAM/hero.png"
    convert "$TMP/logo.png" -resize 1280x $NODATE PNG32:"$STEAM/logo.png"
    # the shortcut's icon (Properties, the square next to the name): the star on the dusk sky, square
    convert -size 1024x1024 xc:none -fill '#5F5F8A' -draw "roundrectangle 0,0 1023,1023 160,160" \
        \( "$TMP/star.png" -resize 800x800 \) -gravity center -composite -resize 512x512 $NODATE PNG32:"$STEAM/icon.png"
    convert "$TMP/b.png" -crop 3396x1910+1517+0 +repage -resize '3840x2160!' $NODATE "$RL/backdrop.png"
    echo "art: $STEAM/{capsule,header,hero,logo,icon}.png $RL/backdrop.png"
}

# ---------------------------------------------------------------- screenshots
# Two scripted take-offs from the first 1991 mission (RECON), day and night, with the modern
# display (--res 4 --aspect 16:9 --view-dist 4): the cockpit, then the outside views.
shots() {
    mkdir -p "$SHOTS"
    local Z="0,0,0,0,0,0,0,0,0,0,0,0" K9="Enter,Enter,Enter,Enter,Enter,Enter,Enter,Enter,Enter"
    cat > "$TMP/day.txt" <<EOF
0 key 5
60 shot $TMP/runway.ppm
430 stick 0 70
460 stick 0 0
560 shot $TMP/climb.ppm
650 key g
700 key F5
720 shot $TMP/chase.ppm
721 key F4
740 shot $TMP/side.ppm
741 key sF6
790 shot $TMP/orbit.ppm
791 key F9
800 shot $TMP/overhead.ppm
801 end
EOF
    cat > "$TMP/night.txt" <<EOF
0 key 5
430 stick 0 70
460 stick 0 0
600 shot $TMP/night-cockpit.ppm
650 key g
700 key F4
720 shot $TMP/night-side.ppm
721 end
EOF
    local run=(--data "$DATA" --screen frontend --headless --keys "$K9" --res 4 --aspect 16:9 --view-dist 4)
    "$BIN" "${run[@]}" --cfg "$TMP/d.cfg" --picks "0,0,1,20,0,2,6,1,$Z,0,0,0,15" --flight "$TMP/day.txt" \
        --shot "$TMP/end.ppm" >/dev/null 2>&1
    "$BIN" "${run[@]}" --cfg "$TMP/n.cfg" --picks "5,0,1,20,0,2,6,1,$Z,0,0,0,15" --flight "$TMP/night.txt" \
        --shot "$TMP/end.ppm" >/dev/null 2>&1
    for s in runway climb chase side orbit overhead night-cockpit night-side; do
        # 1704x960, 16:9; each row repeated (4 or 5 times), not blended: crisp and small
        convert "$TMP/$s.ppm" -sample '100%x120%!' $NODATE "$SHOTS/$s.png"
    done
    echo "shots: $SHOTS/*.png"
}

for w in $what; do
    case "$w" in
        art) art ;;
        shots) shots ;;
        *) echo "unknown: $w (art, shots)" >&2; exit 1 ;;
    esac
done
