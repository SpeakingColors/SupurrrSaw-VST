#!/bin/bash
# The standalone app as a Flatpak:  bash packaging/flatpak/build.sh PAYLOAD_FOLDER OUT.flatpak   (PAYLOAD: SupurrSaw, SupurrSaw_Manual.pdf, LICENSE)
set -ex
in=$(realpath "$1"); out=$(realpath -m "$2"); cd "$(dirname "$0")/../.."
id=org.studio87.SupurrSaw; hub=https://dl.flathub.org/repo/flathub.flatpakrepo; v=$(sed -n "s/^runtime-version: '\(.*\)'/\1/p" release/linux/$id.yml)
again() { for n in 1 2 3; do timeout "$1" "${@:2}" && return 0; echo "try $n failed or stalled: ${*:2:3}"; done; return 1; }      # downloads sometimes stall
again 60 flatpak remote-add --user --if-not-exists flathub $hub
again 600 flatpak install --user -y --noninteractive flathub org.gnome.Platform//$v org.gnome.Sdk//$v
w=$(mktemp -d); mkdir "$w/payload"
cp "$in/SupurrSaw" "$in/SupurrSaw_Manual.pdf" "$in/LICENSE" release/linux/$id.desktop release/linux/$id.png "$w/payload/"; cp release/linux/$id.yml "$w/"
cd "$w"; flatpak-builder --user --force-clean --repo=repo build $id.yml
# --runtime-repo: the file says where its shared package comes from, so a computer without Flathub can fetch it
mkdir -p "$(dirname "$out")"; flatpak build-bundle --runtime-repo=$hub repo "$out" $id
cd /; rm -rf "$w"; ls -la "$out"
