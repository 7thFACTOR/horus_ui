#!/bin/bash

sh ./generate_examples.sh "$@" || exit 1

cd ./build
make -j$(nproc)
cd ..
