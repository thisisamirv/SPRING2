#!/usr/bin/env bash
set -euo pipefail

destination=${1:?Usage: install-cmake.sh DESTINATION}
version=4.2.0
case "$(uname -s)-$(uname -m)" in
Linux-x86_64)
	platform=linux-x86_64
	checksum=bbcebd4c433eab3af03a8c80bb5d84e8dfc3ff8a4ab9d01547b21240c23f7c2c
	;;
Linux-aarch64)
	platform=linux-aarch64
	checksum=86f52e9769cd7745e5227931e689e122dc1afc5648cc9b04db601b165f3ac993
	;;
Darwin-arm64 | Darwin-x86_64)
	platform=macos-universal
	checksum=b8b040a06343b2b6bc090b03a9c2bb4e98037518846989fb7c40ebbf30655c5d
	;;
*)
	echo "Unsupported CMake host: $(uname -s)-$(uname -m)" >&2
	exit 1
	;;
esac

name="cmake-${version}-${platform}"
mkdir -p "$destination"
archive="$destination/$name.tar.gz"
curl --fail --location --silent --show-error --retry 3 \
	"https://github.com/Kitware/CMake/releases/download/v${version}/${name}.tar.gz" \
	-o "$archive"
if [[ $platform == macos-* ]]; then
	printf '%s  %s\n' "$checksum" "$archive" | shasum -a 256 --check >&2
else
	printf '%s  %s\n' "$checksum" "$archive" | sha256sum --check >&2
fi
tar -xzf "$archive" -C "$destination"
if [[ $platform == macos-* ]]; then
	printf '%s\n' "$destination/$name/CMake.app/Contents/bin"
else
	printf '%s\n' "$destination/$name/bin"
fi
