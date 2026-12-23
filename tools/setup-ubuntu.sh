#!/bin/bash
# Installiert alles, was zum Bauen und Testen von Notizblatt unter Ubuntu/Kubuntu nötig ist.
# Aufruf: sudo bash tools/setup-ubuntu.sh
set -e
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends \
  g++ cmake ninja-build ccache pkg-config dpkg-dev file \
  qt6-base-dev qt6-base-private-dev qt6-svg-dev qt6-wayland libqt6svg6 qt6-svg-plugins \
  libmupdf-dev mupdf-tools \
  libfreetype-dev libharfbuzz-dev libjpeg-dev libopenjp2-7-dev libjbig2dec0-dev \
  libmujs-dev libgumbo-dev zlib1g-dev libbrotli-dev \
  rclone \
  qpdf poppler-utils xvfb xdotool weston \
  fonts-dejavu-core fonts-noto-core fonts-inter
echo "FERTIG"
