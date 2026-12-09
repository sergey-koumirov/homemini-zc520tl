#!/bin/sh
# (Re)creates the pmbootstrap build container. Work data lives in Docker volumes and survives.
# /dev is shared with Docker's Linux VM so that loop-device partitions appear inside the container.
here="$(cd "$(dirname "$0")" && pwd)"
project="$(cd "$here/../.." && pwd)"
docker build -q -t homemini-pmb "$here" >/dev/null || exit 1
docker rm -f homemini-pmb >/dev/null 2>&1
docker run -d --name homemini-pmb --privileged \
	-v /dev:/dev \
	-v homemini-pmb-work:/home/pmos/.local/var/pmbootstrap \
	-v homemini-pmb-config:/home/pmos/.config \
	-v "$project":/work \
	homemini-pmb >/dev/null || exit 1
docker exec -u root homemini-pmb chown pmos:pmos /home/pmos/.config
echo "container homemini-pmb is running"
