#!/bin/sh
# Syncs a package from port/ into the container's pmaports, refreshes checksums and builds it.
# Usage: tools/pmb/build.sh linux-asus-zenfone3max
pkg="$1"
docker exec homemini-pmb bash -c '
pkg="$1"
P=~/.local/var/pmbootstrap/cache_git/pmaports/device/downstream
mkdir -p $P/$pkg && cp /work/port/$pkg/* $P/$pkg/ || exit 1
pmbootstrap -q checksum $pkg >/dev/null 2>&1
cp $P/$pkg/APKBUILD /work/port/$pkg/APKBUILD
L0=$(wc -l < ~/.local/var/pmbootstrap/log.txt)
pmbootstrap build --force $pkg > /work/tools/pmb/$pkg-build.log 2>&1
rc=$?
echo "exit=$rc" >> /work/tools/pmb/$pkg-build.log
tail -n +$L0 ~/.local/var/pmbootstrap/log.txt | grep -E "error:|undefined reference|No rule to make|not found$|multiple definition" | sort -u | head -25 | cut -c1-300
tail -3 /work/tools/pmb/$pkg-build.log
exit $rc
' _ "$pkg"
