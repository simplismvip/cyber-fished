#!/bin/zsh
# 重新编译后，把当前固件拷进网页目录。旧版本固件不用动。
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
out="$root/web/flash/firmware/current"
mkdir -p "$out"
cp "$root/build/bootloader/bootloader.bin" "$out/bootloader.bin"
cp "$root/build/partition_table/partition-table.bin" "$out/partition-table.bin"
cp "$root/build/fished.bin" "$out/fished.bin"
cp "$root/build/ota_data_initial.bin" "$out/ota_data_initial.bin"
echo "已更新 $out"
