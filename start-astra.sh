#!/usr/bin/env bash
# Run the packaged BIOS disk using Linux QEMU. WSLg is optional.
set -euo pipefail
cd -- "$(dirname -- "$0")"

fail() { printf 'Astra: %s\n' "$*" >&2; exit 1; }
gui=0
if [[ -n ${DISPLAY:-} || -n ${WAYLAND_DISPLAY:-} ]]; then gui=1; fi
case ${1:-} in
    --headless) gui=0 ;;
    '') ;;
    *) fail 'Usage: bash start-astra.sh [--headless]' ;;
esac

find_qemu() {
    command -v qemu-system-i386 || command -v qemu-system-x86_64 || true
}

# Check the disk before requesting permission to install any packages.
disk=astra.img
archive=dist/Astra-x86.zip
packages=()
if [[ -f $disk ]]; then
    [[ $(stat -c %s "$disk") == 8388608 ]] || fail 'Unexpected disk size. Keep a backup and extract Astra into a new folder.'
elif [[ -f $archive && ! -e $disk && ! -L $disk ]]; then
    command -v unzip >/dev/null || packages+=(unzip)
else
    fail 'Missing astra.img. Extract all files from Astra-x86.zip first.'
fi

emu=$(find_qemu)
if [[ -z $emu ]]; then
    packages+=(qemu-system-x86)
    if ((gui)); then packages+=(qemu-system-gui); fi
fi
if ((${#packages[@]})); then
    command -v apt-get >/dev/null || fail "Install Linux packages ${packages[*]} or use Ubuntu or Debian in WSL."
    prefix=()
    if ((EUID != 0)); then
        command -v sudo >/dev/null || fail "Ask your Linux administrator to install ${packages[*]}."
        prefix=(sudo)
    fi
    echo "Installing ${packages[*]} in Linux. Enter your Linux password if prompted."
    "${prefix[@]}" apt-get update
    "${prefix[@]}" apt-get install -y --no-install-recommends "${packages[@]}"
    emu=$(find_qemu)
fi
[[ -n $emu ]] || fail 'Linux QEMU was not found after installation.'
if [[ ! -f $disk ]]; then
    unzip -n "$archive" "$disk"
fi
[[ -f $disk && -w $disk && $(stat -c %s "$disk") == 8388608 ]] || fail 'A writable 8 MiB astra.img is required.'

# TCG works without /dev/kvm or nested hardware virtualisation.
vm=("$emu" -machine pc -accel tcg -cpu pentium3 -m 16 -vga std -nic none
    -drive file=astra.img,format=raw,if=ide,index=0 -boot c -monitor none)
if ((gui)); then
    displays=$("$emu" -display help 2>&1 || true)
    for backend in gtk sdl; do
        if grep -qx "$backend" <<<"$displays"; then
            echo "Starting Astra with QEMU ($backend). Type poweroff inside Astra to quit."
            if "${vm[@]}" -display "$backend" -serial none; then exit 0; fi
            echo 'The graphical launch failed. Trying the terminal instead.' >&2
            break
        fi
    done
fi
echo 'Starting Astra in the terminal. Use Ctrl+T to switch workspaces and poweroff to quit.'
exec "${vm[@]}" -display none -chardev stdio,id=term,signal=off -serial chardev:term
