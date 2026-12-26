# Play videos on the NVIDIA card (libva-nvidia-driver). Only when its driver is really loaded: with Secure Boot
# on, or on an Intel/AMD card, libva has to pick the driver itself.
if [ -z "${LIBVA_DRIVER_NAME:-}" ] && [ -e /proc/driver/nvidia/version ]; then
    export LIBVA_DRIVER_NAME=nvidia
fi
