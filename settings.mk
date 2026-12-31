# What sdk/component.mk has to know about slopbox.

# The version of the next release, only here: slopbox does not print one.
RELEASE_VERSION  := 0.1.4
RELEASE_PROGRAMS := slopbox
RELEASE_SOURCES  := LICENSE $(wildcard slopbox/*.[ch])
UBSAN_PROGRAMS   := slopbox-ubsan

$(eval $(call BOOT_TEST,slopbox,tests/slopbox/boot.sl,slopbox))

# The same with a real FAT filesystem on a disk. A kernel that has these drivers built in needs no modules.
FAT_KMODS := $(BUILD)/kmods-fat
QEMU_SUITES += boot-test-slopbox-fat
.PHONY: boot-test-slopbox-fat
boot-test-slopbox-fat: $(SLOPBOX_AUDIT) tests/slopbox/fat.sl scripts/tests/slopbox-fat-image.py
	@$(PYTHON) $(SDK)/kernel-module.py "$(KERNEL)" $(FAT_KMODS) virtio_pci virtio_blk vfat
	@rm -rf $(BUILD)/boot/slopbox-fat
	@mkdir -p $(BUILD)/boot/slopbox-fat/bin
	@cp -R $(FAT_KMODS) $(BUILD)/boot/slopbox-fat/modules
	@cp tests/slopbox/fat.sl $(BUILD)/boot/slopbox-fat/test
	@cp $(SLOPBOX) $(BUILD)/boot/slopbox-fat/bin
	@$(PYTHON) scripts/tests/slopbox-fat-image.py $(BUILD)/boot/slopbox-fat.img
	@chmod -R 755 $(BUILD)/boot/slopbox-fat
	@$(PYTHON) $(SDK)/mkcpio.py $(BUILD)/boot/slopbox-fat $(BUILD)/boot/slopbox-fat.cpio
	@cat $(SDK)/image/base.cpio $(BUILD)/boot/slopbox-fat.cpio >$(BUILD)/boot/slopbox-fat.initramfs
	@BUILD="$(BUILD)" KERNEL="$(KERNEL)" PYTHON="$(PYTHON)" TIMEOUT="$(TIMEOUT)" \
	    INITRAMFS="$(BUILD)/boot/slopbox-fat.initramfs" LABEL="boot-test-slopbox-fat" \
	    QEMU_NET="-nic none -drive file=$(BUILD)/boot/slopbox-fat.img,format=raw,if=virtio" \
	    BANNER="[result] boot-test: PASS" BANNER_WHOLE=1 $(SDK)/run-qemu.sh test
