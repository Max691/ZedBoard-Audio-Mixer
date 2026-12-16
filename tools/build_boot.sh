#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
boot="$root/external"
repo=${1:?Usage: tools/build_boot.sh PATH_TO_DEVICE_TREE_XLNX}
repo=$(cd "$repo" && pwd)
DT_COMMIT=252758eb1f09bd2f85572f6447060636b79367ad
if [[ -d "$repo/.git" ]]; then
    revision=$(git -C "$repo" rev-parse HEAD)
else
    revision=$(cat "$repo/.source-commit")
fi
[[ "$revision" == "$DT_COMMIT" ]] || { echo "Unexpected device-tree commit $revision" >&2; exit 1; }

export_dir="$root/build/mixer/export"
out="$root/build/mixer/boot"
dest="$root/build/sd-image"
mkdir -p "$out" "$dest"
cat > "$out/generate_dt.tcl" <<'TCL'
lassign $argv xsa repo output
hsi open_hw_design $xsa
hsi set_repo_path $repo
hsi create_sw_design device-tree -os device_tree -proc ps7_cortexa9_0
hsi generate_target -dir $output
hsi close_hw_design [hsi current_hw_design]
TCL
xsct "$out/generate_dt.tcl" "$export_dir/mixer.xsa" "$repo" "$out"
gcc -E -nostdinc -undef -D__DTS__ -x assembler-with-cpp -I "$out" -o "$out/combined.dts" "$out/system-top.dts"
dtc -I dts -O dtb -o "$dest/devicetree.dtb" "$out/combined.dts"
env -u PYTHONHOME -u PYTHONPATH python3 "$root/tools/finalize_dt.py" \
    "$export_dir/mixer.xsa" "$dest/devicetree.dtb"

cat > "$out/system.bif" <<BIF
the_ROM_image:
{
    [bootloader] "$boot/FSBL.elf"
    "$export_dir/mixer.bit"
    "$boot/u-boot.elf"
}
BIF
bootgen -image "$out/system.bif" -arch zynq -o "$dest/BOOT.bin" -w on
bootgen -arch zynq -read "$dest/BOOT.bin" > "$out/boot-partitions.txt"
echo "Created $dest/devicetree.dtb and $dest/BOOT.bin"
