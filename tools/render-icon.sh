#!/usr/bin/env bash
# Render the HOME icon and the 56px framebuffer mark from the same artwork.
set -euo pipefail
cd "$(dirname "$0")/.."
rsvg-convert -b '#142938' -w 256 -h 256 icon.svg | magick png:- -strip -interlace none -sampling-factor 4:4:4 -quality 96 icon.jpg
rsvg-convert -w 56 -h 56 icon.svg | magick png:- -depth 8 rgba:romfs/mark.rgba
