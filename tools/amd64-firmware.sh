#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=build/amd64/firmware
base=https://gitlab.com/kernel-firmware/linux-firmware/-/raw/20250109
mkdir -p "$out"
while read -r sum name file; do
    test -f "$out/$name" || curl -fsSL --retry 2 "$base/$file" -o "$out/$name"
    echo "$sum  $out/$name" | sha256sum -c -
done <<LIST
0e893c1ed74c3186047508e93442b2d71a07dd5fac00d9dbdb68f34407d7be14 iwm-3160-17 iwlwifi-3160-17.ucode
3afae7bf4bb5fbb83a895ec7ad097b9fd20b7d8794f405c2823cbea5284e65c3 iwm-3168-29 iwlwifi-3168-29.ucode
5d81a6003df0228a497ad27f916ba2c979614b4c439b0f45a5f2873dc0607fe8 iwm-7260-17 iwlwifi-7260-17.ucode
91f699308f102a9ed90217d813bfdb355464ece958a4f8ac96bba5e9d77fe870 iwm-7265-17 iwlwifi-7265-17.ucode
f6776a50107cba4f68362b5cf8455f5a0db6a4e8d1e34f4ede6f26803458e25e iwm-7265D-29 iwlwifi-7265D-29.ucode
a830767818a47b5c51ae3a763fa7a65b03703ce38d3ef5918d8cd7ba82859c64 iwm-8000C-36 iwlwifi-8000C-36.ucode
d7d84c9b6a3b1976acb97a2bec7102e24a6b5d794110c0dcbd107ab5d9877e5f iwm-8265-36 iwlwifi-8265-36.ucode
9a0c5d938646942f9798e6212579c25771e4bb44301cd409b82abe361ca2c3e0 iwm-9000-46 iwlwifi-9000-pu-b0-jf-b0-46.ucode
05f4c12514fddfd56fea660b3d2eb6b6e6f4a87a324d5d40464050312ddca911 iwm-9260-46 iwlwifi-9260-th-b0-jf-b0-46.ucode
16d5040c7cf851fc693b7542e20870935b99802533ea1bfd231c377a2305e5c5 LICENCE.iwlwifi LICENCE.iwlwifi_firmware
LIST
touch "$out/stamp"
