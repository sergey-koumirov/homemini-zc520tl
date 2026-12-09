#!/bin/sh
# Regenerates config-asus-zenfone3max.aarch64 from the kernel source.
# The source's E281L_defconfig is a generic reference-board stub, so the device
# options come from the sister project D281L and only the SoC-level choices from E281L.
# Usage: ./make-config.sh /path/to/kernel-source
set -e
src="$1/arch/arm64/configs/D281L_defconfig"
out="$(dirname "$0")/config-asus-zenfone3max.aarch64"

sed \
	-e 's|^CONFIG_CROSS_COMPILE=.*|CONFIG_CROSS_COMPILE=""|' \
	-e 's|^CONFIG_ARCH_MT6735M=y|CONFIG_ARCH_MT6735=y|' \
	-e 's|^CONFIG_BUILD_ARM64_APPENDED_DTB_IMAGE_NAMES=.*|CONFIG_BUILD_ARM64_APPENDED_DTB_IMAGE_NAMES="E281L"|' \
	-e 's|^CONFIG_ARCH_MTK_PROJECT=.*|CONFIG_ARCH_MTK_PROJECT="E281L"|' \
	-e '/^CONFIG_MTK_CLKMGR=y/d' \
	-e 's|^CONFIG_MTK_EMI_D2P=y|CONFIG_MTK_EMI_D1P=y|' \
	-e 's|^CONFIG_WIND_DEF_PRO_D281L=y|CONFIG_WIND_DEF_PRO_E281L=y|' \
	-e '/^# CONFIG_VT is not set/d' \
	-e '/^CONFIG_WIND_ASUS_BATTERY_LIFE_SUPPORT=y/d' \
	"$src" > "$out"

cat >> "$out" <<'EOF'

# --- Nura / postmarketOS requirements ---
CONFIG_DEVTMPFS=y
CONFIG_DEVTMPFS_MOUNT=y
CONFIG_VT=y
CONFIG_VT_CONSOLE=y
CONFIG_FRAMEBUFFER_CONSOLE=y
CONFIG_SYSVIPC=y
CONFIG_USER_NS=y
CONFIG_FHANDLE=y
CONFIG_TMPFS_POSIX_ACL=y
# CONFIG_ANDROID_PARANOID_NETWORK is not set
CONFIG_BINFMT_ELF=y
CONFIG_BINFMT_SCRIPT=y
CONFIG_COREDUMP=y
CONFIG_CRYPTO_AES=y
CONFIG_CRYPTO_CBC=y
CONFIG_CRYPTO_XTS=y
CONFIG_DEVPTS_MULTIPLE_INSTANCES=y
# the stock config unpacks gzip initramfs only; lzma keeps kernel + initramfs inside the 16 MB boot partition
CONFIG_RD_LZMA=y
EOF
echo "wrote $out ($(wc -l < "$out") lines)"
