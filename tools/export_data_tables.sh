#!/bin/bash

# Makes the folder Falcon reads the game from, out of a copy of Minecraft the official launcher has installed on this PC:
#
#   <out>/assets/                 the client jar's assets, plus the sounds and languages the launcher keeps in assets/objects
#   <out>/data/                   the client jar's data pack (tags, recipes, loot tables, world generation)
#   <out>/registries.json ...     Falcon's data tables, exported from the running game by tools/data_exporter/FalconExport.java
#
# Nothing is downloaded: every file comes from your own installation, and the result stays out of the repository (/assets/ is
# git-ignored). Run Falcon with `--assets <out>/assets`, or put the folder where it looks by itself (see "Game assets" in README.md).

set -euo pipefail

die() { echo "$(basename "$0"): $*" >&2; exit 1; }

HERE=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" &>/dev/null && pwd)
ROOT=$(dirname "$HERE")

MC_DIR="${HOME}/.minecraft"
VERSION=""
OUT=""
JAVA_BIN=""
WANT_GAME_FILES=1
WANT_CLEAN=1

show_help() {
  cat <<EOF
Usage: $(basename "$0") [options]

  --minecraft <dir>   The launcher's game folder (default: ~/.minecraft)
  --version <id>      The installed version to export (default: the newest one in <dir>/versions)
  --out <dir>         Where to put the result (default: <repo>/assets/<version>)
  --java <dir>        A JDK's bin folder with java and javac, of the Java version the game needs
                      (default: the runtime the launcher downloaded for the game, then the ones on PATH)
  --tables-only       Only the data tables: do not unpack assets/ and data/
  --no-clean          Keep what a whole unpacked client jar leaves in <out> besides assets/ and data/
                      (its classes and signature: Falcon reads none of it)
  -h, --help          This help
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --minecraft) MC_DIR="$2"; shift 2 ;;
    --version) VERSION="$2"; shift 2 ;;
    --out) OUT="$2"; shift 2 ;;
    --java) JAVA_BIN="$2"; shift 2 ;;
    --tables-only) WANT_GAME_FILES=0; shift ;;
    --no-clean) WANT_CLEAN=0; shift ;;
    -h|--help) show_help; exit 0 ;;
    *) die "unknown option $1 (see --help)" ;;
  esac
done

