#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# check-clean -- clean-room gate (AGENTS.md rule 1, LEGAL.md). Scans the
# working tree (tracked + untracked, minus .git/build/tooling dirs) for:
#   1. artefacts: binary extensions, renamed PE/ELF binaries (magic bytes),
#      oversized files (> 1 MiB — manifests are text, nothing needs to be big)
#   2. original game assets and third-party archives by extension or magic
#   3. decompiler/disassembly identifiers in text files
#   4. C++ / Python sources (family rules: C11 only, no Python anywhere)
# Exits nonzero with the offender list. usage: check-clean.sh [repo-root]
set -eu

ROOT=${1:-${AOW_SOURCE_DIR:-.}}
cd "$ROOT"

top=$(git rev-parse --show-toplevel) || {
  echo "check-clean: cannot determine repository root"
  exit 1
}
if [ "$(pwd -P)" != "$top" ]; then
  echo "check-clean: must run at repository root: $top"
  exit 1
fi

status=0
fail() { echo "check-clean: $*"; status=1; }

# Never scan nothing: outside a git work tree (or on git failure) the file
# list would be empty and the scan would report a vacuous "clean". Fail hard.
if ! git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
  echo "check-clean: $ROOT is not a git work tree — refusing to scan nothing"
  exit 1
fi

# tracked + untracked files, minus VCS/build/session-tooling trees. The list
# stays NUL-separated on disk: a newline inside a filename would otherwise
# split it into two bogus paths and skip the file entirely (gate bypass), so
# any newline/NUL count mismatch fails closed. Listing/filter errors abort
# the scan (never a vacuous "clean"); scratch files live under
# /srv/storage/tmp, never /tmp (AGENTS.md rule 8).
if [ -d /srv/storage/tmp ]; then
  TMPDIR=/srv/storage/tmp
elif [ -z "${TMPDIR:-}" ] || [ "$TMPDIR" = /tmp ]; then
  echo "check-clean: /srv/storage/tmp unavailable and TMPDIR not set to a non-/tmp directory"
  exit 1
fi
export TMPDIR
scratch=$(mktemp -d "$TMPDIR/aow-check-clean.XXXXXX")
cached=$scratch/cached
untracked_raw=$scratch/untracked-raw
untracked=$scratch/untracked
trap 'rm -rf "$scratch"' 0
trap 'exit 1' HUP INT TERM

if ! git ls-files -s -z >"$cached"; then
  echo "check-clean: git file listing failed — refusing to scan an incomplete list"
  exit 1
fi
if ! git ls-files -z --others >"$untracked_raw"; then
  echo "check-clean: git file listing failed — refusing to scan an incomplete list"
  exit 1
fi
for list in "$cached" "$untracked_raw"; do
  n_entries=$(tr -dc '\0' <"$list" | wc -c | tr -d ' ')
  n_lines=$(tr '\0' '\n' <"$list" | wc -l | tr -d ' ')
  if [ "$n_lines" != "$n_entries" ]; then
    echo "check-clean: filename with embedded newline present — refusing to scan a splittable list"
    exit 1
  fi
