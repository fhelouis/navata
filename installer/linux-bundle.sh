#!/bin/zsh
# FCP NAVATA - archivio per Linux (11/12/2026), come PRECISION/installer/linux-bundle.sh: una cartella con l'app di misura
# (AppImage), il plugin VST3, install.sh, README e LEGGIMI e l'installer di FCP Factory (regola dell'ecosistema FCP).
#   prima: tools/cross-build.sh linux, python3 -I installer/readme-xplat.py, AppImage dell'app (app/scripts/eb.js --linux AppImage)
#   uso:   zsh installer/linux-bundle.sh   ->  app/dist/FCP-NAVATA-<versione>-Linux-x64.tar.gz
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
set -e
cd "${0:A:h}/.."
V=$(sed -n 's/.*"version": "\([^"]*\)".*/\1/p' app/package.json | head -1)
N=FCP-NAVATA-$V-Linux-x64
FA=../VIXER/FCP-FACTORY-app/dist/FCP-Factory-linux-x86_64.AppImage
for f in "app/dist/$N.AppImage" "build/linux-x64/FCP NAVATA.vst3" "$FA" \
         "installer/linux/README - License and privacy.txt" "installer/linux/LEGGIMI - Licenza e privacy.txt"; do
  [[ -e $f ]] || { echo "manca $f"; exit 1; }
done
T=$(mktemp -d "${TMPDIR:-/tmp}/nlb.XXXX")
mkdir "$T/$N"
cp "app/dist/$N.AppImage" "$T/$N/"
cp -R "build/linux-x64/FCP NAVATA.vst3" "$T/$N/"
cp installer/linux/install.sh installer/linux/*.txt LICENSE.txt "$T/$N/"
cp "$FA" "$T/$N/"
chmod 755 "$T/$N/"*.AppImage "$T/$N/install.sh"
rm -f "app/dist/$N.tar.gz"
COPYFILE_DISABLE=1 tar --uid 0 --gid 0 --uname root --gname root -czf "app/dist/$N.tar.gz" -C "$T" "$N"
rm -rf "$T"
echo "OK app/dist/$N.tar.gz ($(du -h "app/dist/$N.tar.gz" | cut -f1))"
tar -tzvf "app/dist/$N.tar.gz" | awk '{print "   ",$1,$NF}' | grep -v '/ui/' | head -30
