#!/bin/bash
# package/build.sh [linux|windows] [VERSION]: the package for PCs, with docker. How: pc/build.sh of
# https://github.com/Polarrrris/PortMaster-Ports. PORTS: a checkout of it, fetched when not given
set -e
cd "$(dirname "$0")/.."
system=${1:-linux}
if [ -z "$PORTS" ]; then
	PORTS=build-$system/PortMaster-Ports
	[ -d $PORTS ] || git clone -q --depth 1 https://github.com/Polarrrris/PortMaster-Ports $PORTS
fi
exec "$PORTS/pc/build.sh" "$system" "$PWD" "$2"