done
tr '\0' '\n' <"$untracked_raw" >"$untracked.lines"
: >"$untracked"
while IFS= read -r f; do
  case "$f" in
    .git/*|.v2c/*|.video_agent/*|build/*|build-*/*|dist/*|Testing/*|notes-private/*) ;;
    *) printf '%s\n' "$f" >>"$untracked" ;;
  esac
done <"$untracked.lines"
if ! sort -u "$untracked" >"$untracked.sorted"; then
  echo "check-clean: file sort failed — refusing to scan an incomplete list"
  exit 1
fi
tr '\0' '\n' <"$cached" >"$cached.lines"
cached_count=$(wc -l <"$cached.lines" | tr -d ' ')
filtered_untracked_count=$(wc -l <"$untracked.sorted" | tr -d ' ')
if [ $((cached_count + filtered_untracked_count)) -eq 0 ]; then
  echo "check-clean: empty file list — refusing to scan nothing"
  exit 1
fi
cached_files=$(cat "$cached.lines")
untracked_files=$(cat "$untracked.sorted")

has_symlink_component() {
  cur=$1
  while :; do
    if [ -L "$cur" ]; then
      return 0
    fi
    case "$cur" in
      */*) cur=${cur%/*} ;;
      *) return 1 ;;
    esac
  done
}

# decompiler-derived identifiers (isleforge family regex)
dec_regex='\bFUN_[0-9a-fA-F]{6,}|\bDAT_00[0-9a-fA-F]+|\bundefined[1248]\b|\b__thiscall\b|\b(sub|byte|word|dword|qword|unk|loc|off)_[0-9a-fA-F]{4,}\b|(^|[ \t])(0x)?[0-9a-fA-F]{6,8}:?[ \t]+(mov|push|pop|call|jmp|jne|je|jz|jnz|lea|add|sub|xor|test|cmp|ret|retn|int3|nop)\b'

OLDIFS=$IFS
IFS='
'
set -f  # no globbing: a repo file like "[a].c" must not expand to "a.c"
scan_file() {
  f=$1
  data_path=$2
  label=$3
  size=$(wc -c <"$data_path" | tr -d ' ')
  if [ "$size" -gt 1048576 ]; then
    fail "oversized (> 1 MiB): $label"
  fi
  case "$f" in
    *.py) fail "python source (no Python, AGENTS.md): $label" ;;
    *.cpp|*.cc|*.cxx|*.hpp|*.hh|*.hxx) fail "C++ source (C11 only, AGENTS.md): $label" ;;
    *.exe|*.dll|*.so|*.so.*|*.a|*.o|*.obj|*.bin|*.dylib|*.lib) fail "binary artefact: $label" ;;
    *.[iI][lL][bB]|*.[hH][sS][mM]|*.[cC][sS][mM]|*.[hH][sS][sS]|*.[pP][fF][sS]|\
    *.[mM][lL][dD]|*.[cC][aA][mM]|*.[dD][pP][lL]|*.[iI][tT]|*.[wW][aA][vV]|\
    *.[mM][pP]3|*.[aA][oO][wW]|*.[aA][oO][cC]|*.[sS][aA][vV]) fail "AoW asset extension: $label" ;;
    *.[zZ][iI][pP]|*.[rR][aA][rR]|*.7[zZ]|*.[tT][aA][rR]|*.[tT][gG][zZ]|*.[gG][zZ]|*.[bB][zZ]2|*.[xX][zZ]|*.[tT][bB][zZ]2|*.[tT][xX][zZ]) fail "archive extension: $label" ;;
  esac
  if [ "$size" -ge 262 ]; then
    if ! tar_magic=$(od -An -tx1 -j257 -N5 -- "$data_path"); then
      fail "cannot read tar magic: $label"
      return
    fi
    if [ "$tar_magic" = " 75 73 74 61 72" ]; then
      fail "archive magic (tar ustar): $label"
    fi
  fi
  if ! h=$(od -An -tx1 -N4 -- "$data_path"); then
    fail "cannot read file header: $label"
    return
  fi
  case "$h" in
    " 4d 5a"|" 4d 5a "*) fail "magic MZ (PE binary): $label" ;;
    " 7f 45 4c 46") fail "magic ELF: $label" ;;
    " fe ed fa ce"|" ce fa ed fe"|" fe ed fa cf"|" cf fa ed fe"|" ca fe ba be"|" be ba fe ca") fail "magic Mach-O:$h: $label" ;;
    " 52 49 46 46")
      if ! riff_subtype=$(od -An -tx1 -j8 -N4 -- "$data_path"); then
        fail "cannot read RIFF subtype: $label"
        return
      fi
      if [ "$riff_subtype" = " 57 41 56 45" ]; then
        fail "AoW asset magic: RIFF/WAVE: $label"
      fi ;;
    " 04 49 4c 42"|" 43 46 53 00"|" 4d 4c 44 03"|" 1c df 44 21"|" 49 4d 50 4d") fail "AoW asset magic:$h: $label" ;;
    " 50 4b 03 04"|" 50 4b 05 06"|" 52 61 72 21"|" 37 7a bc af") fail "archive magic:$h: $label" ;;
    " 1f 8b"|" 1f 8b "*) fail "archive magic (gzip):$h: $label" ;;
    " 42 5a 68"|" 42 5a 68 "*) fail "archive magic (bzip2):$h: $label" ;;
    " fd 37 7a 58") fail "archive magic (xz):$h: $label" ;;
  esac
  set +e
  grep -qE "$dec_regex" -- "$data_path"
  grc=$?
  set -e
  if [ "$grc" -eq 0 ]; then
    fail "decompiler-derived identifier: $label"
  elif [ "$grc" -ge 2 ]; then
    fail "text scan error (grep rc=$grc): $label"
  fi
}

for f in $cached_files; do
  tab=$(printf '\t')
  entry=${f%%"$tab"*}
  path=${f#*"$tab"}
  mode=${entry%% *}
  rest=${entry#* }
  oid=${rest%% *}
  case "$mode" in
    120000) fail "symlink prohibited in index: $path"; continue ;;
    160000) fail "gitlink prohibited in index: $path"; continue ;;
  esac
  if has_symlink_component "$path"; then
    fail "symlink component prohibited in working tree: $path"
    continue
  fi
  blob=$scratch/blob
  if ! git cat-file -p "$oid" >"$blob"; then
    fail "cannot read staged blob: $path"
    continue
  fi
  scan_file "$path" "$blob" "staged:$path"
  if [ -L "$path" ]; then
    fail "symlink prohibited in working tree: $path"
  elif [ -f "$path" ]; then
    scan_file "$path" "$path" "$path"
  elif [ -e "$path" ]; then
    fail "non-regular entry in working tree: $path"
  fi
done
for f in $untracked_files; do
  if has_symlink_component "$f"; then
    fail "symlink component prohibited in working tree: $f"
  elif [ -L "$f" ]; then
    fail "symlink prohibited in working tree: $f"
  elif [ -d "$f" ]; then
    fail "nested directory or embedded repository prohibited: $f"
  elif [ -f "$f" ]; then
    scan_file "$f" "$f" "$f"
  else
    fail "unscannable non-regular entry in working tree: $f"
  fi
done
IFS=$OLDIFS
set +f

if [ "$status" -ne 0 ]; then
  echo "check-clean: FAILED (see above)"
  exit 1
fi
echo "check-clean: clean"