[[ -d "$MC_DIR/versions" ]] || die "$MC_DIR has no versions folder: install the game with the official launcher and start it once, or pass --minecraft <dir>"
if [[ -z "$VERSION" ]]; then
  # (the newest folder that holds its own jar)
  while IFS= read -r dir; do
    name=$(basename "$dir")
    if [[ -f "$dir/$name.jar" ]]; then VERSION="$name"; break; fi
  done < <(ls -1dt "$MC_DIR"/versions/*/ 2>/dev/null)
  [[ -n "$VERSION" ]] || die "no installed version found in $MC_DIR/versions: start the game once from the launcher"
fi
JAR="$MC_DIR/versions/$VERSION/$VERSION.jar"
[[ -f "$JAR" ]] || die "$JAR is not there"
[[ -n "$OUT" ]] || OUT="$ROOT/assets/$VERSION"

# Java: the game's own runtime first (it is the version the game was built for).
if [[ -z "$JAVA_BIN" ]]; then
  while IFS= read -r candidate; do
    if [[ -x "$(dirname "$candidate")/java" ]]; then JAVA_BIN=$(dirname "$candidate"); break; fi
  done < <(find "$MC_DIR/runtime" -type f -name javac 2>/dev/null | sort -r)
fi
if [[ -z "$JAVA_BIN" ]]; then
  command -v javac >/dev/null && command -v java >/dev/null || die "no JDK found (java and javac): install one of the Java version the game needs, or pass --java <its bin folder>"
  JAVA_BIN=$(dirname "$(command -v javac)")
fi
[[ -x "$JAVA_BIN/java" && -x "$JAVA_BIN/javac" ]] || die "$JAVA_BIN has no java and javac"

WORK=$(mktemp -d "${TMPDIR:-/tmp}/falcon-export.XXXXXX")
trap 'rm -rf "$WORK"' EXIT

# The game's libraries (not the native ones: nothing here opens a window).
CLASSPATH=$(find "$MC_DIR/libraries" -type f -name '*.jar' ! -name '*natives*' | sort | tr '\n' ':')"$JAR"

echo "Exporting Minecraft $VERSION from $MC_DIR with $("$JAVA_BIN/java" -version 2>&1 | head -1)"
echo "[1/4] the game's own data generator reports"
mkdir -p "$WORK/gen" "$WORK/classes" "$WORK/run"
(cd "$WORK/gen" && "$JAVA_BIN/java" -cp "$CLASSPATH" net.minecraft.data.Main --reports --output "$WORK/gen/out" >"$WORK/gen.log" 2>&1) ||
  { tail -30 "$WORK/gen.log" >&2; die "the game's data generator failed"; }
REPORTS="$WORK/gen/out/reports"
[[ -f "$REPORTS/registries.json" ]] || die "the data generator wrote no registries.json"

echo "[2/4] Falcon's data tables"
"$JAVA_BIN/javac" -nowarn -cp "$CLASSPATH" -d "$WORK/classes" "$HERE/data_exporter/FalconExport.java" >"$WORK/javac.log" 2>&1 ||
  { cat "$WORK/javac.log" >&2; die "FalconExport.java does not compile against $VERSION (the game's classes changed: the exporter needs updating)"; }
mkdir -p "$OUT/biome-parameters"
(cd "$WORK/run" && "$JAVA_BIN/java" -cp "$WORK/classes:$CLASSPATH" FalconExport "$REPORTS" "$OUT" >"$WORK/export.log" 2>&1) ||
  { tail -40 "$WORK/export.log" >&2; die "the export failed"; }
grep -q "FalconExport: done" "$WORK/export.log" || { tail -40 "$WORK/export.log" >&2; die "the export did not finish"; }
cp "$REPORTS/registries.json" "$REPORTS/commands.json" "$OUT/"
cp "$REPORTS/biome_parameters/minecraft/overworld.json" "$OUT/biome-parameters/overworld.json"

TABLES=(registries.json model-states.json gameplay-facts.json facts.json items.json block-behaviours.json cached-collision.nbt creative-inventory.json
        entity-models.json movement-properties.nbt commands.json biome-parameters/overworld.json)
for f in "${TABLES[@]}"; do [[ -s "$OUT/$f" ]] || die "$f was not written"; done

if [[ $WANT_GAME_FILES -eq 1 ]]; then
  echo "[3/4] assets/ and data/ of the client jar"
  command -v unzip >/dev/null || die "unzip is needed to unpack the client jar (or pass --tables-only)"
  unzip -q -o "$JAR" 'assets/*' 'data/*' -d "$OUT"

  echo "[4/4] the sounds and languages of the launcher's asset store"
  INDEX_ID=$(grep -o '"assets"[[:space:]]*:[[:space:]]*"[^"]*"' "$MC_DIR/versions/$VERSION/$VERSION.json" | head -1 | sed 's/.*"\([^"]*\)"$/\1/')
  INDEX="$MC_DIR/assets/indexes/$INDEX_ID.json"
  if [[ -f "$INDEX" ]] && command -v python3 >/dev/null; then
    python3 -I - "$INDEX" "$MC_DIR/assets/objects" "$OUT/assets" <<'EOF'
import json, os, shutil, sys
index, objects, out = sys.argv[1:4]
copied = missing = 0
for name, entry in json.load(open(index))["objects"].items():
    parts = name.split("/")
    if ".." in parts or name.startswith("/") or not name.startswith("minecraft/"):
        continue
    source = os.path.join(objects, entry["hash"][:2], entry["hash"])
    if not os.path.isfile(source):
        missing += 1
        continue
    target = os.path.join(out, *parts)
    if os.path.isfile(target) and os.path.getsize(target) == entry["size"]:
        continue
    os.makedirs(os.path.dirname(target), exist_ok=True)
    shutil.copyfile(source, target)
    copied += 1
print("      %d files copied%s" % (copied, ", %d not downloaded by the launcher yet" % missing if missing else ""))
EOF
  else
    echo "      skipped (needs python3 and $INDEX): the game will run without sound"
  fi
fi

# What is left of a client jar that was unpacked whole into <out>: the game's classes, the jar's signature and three loose files.
# Falcon reads none of them (only assets/, data/ and the tables), and they are a few thousand files to carry to another PC. Only
# these names are touched, and only when they are what the jar holds: anything else in the folder is left alone.
if [[ $WANT_CLEAN -eq 1 ]]; then
  removed=()
  [[ -d "$OUT/net/minecraft" ]] && { rm -rf "$OUT/net/minecraft"; rmdir "$OUT/net" 2>/dev/null || true; removed+=("net/minecraft/"); }
  [[ -d "$OUT/com/mojang" ]] && { rm -rf "$OUT/com/mojang"; rmdir "$OUT/com" 2>/dev/null || true; removed+=("com/mojang/"); }
  if [[ -f "$OUT/META-INF/MANIFEST.MF" ]]; then
    rm -f "$OUT/META-INF/MANIFEST.MF" "$OUT/META-INF/LICENSE" "$OUT"/META-INF/MOJANGCS.*
    rmdir "$OUT/META-INF" 2>/dev/null || true
    removed+=("META-INF/")
  fi
  for f in flightrecorder-config.jfc pack.png version.json; do
    # (only the jar's own copy: the same bytes as in the jar)
    if [[ -f "$OUT/$f" ]] && command -v unzip >/dev/null && unzip -p "$JAR" "$f" 2>/dev/null | cmp -s - "$OUT/$f"; then
      rm -f "$OUT/$f"
      removed+=("$f")
    fi
  done
  if [[ ${#removed[@]} -gt 0 ]]; then echo "Removed the client jar's leftovers that Falcon does not read: ${removed[*]}"; fi
fi

echo
echo "Done: $OUT"
echo "  run Falcon with:   --assets \"$OUT/assets\""
echo "  or copy the folder to where Falcon looks by itself, e.g. next to Falcon.exe as  game/$VERSION/"
