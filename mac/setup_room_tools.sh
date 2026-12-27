#!/usr/bin/env bash
# One-time setup for the 3D room: COLMAP, Brush and OpenCV. Safe to run again.
set -euo pipefail

BRUSH_VERSION=v0.3.0
BRUSH_FILE=brush-app-aarch64-apple-darwin.tar.xz
BRUSH_HOME="$HOME/.local/pathfinder/brush"
BRUSH_URL="https://github.com/ArthurBrussee/brush/releases/download/$BRUSH_VERSION/$BRUSH_FILE"

if command -v colmap >/dev/null; then
  echo "COLMAP: already installed"
else
  echo "COLMAP: installing with Homebrew"
  brew install colmap
fi

if [ -x "$BRUSH_HOME/brush_app" ]; then
  echo "Brush: already installed"
else
  echo "Brush: downloading $BRUSH_VERSION"
  mkdir -p "$BRUSH_HOME"
  download=$(mktemp -d)
  trap 'rm -rf "$download"' EXIT
  curl -fL --progress-bar -o "$download/$BRUSH_FILE" "$BRUSH_URL"
  curl -fsSL -o "$download/$BRUSH_FILE.sha256" "$BRUSH_URL.sha256"
  expected=$(awk '{print $1}' "$download/$BRUSH_FILE.sha256")
  actual=$(shasum -a 256 "$download/$BRUSH_FILE" | awk '{print $1}')
  if [ "$expected" != "$actual" ]; then
    echo "Brush download is damaged (checksum does not match). Run this again." >&2
    exit 1
  fi
  mkdir -p "$download/unpacked"
  tar -xJf "$download/$BRUSH_FILE" -C "$download/unpacked"
  binary=$(find "$download/unpacked" -type f -perm -u+x -name 'brush*' | head -1)
  if [ -z "$binary" ]; then
    echo "Brush download has no program in it." >&2
    exit 1
  fi
  cp "$binary" "$BRUSH_HOME/brush_app"
  chmod +x "$BRUSH_HOME/brush_app"
  xattr -dr com.apple.quarantine "$BRUSH_HOME/brush_app" 2>/dev/null || true
  echo "Brush: installed in $BRUSH_HOME"
fi

echo "Python packages: numpy, opencv-python-headless"
python3 -m pip install --quiet numpy opencv-python-headless

echo "All set. Make a room with: python3 mac/make_room.py <recording>"
