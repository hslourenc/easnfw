#!/usr/bin/env bash
set -euo pipefail

ncs_version="v3.4.2"
img_type="development"
sign_key=""
components="sensor,cloud"
components_set=0

usage() {
  cat <<'EOF'
Usage:
  ./build_easnfw.sh [--components LIST] [options]

Options:
  --components LIST   Components to build: sensor, cloud, or both.
                      Accepts comma-separated values; may be repeated.
                      (default: sensor,cloud)
  --img-type TYPE     sensor image type: hil, development, debug, production
                      (default: development)
  --ncs-version VER   NCS version (default: v3.4.2)
  --sign-key PATH     Boot signature key path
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
    --img-type)
      [[ $# -ge 2 ]] || { echo "Error: --img-type requires a value" >&2; exit 2; }
      img_type="$2"
      shift 2
      ;;
    --ncs-version)
      [[ $# -ge 2 ]] || { echo "Error: --ncs-version requires a value" >&2; exit 2; }
      ncs_version="$2"
      shift 2
      ;;
    --sign-key)
      [[ $# -ge 2 ]] || { echo "Error: --sign-key requires a path" >&2; exit 2; }
      sign_key="$2"
      shift 2
      ;;
    -h|--help)
      usage
      exit 0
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

case "$img_type" in
  hil|development|debug|production) ;;
  *)
    echo "Error: invalid image type: $img_type" >&2
    exit 2
    ;;
esac

# Convert commas to spaces, then validate and de-duplicate components.
components="${components//,/ }"
build_sensor=0
build_cloud=0

for component in $components; do
  case "$component" in
    sensor) build_sensor=1 ;;
    cloud)  build_cloud=1 ;;
    *)
      echo "Error: unknown component: $component (expected sensor or cloud)" >&2
      exit 2
      ;;
  esac
done

sensor_defines=()
case "$img_type" in
  hil)        sensor_defines+=("-DEXTRA_CONF_FILE=hil.conf") ;;
  development) ;; # prj.conf (base conf file) already contains development image configs
  debug)      sensor_defines+=("-DEXTRA_CONF_FILE=dbg.conf") ;;
  production) sensor_defines+=("-DEXTRA_CONF_FILE=prod.conf") ;;
esac

if [[ -n "$sign_key" ]]; then
  sensor_defines+=("-DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE=$sign_key")
fi

if ((${#sensor_defines[@]})); then
  sensor_defines=(-- "${sensor_defines[@]}")
fi

cloud_defines=()
case "$img_type" in
  hil)        sensor_defines+=("-DEXTRA_CONF_FILE=hil.conf") ;;
  development) ;; # prj.conf (base conf file) already contains development image configs
  debug)      sensor_defines+=("-DEXTRA_CONF_FILE=dbg.conf") ;;
  production) sensor_defines+=("-DEXTRA_CONF_FILE=prod.conf") ;;
esac

if [[ -n "$sign_key" ]]; then
  cloud_defines+=("-DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE=$sign_key")
fi

if ((${#cloud_defines[@]})); then
  cloud_defines=(-- "${cloud_defines[@]}")
fi

# TODO: if def-env-var, run `source <ncs-path>/<ncs-version>/zephyr/zephyr-env.sh` (need ncs-path)

if ((build_sensor)); then
  nrfutil sdk-manager toolchain launch --ncs-version "$ncs_version" -- \
    source <west topdir>/
    west build --pristine \
      -b nrf5340_audio_dk/nrf5340/cpuapp \
      fw/easnfw-sensor/app \
      --build-dir fw/easnfw-sensor/app/build \
      "${sensor_cmake_args[@]}"
fi

sensor_cmake_args=()
if ((${#sensor_defines[@]})); then
  sensor_cmake_args+=(-- "${sensor_defines[@]}")
fi

if ((build_cloud)); then
  nrfutil sdk-manager toolchain launch --ncs-version "$ncs_version" -- \
    west build --pristine \
      -b nrf9151dk/nrf9151/ns \
      fw/easnfw-cloud/app \
      --build-dir fw/easnfw-cloud/app/build \
      -- "${cloud_defines[@]}"
fi
