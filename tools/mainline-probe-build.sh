#!/bin/sh
# Compiles the probe device tree and assembles a mainline boot image.
# Usage: mainline-probe-build.sh OUT-NAME [command-line words, see mkboot.py]
cd "$(dirname "$0")/.." || exit 1
K=src/linux-mt6735; M=backup/mainline; out="$1"; shift
clang -E -nostdinc -undef -D__DTS__ -x assembler-with-cpp -I $K/include -I $K/arch/arm64/boot/dts/mediatek \
	-I $K/arch/arm64/boot/dts port/mainline-probe/mt6737t-asus-zenfone3max.dts -o $M/zenfone3max.pp.dts || exit 1
docker exec homemini-pmb sh -c 'cd /work/backup/mainline && dtc -q -I dts -O dtb -o zenfone3max.dtb zenfone3max.pp.dts' || exit 1
if [ -n "$KERNEL" ]; then
	# the project's own kernel has no serial port in early boot: the initramfs goes in as it is
	cp $M/initramfs-3.18.gz $M/initramfs-probe.gz
else
	# the kernel unpacks concatenated archives in order, so a second small one overrides the hook
	rm -rf $M/overlay && mkdir -p $M/overlay/hooks && cp port/mainline-probe/00-device-asus-zenfone3max.sh $M/overlay/hooks/ && chmod 755 $M/overlay/hooks/*.sh
	( cd $M/overlay && find hooks | cpio -o -H newc -R 0:0 2>/dev/null | gzip -9 ) > $M/overlay.cpio.gz
	cat $M/initramfs-3.18.gz $M/overlay.cpio.gz > $M/initramfs-probe.gz
fi
# KERNEL=path picks another kernel than the ready-built Nura package, e.g. backup/mainline/vmlinuz-own
# the project's own kernel is loaded at a 2 MB boundary, as kernel 7.0 asks; the header's own
# address (the 3.18 image's) is not one
python3 tools/mkboot.py $M/boot-partition-3.18.img "${KERNEL:-$M/apk/boot/vmlinuz}" $M/zenfone3max.dtb $M/initramfs-probe.gz "$M/$out" "$@" ${KERNEL:+kaddr=0x40200000}
