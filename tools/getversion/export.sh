#!/bin/sh

VXT_VERSION=$(awk -F'=' '/^display_version/ {gsub(/[" ]/, "", $2); print $2}' virtualxt_libretro.info)
if [ -z "$VXT_VERSION" ]; then
	VXT_VERSION=0.0.1
fi

export VXT_VERSION
echo $VXT_VERSION
