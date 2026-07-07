#!/usr/bin/env bash
#
# bootstrap_shipwright_vr.sh
#
# Helper for the OoT Standalone Quest 6DOF VR effort described in
# docs/VR_QUEST_PORT.md.
#
# IMPORTANT: this decompilation repo cannot host the VR engine (it builds an N64
# ROM only). The VR port is a FORK OF SHIP OF HARKINIAN. This script clones that
# base next to this repo and prints the Android/Quest + OpenXR entry points so
# Phase 0 is one command. It performs read-only setup — it does not modify this
# repository.
#
# Usage:
#   tools/vr/bootstrap_shipwright_vr.sh [target_dir]
#
# Env:
#   SHIPWRIGHT_REPO   Override the clone URL (default: HarbourMasters upstream).
#                     Point this at YOUR fork once you have forked it.
#   SHIPWRIGHT_REF    Tag/branch to check out (default: the repo default branch).

set -euo pipefail

SHIPWRIGHT_REPO="${SHIPWRIGHT_REPO:-https://github.com/HarbourMasters/Shipwright.git}"
SHIPWRIGHT_REF="${SHIPWRIGHT_REF:-}"
TARGET_DIR="${1:-../Shipwright-VR}"

echo "==> OoT Quest VR bootstrap"
echo "    base repo : ${SHIPWRIGHT_REPO}"
echo "    target    : ${TARGET_DIR}"
echo

if ! command -v git >/dev/null 2>&1; then
  echo "error: git is required." >&2
  exit 1
fi

if [ -e "${TARGET_DIR}" ]; then
  echo "==> ${TARGET_DIR} already exists; skipping clone."
else
  echo "==> Cloning Ship of Harkinian (this is the VR fork base)..."
  git clone --recurse-submodules "${SHIPWRIGHT_REPO}" "${TARGET_DIR}"
fi

if [ -n "${SHIPWRIGHT_REF}" ]; then
  echo "==> Checking out ${SHIPWRIGHT_REF}..."
  git -C "${TARGET_DIR}" checkout "${SHIPWRIGHT_REF}"
  git -C "${TARGET_DIR}" submodule update --init --recursive
fi

cat <<'EOF'

==> Next steps (see docs/VR_QUEST_PORT.md for the full roadmap)

  Phase 0  Desktop baseline
    - Build SoH per its README (CMake). Requires an extracted oot.otr from a
      legally-owned OoT ROM. Confirm: window opens, Link moves with a gamepad.

  Phase 1  Standalone Quest bring-up (BIGGEST RISK)
    - Add an Android arm64-v8a target for libultraship + Shipwright, modeled on
      perfect-dark-pc-port/perfect_dark (its `port` branch /android JNI shell).
    - Get Fast3D rendering on GLES on-device (flat panel, gamepad).

  Phase 2+  OpenXR + per-eye + 6DOF + controllers + UX
    - OpenXR loader (Quest runtime): session + stereo swapchain (headlocked).
    - Per-eye GBI replay with asymmetric frustums (Fast3D display-list interp).
    - HMD pose -> game camera (analog of View_ApplyPerspective in this repo,
      src/code/z_view.c:299). Quest controllers -> input. HUD reprojection.

==> Reference projects
    Ship of Harkinian : https://github.com/HarbourMasters/Shipwright
    PD PC port (arm64): https://github.com/perfect-dark-pc-port/perfect_dark
    PD VR (Quest)     : https://github.com/Tsuey/perfect_dark_VR/tree/port
    OoT VR hook ref   : https://github.com/ShinyWindow/Shipwright-VR

EOF

echo "==> Done. VR engine work continues in: ${TARGET_DIR}"
