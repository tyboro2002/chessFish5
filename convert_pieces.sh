#!/bin/bash

cd assets/pieces

for piece in pawn rook knight bishop queen king; do
    for color in w b; do
        svg="${piece}-${color}.svg"
        png="${piece}-${color}.png"
        inkscape "$svg" --export-type=png --export-filename="$png" --export-width=120 --export-height=120
    done
done