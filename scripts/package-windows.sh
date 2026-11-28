#!/usr/bin/env bash
# Puts PSRemoteControl.exe and every DLL it needs from the MSYS2 prefix into one folder.
# usage: package-windows.sh <exe> <out-dir> <msys-prefix>
set -euo pipefail
exe="$1"; out="$2"; prefix="$3"
mkdir -p "$out"
cp "$exe" "$out/"

declare -A seen
queue=("$exe")

# DLLs loaded at runtime with LoadLibrary, so they are not in any import table.
# MSYS2's SDL2 is sdl2-compat, which loads SDL3.dll when the app starts.
for dll in SDL3.dll; do
	if [[ -f "$prefix/bin/$dll" ]]; then
		seen[${dll,,}]=1
		cp "$prefix/bin/$dll" "$out/"
		queue+=("$prefix/bin/$dll")
	fi
done
while [[ ${#queue[@]} -gt 0 ]]; do
	f="${queue[0]}"; queue=("${queue[@]:1}")
	while read -r dll; do
		key="${dll,,}"
		[[ -n "${seen[$key]:-}" ]] && continue
		seen[$key]=1
		src="$prefix/bin/$dll"
		if [[ -f "$src" ]]; then
			cp "$src" "$out/"
			queue+=("$src")
		fi # not in the prefix: a Windows system DLL
	done < <(objdump -p "$f" | sed -n 's/^\s*DLL Name: //p' | tr -d '\r')
done
echo "packaged $(ls "$out" | wc -l) files into $out"
