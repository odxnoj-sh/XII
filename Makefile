.SUFFIXES:
MAKEFLAGS += -r
CC=gcc
AS=as
LD=ld
CFLAGS=-ffile-prefix-map=$(CURDIR)=. -m32 -march=i686 -Os -g -ffreestanding -fno-pie -fno-stack-protector -fno-builtin -fno-asynchronous-unwind-tables -ffunction-sections -fdata-sections -Wall -Wextra -MMD -MP -I.
AUDIO ?= pa
QEMU64=qemu-system-x86_64 -accel kvm -accel tcg -cpu max -m 512M -boot order=cd -cdrom dist/xii-amd64-dev.iso -serial stdio -nic user,model=e1000 -audiodev $(AUDIO),id=a -device intel-hda -device hda-output,audiodev=a
QEMU=qemu-system-i386 -m 16M -boot d -cdrom dist/xii.iso -serial stdio -nic none
LW_SRC=$(wildcard vendor/lwip/src/core/*.c vendor/lwip/src/core/ipv4/*.c vendor/lwip/src/netif/*.c)
LW_OBJ=$(patsubst vendor/lwip/src/%.c,build/lw/%.o,$(LW_SRC))
NETFLAGS=-Iport -Ivendor/lwip/src/include
KOBJ=$(LW_OBJ) build/text.o build/partition.o build/trace.o build/netlib.o build/net.o build/socket.o build/rtl8139.o build/e1000.o build/hda.o build/pci.o build/cpubrand.o build/fpu.o build/display.o build/start.o build/main.o build/hw.o build/input.o build/rtc.o build/memory.o build/proc.o build/info.o build/fs.o build/vectors.o build/root.o build/font.o build/consolefont.o build/unicodefont.o build/gallant.o build/ata.o build/storage.o build/minixfs.o build/format.o build/install.o build/installmbr.o build/installboot.o
all: amd64 iso dist/xii.img
iso: dist/xii.iso diskboot
PANIC_TEST ?= 0
.PHONY: FORCE
build/panic-config: FORCE | build
	@printf '%s\n' '$(PANIC_TEST)' > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@
build/fs.o build/amd64/info.o: build/panic-config
ifeq ($(PANIC_TEST),1)
build/fs.o: CFLAGS += -DXII_PANIC_TEST
build/amd64/info.o: AMD64_FLAGS += -DXII_PANIC_TEST
endif
build/net.o build/socket.o: CFLAGS += $(NETFLAGS)
build/lw/%.o: vendor/lwip/src/%.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(NETFLAGS) -c $< -o $@
-include $(LW_OBJ:.o=.d)
build dist:
	mkdir -p $@
build/%.o: kernel/%.c | build
	$(CC) $(CFLAGS) -c $< -o $@
build/%.o: kernel/%.S | build
	$(CC) -m32 -c $< -o $@
dist/kernel.debug.elf: $(KOBJ) kernel/link.ld | dist
	$(LD) -m elf_i386 --gc-sections -T kernel/link.ld -o $@ $(KOBJ)
dist/kernel.elf: dist/kernel.debug.elf
	objcopy --strip-all $< $@
build/kernel.bin: dist/kernel.elf | build
	objcopy -O binary $< $@
build/boot.bin: kernel/boot.S build/kernel.bin
	n=$$(wc -c < build/kernel.bin); end=$$(nm dist/kernel.debug.elf | awk '$$3=="bend" {print "0x"$$1}'); test -n "$$end" && $(CC) -m32 -x assembler-with-cpp -DKBLOCKS=$$(((n+2047)/2048)) -DKEND=$$end -c $< -o build/boot.o
	$(LD) -m elf_i386 -Ttext 0x7c00 --oformat binary build/boot.o -o $@
dist/xii.iso: build/boot.bin build/kernel.bin tools/iso.py
	python3 tools/iso.py build/boot.bin build/kernel.bin $@.new
	mv $@.new $@
local/home.img: dist/xii.img
	mkdir -p local
	test -f $@ || cp $< $@
local/xii64.img:
	mkdir -p local
	truncate -s 1G $@
run: amd64 local/xii64.img
	$(QEMU64) -drive file=local/xii64.img,format=raw,if=ide
run-i686: iso local/home.img
	$(QEMU) -drive file=local/home.img,format=raw,if=ide,index=0
debug: iso
	$(QEMU) -S -gdb tcp:127.0.0.1:1234
clean:
	rm -rf build dist
-include $(wildcard build/*.d)
.PHONY: all iso run run-i686 debug clean test size hosttest
hosttest:
	python3 tests/mouseqtest.py
	python3 tests/wmfasttest.py
	python3 tests/vttest.py
	python3 tests/apextest.py
	python3 tests/webtest.py
	python3 tests/img2ppmtest.py
	python3 tests/journaltest.py
	python3 tests/minixfstest.py
	python3 tests/mxkernelvfstest.py
	python3 tests/kernelstabilitytest.py
	python3 tests/stabilitytest.py
	python3 tests/kccfulltest.py
	python3 tests/mxlibctest.py
	python3 tests/mxstdiotest.py
	python3 tests/capacitytest.py
	python3 tests/mxabi29test.py
	python3 tests/mxapitest.py
	python3 tests/mxapi2test.py
	python3 tests/mxapi3test.py
	python3 tests/mxapi4test.py
	python3 tests/mxfoundationtest.py
	python3 tests/mxinit73test.py
	python3 tests/mxnonnettest.py
	python3 tests/mxpolltest.py
	python3 tests/mxprovenancetest.py
build/vectors.o: tools/vectors.py | build
	python3 $< > build/vectors.s
	$(AS) --32 build/vectors.s -o $@
build/root.o: build/root
	$(LD) -m elf_i386 -r -b binary $< -o $@
build/installmbr.o: build/mbr.bin | build
	$(LD) -m elf_i386 -r -b binary $< -o $@
build/installboot.bin: kernel/boot.S | build
	$(CC) -m32 -x assembler-with-cpp -DDISK_BOOT -DKBLOCKS=1 -DKEND=0x100000 -c $< -o build/installboot.stage.o
	$(LD) -m elf_i386 -Ttext 0x8000 --oformat binary build/installboot.stage.o -o $@
build/installboot.o: build/installboot.bin | build
	$(LD) -m elf_i386 -r -b binary $< -o $@
PROGRAMS=panic kcc wm apex web play record img2ppm help whoami id clear tty man more date time shutdown reboot yes strings ed sync check init setup-xii su login passwd may sh ls cat echo pwd mkdir rmdir rm cp mv ln uname ps kill sleep uptime env true false test grep wc head tail sort uniq cut tr tee find stat du df od cmp touch chmod mem free trace fetch basename dirname printf
SBASE_DEFAULT ?= 1
SBASE_COMMANDS = cat cmp head uniq echo true false basename dirname sleep pwd printenv unlink link rmdir yes tty env tee comm grep wc split sponge seq
ifeq ($(SBASE_DEFAULT),1)
PROGRAMS := $(filter-out $(SBASE_COMMANDS),$(PROGRAMS))
SBASE_BINS = $(addprefix build/sbase/,$(SBASE_COMMANDS))
endif

BINS=$(addprefix build/bin/,$(PROGRAMS))
build/root: $(BINS) tools/root.py Makefile $(shell find root -type f -o -type d)
	rm -f build/bin/welcome
	python3 tools/root.py $@ $(BINS) $(NETBINS) $(EXTRABINS) $(SBASE_BINS)
build/bin:
	mkdir -p $@
build/u-%.o: user/%.c user/u.h abi.h $(wildcard user/*.h) | build
	$(CC) $(CFLAGS) -c $< -o $@
build/crt.o: user/crt.S | build
	$(AS) --32 $< -o $@
build/tool-%.o: user/tools.c user/u.h abi.h $(wildcard user/*.h) | build
	$(CC) $(CFLAGS) -DPROGRAM=u_$* -c $< -o $@
build/u-kcc.o: ports/kcc-version.h
build/bin/kcc build/bin/ed build/bin/apex build/bin/web build/bin/play build/bin/record build/bin/img2ppm build/bin/check build/bin/init build/bin/setup-xii build/bin/sh: build/bin/%: build/u-%.o build/u-rt.o build/crt.o user/link.ld | build/bin
	$(LD) -m elf_i386 -z max-page-size=16 --gc-sections -s -T user/link.ld $(filter %.o,$^) -o $@
$(filter-out build/bin/kcc build/bin/wm build/bin/ed build/bin/apex build/bin/web build/bin/play build/bin/record build/bin/img2ppm build/bin/check build/bin/init build/bin/setup-xii build/bin/sh,$(BINS)): build/bin/%: build/tool-%.o build/u-rt.o build/crt.o user/link.ld | build/bin
	$(LD) -m elf_i386 -z max-page-size=16 --gc-sections -s -T user/link.ld $(filter %.o,$^) -o $@
build/font: font/bunix.hex Makefile | build
	python3 -c "from pathlib import Path; Path('build/font').write_bytes(bytes.fromhex(Path('$<').read_text()))"
build/glyph.o: build/font
	$(LD) -m elf_i386 -r -b binary build/font -o $@
CONSOLE_HEX = $(if $(wildcard local/nt-console.hex),local/nt-console.hex,font/sony-fixed.hex)
build/xii-font.stamp: font/sony-fixed-bold-16.bdf font/sony-fixed-unicode.txt font/gallant-12x22.hex tools/genxiifont.py | build
	python3 tools/genxiifont.py
	touch $@
build/consolefont: $(CONSOLE_HEX) build/xii-font.stamp Makefile | build
	python3 -c "from pathlib import Path; Path('build/consolefont').write_bytes(bytes.fromhex(Path('$<').read_text()))"
build/consolefont.o: build/consolefont
	$(LD) -m elf_i386 -r -b binary build/consolefont -o $@
build/unicodefont: font/unicode.hex build/xii-font.stamp Makefile | build
	python3 -c "from pathlib import Path; Path('build/unicodefont').write_bytes(bytes.fromhex(Path('$<').read_text()))"
build/unicodefont.o: build/unicodefont
	$(LD) -m elf_i386 -r -b binary build/unicodefont -o $@
build/gallant: font/gallant.hex build/xii-font.stamp Makefile | build
	python3 -c "from pathlib import Path; Path('build/gallant').write_bytes(bytes.fromhex(Path('$<').read_text()))"
build/gallant.o: build/gallant
	$(LD) -m elf_i386 -r -b binary build/gallant -o $@
dist/xii.img: | dist
	python3 tools/image.py $@
size: all
	python3 tools/size.py
test: all amd64-test
	python3 tests/test.py
SOURCEFILES=$(wildcard kernel/amd64/* kernel/* user/amd64/* user/* tools/*.py tools/*.sh tests/*.py tests/README.md font/* screenshots/*.png) $(shell find root -type f) Makefile abi.h calls.h netabi.h .gitignore LICENSE README.md ROADMAP.md KERNEL-CAPACITY $(shell find libc -type f)
SOURCEFILES += $(shell find libc ports vendor port user/amd64/include -type f)

all: dist/xii-source.tar.gz
dist/xii-source.tar.gz: $(SOURCEFILES) | dist
	python3 tools/package.py
package: test
	cd dist && sha256sum xii.iso xii-source.tar.gz xii.img kernel.elf kernel.debug.elf test-results.json > SHA256SUMS
.PHONY: package

SBASE_SMOKE ?= 0
SBASE_SMOKE_COMMANDS = $(shell python3 -c 'import sys; sys.path.insert(0,"tools"); from mxports import SBASE_ALL,SBASE_DEFAULT; print(" ".join(n for n in SBASE_ALL if n not in SBASE_DEFAULT or n == "cmp"))')
NETCMDS=ifconfig route netstat ping dhclient host nc httpget
NETBINS=$(addprefix build/bin/,$(NETCMDS))
build/root: $(NETBINS)
build/netcmd-%.o: user/network.c user/u.h abi.h netabi.h | build
	$(CC) $(CFLAGS) -DPROGRAM=u_$* -c $< -o $@
$(NETBINS): build/bin/%: build/netcmd-%.o build/u-rt.o build/crt.o user/link.ld | build/bin
	$(LD) -m elf_i386 -z max-page-size=16 --gc-sections -s -T user/link.ld $(filter %.o,$^) -o $@

EXTRABINS=$(addprefix build/bin/,seq rev nl expand unexpand fold tac cksum which)
ifeq ($(SBASE_DEFAULT),1)
EXTRABINS := $(filter-out $(addprefix build/bin/,$(SBASE_COMMANDS)),$(EXTRABINS))
endif
build/root: $(EXTRABINS)
build/extra-%.o: user/extra.c user/u.h abi.h | build
	$(CC) $(CFLAGS) -DPROGRAM=u_$* -c $< -o $@
$(EXTRABINS): build/bin/%: build/extra-%.o build/u-rt.o build/crt.o user/link.ld | build/bin
	$(LD) -m elf_i386 -z max-page-size=16 --gc-sections -s -T user/link.ld $(filter %.o,$^) -o $@

build/bin/wm: build/u-wm.o build/u-rt.o build/crt.o build/glyph.o build/consolefont.o build/unicodefont.o build/gallant.o user/link.ld | build/bin
	$(LD) -m elf_i386 -z max-page-size=16 --gc-sections -s -T user/link.ld $(filter %.o,$^) -o $@

build/root: kernel/fs.c kernel/k.h

ifeq ($(SBASE_DEFAULT),1)
$(SBASE_BINS) &: user/kcc.c abi.h $(shell find libc ports/sbase -type f) tools/mxports.py tools/mxlibc.py tests/mxlibctest.py tests/mxbase_r2test.py tests/mxbase_moretest.py tests/mxbase_finish_test.py tests/kccemu.py tests/editorcompilertest.py Makefile
	python3 tools/mxports.py --only sbase --output-dir build/sbase
build/root: $(SBASE_BINS)
endif

.PHONY: mxbase-force
build/mxbase-config: mxbase-force | build
	@printf '%s\n' '$(SBASE_DEFAULT)' > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@
build/root: build/mxbase-config

ifeq ($(SBASE_SMOKE),1)
SBASE_SMOKE_BINS = $(addprefix build/sbase-smoke/sbase-,$(SBASE_SMOKE_COMMANDS))
SBASE_ALL_NAMES := $(shell python3 -c 'import sys; sys.path.insert(0,"tools"); from mxports import SBASE_ALL; print(" ".join(SBASE_ALL))')
SBASE_ALL_BINS := $(addprefix build/sbase-all/,$(SBASE_ALL_NAMES))
.PHONY: sbase-all
sbase-all: $(SBASE_ALL_BINS)
$(SBASE_ALL_BINS) &: user/kcc.c abi.h tools/mxports.py tools/mxlibc.py tests/mxlibctest.py tests/kccemu.py tests/editorcompilertest.py $(shell find ports/sbase libc -type f) Makefile | build
	python3 tools/mxports.py --only sbase --all --output-dir build/sbase-all
build/sbase-smoke:
	mkdir -p $@
build/sbase-smoke/sbase-%: build/sbase-all/% | build/sbase-smoke
	cp $< $@
EXTRABINS += $(SBASE_SMOKE_BINS)
build/root: $(SBASE_SMOKE_BINS)
endif

.PHONY: mxsmoke-force
build/smoke-config: mxsmoke-force | build
	@printf '%s\n' '$(SBASE_SMOKE)' > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@
build/root: build/smoke-config

build/mbr.bin: kernel/mbr.S | build
	$(CC) -m32 -c $< -o build/mbr.o
	$(LD) -m elf_i386 -Ttext 0x7c00 --oformat binary build/mbr.o -o $@
build/diskboot.bin: kernel/boot.S build/kernel.bin
	n=$$(wc -c < build/kernel.bin); end=$$(nm dist/kernel.debug.elf | awk '$$3=="bend" {print "0x"$$1}'); test -n "$$end" && $(CC) -m32 -x assembler-with-cpp -DDISK_BOOT -DKBLOCKS=$$(((n+2047)/2048)) -DKEND=$$end -c $< -o build/diskboot.o
	$(LD) -m elf_i386 -Ttext 0x8000 --oformat binary build/diskboot.o -o $@
.PHONY: diskboot
diskboot: build/mbr.bin build/diskboot.bin

AMD64_FLAGS = -m64 -mno-red-zone -mgeneral-regs-only -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -O2 -Wall -Wextra -Werror
build/amd64:
	mkdir -p $@
build/amd64/%.o: kernel/amd64/%.S | build/amd64
	$(CC) $(AMD64_FLAGS) -c $< -o $@
build/amd64/%.o: kernel/amd64/%.c kernel/amd64/platform.h | build/amd64
	$(CC) $(AMD64_FLAGS) -I. -c $< -o $@
BSD=vendor/openbsd
BSD_STUBS=$(addprefix build/amd64/bsd/include/,bpfilter.h vlan.h bridge.h kstat.h gcu.h $(addprefix sys/,param.h systm.h socket.h kernel.h mbuf.h endian.h sockio.h errno.h malloc.h sysctl.h types.h task.h timeout.h time.h syslog.h stdint.h _null.h rwlock.h refcnt.h conf.h device.h kstat.h mutex.h atomic.h) $(addprefix net/,if.h if_dl.h if_llc.h bpf.h route.h if_vlan_var.h if_bridge.h netisr.h if_var.h) $(addprefix netinet/,in.h if_ether.h ip.h ip6.h tcp.h tcp_timer.h tcp_var.h udp.h) $(addprefix machine/,intr.h bus.h) $(addprefix dev/pci/,pcivar.h pcireg.h))
BSD_OBJ=$(patsubst $(BSD)/%.c,build/amd64/bsd/%.o,$(wildcard $(BSD)/dev/*/*.c $(BSD)/net/*.c $(BSD)/kern/*.c $(BSD)/net80211/*.c $(BSD)/crypto/*.c))
AMD64_KERNEL_OBJECTS = $(addprefix build/amd64/,start.o boot.o random.o task.o trap.o irq.o input.o rtc.o firmware.o info.o gpt.o partition.o pci.o cpubrand.o port.o netfs.o text.o trace.o netlib.o net.o socket.o rtl8139.o hda.o framebuffer.o gallant.o unicodeglyphs.o ata.o ide.o ahci.o disk.o minixfs.o format.o install.o nvme.o xhci.o usbdisk.o bsd.o wifi.o wired.o) $(patsubst build/%,build/amd64/%,$(LW_OBJ)) $(BSD_OBJ)
build/amd64/lw/%.o: vendor/lwip/src/%.c port/lwipopts.h port/arch/cc.h
	mkdir -p $(dir $@)
	$(CC) $(AMD64_FLAGS) $(NETFLAGS) -ffunction-sections -c $< -o $@
$(BSD_STUBS): port/bsd/bsd.h
	mkdir -p $(dir $@)
	echo '#include "bsd.h"' >$@
BSD_FLAGS=-Iport/bsd -Ibuild/amd64/bsd/include -I$(BSD) -DNBPFILTER=0 -DNVLAN=0 -DNBRIDGE=0 -DNGCU=0 -DIEEE80211_STA_ONLY -D_KERNEL
build/amd64/bsd/dev/ic/%.o build/amd64/bsd/dev/mii/%.o build/amd64/bsd/dev/pci/if_em.o build/amd64/bsd/dev/pci/if_em_hw.o build/amd64/bsd/dev/pci/if_re_pci.o: BSD_FLAGS += -DSMALL_KERNEL
build/amd64/bsd/%.o: $(BSD)/%.c port/bsd/bsd.h | $(BSD_STUBS)
	mkdir -p $(dir $@)
	$(CC) $(AMD64_FLAGS) -Wno-error -w $(BSD_FLAGS) -include port/bsd/bsd.h -ffunction-sections -fdata-sections -c $< -o $@
build/amd64/bsd.o build/amd64/wifi.o build/amd64/wired.o: AMD64_FLAGS += $(BSD_FLAGS) -I.
build/amd64/bsd.o build/amd64/wifi.o build/amd64/wired.o: port/bsd/bsd.h kernel/nic.h netabi.h | $(BSD_STUBS)
build/amd64/net.o build/amd64/socket.o: AMD64_FLAGS += $(NETFLAGS)
dist/kernel-amd64.elf: $(AMD64_KERNEL_OBJECTS) build/amd64/sysroot/lib/libc.a kernel/amd64/link.ld | dist
	$(LD) -m elf_x86_64 -z noexecstack --gc-sections -T kernel/amd64/link.ld -o $@ $(filter %.o,$^) $(filter %.a,$^)
	grub-file --is-x86-multiboot2 $@
dist/xii-amd64-dev.iso: dist/kernel-amd64.elf kernel/amd64/grub.cfg build/amd64/root.minix
	mkdir -p build/amd64/iso/boot/grub
	cp $< build/amd64/iso/boot/
	cp build/amd64/live.minix build/amd64/iso/boot/root.minix
	cp kernel/amd64/grub.cfg build/amd64/iso/boot/grub/
	grub-mkrescue -o $@.new build/amd64/iso
	mv $@.new $@
.PHONY: amd64 amd64-test
amd64: dist/xii-amd64-dev.iso dist/xii-amd64-dev.img
amd64-test: amd64 iso
	python3 tests/amd64markertest.py
	python3 tests/amd64jobtest.py
	python3 tests/amd64recoverytest.py
	python3 tests/amd64recoveryguesttest.py
	python3 tests/amd64boot.py
	python3 tests/amd64fbtest.py
	python3 tests/amd64wmtest.py
	python3 tests/amd64usbtest.py
	python3 tests/audiotest.py
	python3 tests/amd64installtest.py
	python3 tests/amd64nictest.py
	python3 tests/amd64wifitest.py
	python3 tests/amd64smptest.py
	python3 tests/amd64shelltest.py
	python3 tests/callstest.py
	python3 tests/copycattest.py
	python3 tests/livestest.py
	python3 tests/webguesttest.py
	python3 tests/wmkeystest.py
	python3 tests/wmtermtest.py
	python3 tests/logintest.py
	python3 tests/bootkeystest.py
	python3 tests/keepalivetest.py
	python3 tests/amd64cpkgtest.py
	python3 tests/amd64powertest.py
build/amd64/sysroot/lib/libc.a: tools/amd64-libc.sh ports/picolibc/amd64.cmake $(wildcard ports/picolibc/*.patch) $(addprefix libc/include/,poll.h termios.h utime.h dirent.h glob.h netdb.h pty.h syslog.h xii.h mxabi.h sys/ioctl.h sys/sysmacros.h sys/utsname.h sys/socket.h netinet/in.h netinet/tcp.h arpa/inet.h) $(wildcard user/amd64/include/*.h user/amd64/include/sys/*.h) calls.h
	sh tools/amd64-libc.sh
.PHONY: amd64-libc
amd64-libc: build/amd64/sysroot/lib/libc.a

AMD64_USER_FLAGS = -m64 -ffreestanding -fno-pie -fno-stack-protector -fno-builtin -Os -ffunction-sections -fdata-sections -nostdinc -isystem build/amd64/sysroot/include -isystem $(shell $(CC) -print-file-name=include)
AMD64_LIBC = user/amd64/posix.c user/amd64/calls.c user/amd64/spawn.c $(addprefix libc/src/,dirent.c glob.c pty.c realpath.c select.c socket.c syslog.c termios.c)
AMD64_SDK = build/amd64/sdk/crt0.o build/amd64/sdk/libc.a
$(AMD64_SDK) &: tools/amd64-sdk.sh user/amd64/crt.S user/amd64/runtime.c $(AMD64_LIBC) build/amd64/sysroot/lib/libc.a
	CC=$(CC) sh tools/amd64-sdk.sh $(AMD64_LIBC)
AMD64_RUNTIME = Makefile user/amd64/link.ld $(AMD64_SDK)
build/amd64/check.elf: user/amd64/check.c $(AMD64_RUNTIME)
AMD64_SBASE_COMMANDS = $(SBASE_COMMANDS) cal chgrp chmod chown chroot cksum cp cron cut date dc dd du expand expr find flock fold hostname \
	join kill ln logname ls md5sum mkdir mkfifo mktemp mv nice nl nohup od paste pathchk printf readlink renice rev rm sed setsid \
	sha1sum sha224sum sha256sum sha384sum sha512sum sort strings tail tar test time touch tr tsort uname unexpand uudecode uuencode which whoami xargs
AMD64_TOOLS = $(filter-out $(AMD64_SBASE_COMMANDS),panic more su login passwd may reboot shutdown sync trace find du df mem free time yes basename dirname printf test grep od cmp strings fetch echo cat uname true false wc head pwd ls env touch chmod mkdir rmdir rm mv ln help man whoami id date clear tty stat cp tee kill sleep uptime ps tail sort uniq cut tr)
AMD64_NET = $(NETCMDS)
AMD64_EXTRA = tac
AMD64_APPS = $(addsuffix .elf,$(addprefix build/amd64/,supervisor kcc-i686 ed apex img2ppm wm web play record setup-xii $(AMD64_TOOLS) $(AMD64_EXTRA) $(AMD64_NET)))
$(addsuffix .elf,$(addprefix build/amd64/,$(AMD64_TOOLS))): build/amd64/%.elf: user/tools.c
$(addsuffix .elf,$(addprefix build/amd64/,$(AMD64_TOOLS))): AMD64_USER_FLAGS += -DPROGRAM=u_$(basename $(notdir $@))
$(addsuffix .elf,$(addprefix build/amd64/,$(AMD64_EXTRA))): build/amd64/%.elf: user/extra.c
$(addsuffix .elf,$(addprefix build/amd64/,$(AMD64_EXTRA))): AMD64_USER_FLAGS += -DPROGRAM=u_$(basename $(notdir $@))
$(addsuffix .elf,$(addprefix build/amd64/,$(AMD64_NET))): build/amd64/%.elf: user/network.c
$(addsuffix .elf,$(addprefix build/amd64/,$(AMD64_NET))): AMD64_USER_FLAGS += -DPROGRAM=u_$(basename $(notdir $@))
build/amd64/web.elf: user/web.c
build/amd64/record.elf: user/record.c
build/amd64/play.elf: user/play.c build/amd64/decode.o
build/amd64/setup-xii.elf: user/setup-xii.c user/password.h user/account.h
build/amd64/kcc-i686.elf: user/kcc.c ports/kcc-version.h
build/amd64/ed.elf: user/ed.c
build/amd64/apex.elf: user/apex.c
build/amd64/img2ppm.elf: user/img2ppm.c
build/amd64/supervisor.elf: user/init.c user/account.h
$(AMD64_APPS): AMD64_USER_FLAGS += -I. -DXII_AMD64
$(AMD64_APPS): user/rt.c user/u.h abi.h $(AMD64_RUNTIME)
build/amd64/wm.elf: user/wm.c user/account.h user/password.h font/vt.h build/amd64/font.o build/amd64/consolefont.o build/amd64/unicodefont.o build/amd64/gallant.o
AMD64_SBASE = $(addsuffix .elf,$(addprefix build/amd64/,$(AMD64_SBASE_COMMANDS)))
AMD64_SBASE_GLUE = $(addsuffix .elf,$(addprefix build/amd64/,cat cron date expr find grep head od rev sed seq sleep tail touch tr uniq))
AMD64_SBASE_OBJECTS = $(patsubst ports/sbase/%.c,build/amd64/sbase/%.o,$(wildcard ports/sbase/libutil/*.c ports/sbase/libutf/*.c))
build/amd64/sbase/%.o: ports/sbase/%.c $(wildcard ports/sbase/*.h) build/amd64/sysroot/lib/libc.a
	mkdir -p $(dir $@)
	$(CC) $(AMD64_USER_FLAGS) -Iports/sbase -w -c $< -o $@
build/amd64/sbase.a: $(AMD64_SBASE_OBJECTS)
	ar rcs $@ $^
$(AMD64_SBASE_GLUE): build/amd64/%.elf: ports/sbase/glue/%.c
$(filter-out $(AMD64_SBASE_GLUE),$(AMD64_SBASE)): build/amd64/%.elf: ports/sbase/%.c
AMD64_HOSTED = $(AMD64_SBASE) $(addprefix build/amd64/,make.elf sntp.elf stty.elf copycat.elf)
build/amd64/make.elf: $(wildcard ports/sbase/make/*.c)
build/amd64/sntp.elf: user/amd64/sntp.c
build/amd64/stty.elf: user/amd64/stty.c
build/amd64/copycat.elf: user/amd64/copycat.c
$(AMD64_HOSTED): AMD64_USER_FLAGS += -Iports/sbase -Iuser/amd64/include -w -D_GNU_SOURCE -DNZERO=20 '-Dmakedev(a,b)=((a)<<8|(b))'
$(AMD64_HOSTED): build/amd64/sbase.a $(AMD64_RUNTIME)
build/amd64/check.elf $(AMD64_APPS) $(AMD64_HOSTED):
	$(CC) $(AMD64_USER_FLAGS) -nostdlib -no-pie -Wl,--build-id=none,--gc-sections,-s,-T,user/amd64/link.ld $(filter %.S %.c %.o,$^) $(filter %.a,$^) -lgcc -o $@
	python3 -c 'import sys; f=open(sys.argv[1],"r+b"); f.seek(7); f.write(bytes((255,2)))' $@
build/amd64/font.o: build/font
	$(LD) -m elf_x86_64 -r -b binary build/font -o $@
build/amd64/consolefont.o: build/consolefont
	$(LD) -m elf_x86_64 -r -b binary build/consolefont -o $@
build/amd64/unicodefont.o: build/unicodefont
	$(LD) -m elf_x86_64 -r -b binary build/unicodefont -o $@
build/amd64/gallant.o: build/gallant
	$(LD) -m elf_x86_64 -r -b binary build/gallant -o $@
build/amd64/unicodeglyphs.o: font/unicode.hex build/xii-font.stamp | build/amd64
	python3 -c 'from pathlib import Path; Path("build/amd64/unicodeglyphs").write_bytes(bytes.fromhex(Path("$<").read_text()))'
	cd build/amd64 && $(LD) -r -b binary unicodeglyphs -o unicodeglyphs.o
build/amd64/disk.o build/amd64/install.o build/amd64/gpt.o: abi.h kernel/minixfs.h kernel/amd64/gpt.h
build/amd64/format.o: kernel/minixfs.h
build/amd64/info.o build/amd64/firmware.o build/amd64/ahci.o build/amd64/nvme.o build/amd64/xhci.o: abi.h kernel/pci.h
build/amd64/framebuffer.o: abi.h font/unicode.h font/vt.h
build/amd64/%.o: kernel/%.c kernel/k.h abi.h calls.h | build/amd64
	$(CC) $(AMD64_FLAGS) -I. -ffunction-sections -c $< -o $@
build/amd64/pci.o build/amd64/ata.o: kernel/pci.h
build/amd64/hda.o: kernel/pci.h
build/amd64/net.o build/amd64/rtl8139.o: kernel/nic.h kernel/pci.h
build/amd64/port.o build/amd64/ide.o build/amd64/gpt.o build/amd64/install.o build/amd64/netfs.o build/amd64/info.o build/amd64/task.o build/amd64/irq.o build/amd64/ahci.o build/amd64/nvme.o build/amd64/firmware.o: kernel/k.h abi.h calls.h netabi.h
build/amd64/minixfs.o: kernel/minixfs.h
build/amd64/root.minix: build/amd64/check.elf $(AMD64_APPS) $(AMD64_HOSTED) $(shell find root -type f) tools/amd64-root.py tools/install.py $(wildcard user/amd64/man/*)
	python3 tools/amd64-root.py $@ $(filter build/amd64/%.elf,$^)
dist/xii-amd64-dev.img: dist/xii-amd64-dev.iso build/amd64/root.minix
	grep -v module2 kernel/amd64/grub.cfg >build/amd64/disk.cfg
	grub-mkrescue -o $@.new build/amd64/iso /boot/grub/grub.cfg=build/amd64/disk.cfg -appended_part_as_gpt -append_partition 4 af3dc60f838472478e793d69d8477de4 build/amd64/root.minix
	mv $@.new $@
.PHONY: amd64-disk
amd64-disk: dist/xii-amd64-dev.img
build/amd64/kcc.elf: tools/amd64-kcc.sh ports/kcc-version.h $(wildcard ports/tinycc/*) $(AMD64_RUNTIME)
	CC=$(CC) sh tools/amd64-kcc.sh
AMD64_PORTS = $(addprefix build/amd64/,httpsget.elf wifi.elf cpkg.elf mz.elf sh.elf)
$(AMD64_PORTS) build/amd64/decode.o &: tools/amd64-ports.sh ports/bearssl/httpsget.c ports/bearssl/wifi.c ports/cpkg/cpkg.c ports/miniz/mz.c ports/oksh/pconfig.h ports/oksh/xii.patch ports/play/decode.c $(AMD64_RUNTIME)
	CC=$(CC) sh tools/amd64-ports.sh
build/amd64/firmware/stamp: tools/amd64-firmware.sh
	sh tools/amd64-firmware.sh
build/amd64/root.minix: build/amd64/firmware/stamp
AMD64_BOOT = $(addprefix build/amd64/,mbr.img bios.img efi.img)
$(AMD64_BOOT) &: tools/amd64-grub.sh | build/amd64
	sh tools/amd64-grub.sh
build/amd64/root.minix: build/amd64/kcc.elf $(AMD64_PORTS) $(AMD64_BOOT) dist/kernel-amd64.elf
