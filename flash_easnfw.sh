#!/usr/bin/env bash
set -euo pipefail

ncs_version="v3.4.2"
components="sensor,cloud"
components_set=0

usage() {
  cat <<'EOF'
Usage:
  ./flash_easnfw.sh [--components LIST] [options]

Options:
  --components LIST   Components to flash: sensor, cloud, or both.
                      Accepts comma-separated values; may be repeated.
                      (default: sensor,cloud)
  --ncs-version VER   NCS version (default: v3.4.2)
  -h, --help          Show this help
EOF
}

while (($#)); do
  case "$1" in
    --components)
      [[ $# -ge 2 ]] || { echo "Error: --components requires a value" >&2; exit 2; }
      if ((components_set)); then
        components="${components:+$components,}$2"
      else
        components="$2"
        components_set=1
      fi
      shift 2
      ;;
    --ncs-version)
      [[ $# -ge 2 ]] || { echo "Error: --ncs-version requires a value" >&2; exit 2; }
      ncs_version="$2"
      shift 2
      ;;
    *)
      echo "Error: unknown option: $1" >&2
      usage >&2
      exit 2
      ;;
  esac
done

if [[ -z "$components" ]]; then
  echo "Error: specify at least one component" >&2
  usage >&2
  exit 2
fi

# Convert commas to spaces, then validate and de-duplicate components.
components="${components//,/ }"
flash_sensor=0
flash_cloud=0

for component in $components; do
  case "$component" in
    sensor) flash_sensor=1 ;;
    cloud)  flash_cloud=1 ;;
    *)
        echo "Error: unknown component: $component (expected sensor or cloud)" >&2
        exit 2
        ;;
  esac
done

if ((flash_sensor)); then
    nrfutil sdk-manager toolchain launch --ncs-version "$ncs_version" -- \
        west flash --build-dir fw/easnfw-sensor/app/build
fi

if ((flash_cloud)); then
    nrfutil sdk-manager toolchain launch --ncs-version "$ncs_version" -- \
        west flash --build-dir fw/easnfw-cloud/app/build
fi
