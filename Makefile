# Makefile - builds the Taixin TXW8301 WNB bridge firmware with the embedded
# web configurator, on Linux (GitHub Actions or any x86_64 machine).
#
#   make SDK=<path to hgSDK-v1.6.4.3-38054-wnb> CROSS=<toolchain>/bin/csky-elfabiv2-
#
# Output: out/halow-webcfg.bin  (flash with RNode_Halow_OTA_Flasher "Flash RAW",
#         or through the Taixin Ethernet OTA tools)

SDK      ?= sdk/AH-V1.6-SDK/hgSDK-v1.6.4.3-38054-wnb/hgSDK-v1.6.4.3-38054-wnb
CROSS    ?= csky-elfabiv2-
OUT      ?= out
VERSION  ?= $(shell sed -n 's/.*WEBCFG_VERSION *"\(.*\)".*/\1/p' webcfg/webcfg.h)
# Radio RX buffer: 64 KB (SDK minimum) instead of 120 KB, so that the web
# stack does not starve the bridge packet pool. See README.
RXBUF    ?= 65536

# The 3 SDK files that carry the webcfg hooks are not stored in this repository
# (Taixin code): they are copied from the SDK and patched at build time.
OVR      := $(OUT)/sdk_override
OVR_FILES := $(OVR)/project/main.c $(OVR)/project/device.c $(OVR)/sdk/lib/mac_bus/gmac_bus.c
TEMPLATE := $(SDK)/project/huge-ic-ah_v1.6.4.3-38054_2025.12.12_.bin

CC       := $(CROSS)gcc
OBJCOPY  := $(CROSS)objcopy
SIZE     := $(CROSS)size
NM       := $(CROSS)nm

DEFS     := -D__NO_BOARD_INIT -DTXW4002ACK803 -DSKB_POOL_ENABLE -DMPOOL_ALLOC \
            -DWIFI_RX_BUFF_SIZE=$(RXBUF)
CFLAGS   := -mcpu=ck803 $(DEFS) -Os -g -Wall -ffunction-sections -fdata-sections \
            -Wno-comment -Wno-unused-function -Wno-unused-but-set-variable -pipe
ASFLAGS  := -mcpu=ck803 -D__NO_BOARD_INIT -DTXW4002ACK803 -Wa,-gdwarf-2 -pipe

SDKINC   := -I$(SDK)/project -I$(SDK)/csky/configs -I$(SDK)/csky/csi_core/include \
            -I$(SDK)/csky/csi_driver/include -I$(SDK)/csky/csi_kernel/include \
            -I$(SDK)/csky/csi_kernel/rhino/arch/include -I$(SDK)/csky/csi_kernel/rhino/common \
            -I$(SDK)/csky/csi_kernel/rhino/core/include -I$(SDK)/csky/csi_kernel/rhino/driver \
            -I$(SDK)/csky/csi_kernel/rhino/pwrmgmt -I$(SDK)/csky/libs/include \
            -I$(SDK)/sdk/include -I$(SDK)/sdk/include/chip \
            -I$(SDK)/sdk/include/chip/txw4002ack803 -I$(SDK)/sdk/include/lib -I$(SDK)/test
# every file may include webcfg.h; only the web files see lwIP
INC      := $(SDKINC) -Iwebcfg
WEBINC   := $(INC) -Iwebcfg/lwip/include

# ---- the 87 sources of the official project (3 replaced by sdk_override) ----
SDK_SRCS := \
  $(OVR)/project/main.c \
  $(OVR)/project/device.c \
  $(SDK)/csky/hgic/usart.c \
  $(SDK)/csky/hgic/malloc.c \
  $(SDK)/csky/hgic/assert.c \
  $(SDK)/csky/libs/libc/malloc.c \
  $(SDK)/csky/libs/libc/minilibc_port.c \
  $(SDK)/csky/libs/mm/dq_addlast.c \
  $(SDK)/csky/libs/mm/dq_rem.c \
  $(SDK)/csky/libs/mm/lib_mallinfo.c \
  $(SDK)/csky/libs/mm/mm_addfreechunk.c \
  $(SDK)/csky/libs/mm/mm_free.c \
  $(SDK)/csky/libs/mm/mm_initialize.c \
  $(SDK)/csky/libs/mm/mm_leak.c \
  $(SDK)/csky/libs/mm/mm_mallinfo.c \
  $(SDK)/csky/libs/mm/mm_malloc.c \
  $(SDK)/csky/libs/mm/mm_size2ndx.c \
  $(SDK)/sdk/chip/txw4002ack803/pin_function.c \
  $(SDK)/sdk/chip/txw4002ack803/system.c \
  $(SDK)/sdk/chip/txw4002ack803/trap_c.c \
  $(SDK)/sdk/chip/txw4002ack803/vectors.S \
  $(SDK)/sdk/chip/txw4002ack803/ticker_api.c \
  $(SDK)/sdk/chip/txw4002ack803/dmac_perip_id.c \
  $(SDK)/sdk/driver/dma/dw_dmac.c \
  $(SDK)/sdk/driver/dma/hg_m2m_dma.c \
  $(SDK)/sdk/driver/gpio/hggpio_v2.c \
  $(SDK)/sdk/driver/i2c/hgi2c_dw.c \
  $(SDK)/sdk/driver/spi/hgspi_dw.c \
  $(SDK)/sdk/driver/timer/hgtimer_v2.c \
  $(SDK)/sdk/driver/uart/hguart.c \
  $(SDK)/sdk/driver/wdt/hg_wdt_v1.c \
  $(SDK)/sdk/driver/crc/hg_crc.c \
  $(OVR)/sdk/lib/mac_bus/gmac_bus.c \
  $(SDK)/sdk/lib/mac_bus/macbus.c \
  $(SDK)/sdk/lib/ethernet_phy/eth_phy.c \
  $(SDK)/sdk/lib/ethernet_phy/eth_phy_device.c \
  $(SDK)/sdk/lib/ethernet_phy/eth_mdio_bus.c \
  $(SDK)/sdk/lib/common/common.c \
  $(SDK)/sdk/lib/common/string.c \
  $(SDK)/sdk/lib/common/sysvar.c \
  $(SDK)/sdk/lib/common/us_ticker.c \
  $(SDK)/sdk/lib/common/dev.c \
  $(SDK)/sdk/lib/common/uart_p2p.c \
  $(SDK)/sdk/lib/common/drivercmd.c \
  $(SDK)/sdk/lib/spi_nor/spi_nor_bus.c \
  $(SDK)/sdk/lib/spi_nor/spi_nor.c \
  $(SDK)/sdk/lib/net/utils.c \
  $(SDK)/csky/csi_kernel/rhino/adapter/csi_rhino.c \
  $(SDK)/csky/csi_kernel/rhino/common/k_atomic.c \
  $(SDK)/csky/csi_kernel/rhino/common/k_ffs.c \
  $(SDK)/csky/csi_kernel/rhino/common/k_fifo.c \
  $(SDK)/csky/csi_kernel/rhino/common/k_trace.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_buf_queue.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_dyn_mem_proc.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_err.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_event.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_idle.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_mm.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_mm_blk.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_mm_debug.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_mutex.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_obj.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_pend.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_queue.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_ringbuf.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_sched.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_sem.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_stats.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_sys.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_task.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_task_sem.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_tick.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_time.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_timer.c \
  $(SDK)/csky/csi_kernel/rhino/core/k_workqueue.c \
  $(SDK)/csky/csi_kernel/rhino/driver/hook_impl.c \
  $(SDK)/csky/csi_kernel/rhino/driver/systick.c \
  $(SDK)/csky/csi_kernel/rhino/driver/yoc_impl.c \
  $(SDK)/csky/csi_kernel/rhino/driver/hook_weak.c \
  $(SDK)/sdk/lib/ethernet_phy/phy/ip101g.c \
  $(SDK)/sdk/lib/ethernet_phy/phy/rtl8201f.c \
  $(SDK)/sdk/lib/ethernet_phy/phy/sz18201.c \
  $(SDK)/sdk/lib/ethernet_phy/phy/auto_phy.c \
  $(SDK)/csky/csi_kernel/rhino/arch/csky/cpu_impl.c \
  $(SDK)/csky/csi_kernel/rhino/arch/csky/csky_sched.c \
  $(SDK)/csky/csi_kernel/rhino/arch/csky/port_c.c \
  $(SDK)/csky/csi_kernel/rhino/arch/csky/port_s.S \

WEB_SRCS := webcfg/webcfg_core.c webcfg/webcfg_http.c webcfg/webcfg_api.c \
            webcfg/webcfg_util.c webcfg/webcfg_sdk.c webcfg/webcfg_www.c webcfg/webcfg_client.c webcfg/webcfg_diag.c \
            $(wildcard webcfg/lwip/src/core/*.c) $(wildcard webcfg/lwip/src/core/ipv4/*.c) \
            webcfg/lwip/src/netif/ethernet.c

obj = $(OUT)/obj/$(subst /,_,$(subst $(SDK)/,sdk_,$(subst $(OVR)/,ovr_,$(basename $(1))))).o
SDK_OBJS := $(foreach s,$(SDK_SRCS),$(call obj,$(s)))
WEB_OBJS := $(foreach s,$(WEB_SRCS),$(call obj,$(s)))

.PHONY: all clean www check-sdk
all: $(OUT)/halow-webcfg.bin

check-sdk:
	@test -f $(SDK)/sdk/libtxw4002a.a || { echo "SDK not found in $(SDK) (see README)"; exit 1; }
	@test -f $(TEMPLATE) || { echo "template image $(TEMPLATE) missing"; exit 1; }

$(OVR)/.patched: patches/sdk-webcfg.patch | check-sdk
	@rm -rf $(OVR) && mkdir -p $(OVR)/project $(OVR)/sdk/lib/mac_bus
	@cp $(SDK)/project/main.c $(SDK)/project/device.c $(OVR)/project/
	@cp $(SDK)/sdk/lib/mac_bus/gmac_bus.c $(OVR)/sdk/lib/mac_bus/
	@patch -s -p1 --fuzz=0 --no-backup-if-mismatch -d $(OVR) < patches/sdk-webcfg.patch
	@echo "  PATCH  SDK main.c, device.c, gmac_bus.c"
	@touch $@
$(OVR_FILES): $(OVR)/.patched ;

webcfg/webcfg_www.c: www/index.html tools/embed_www.py
	python3 tools/embed_www.py $< $@

define sdk_rule
$(call obj,$(1)): $(1) | check-sdk
	@mkdir -p $$(dir $$@)
	@echo "  CC  $(1)"
	@$$(if $$(filter %.S,$(1)),$$(CC) -c $(1) $$(ASFLAGS) $$(INC),$$(CC) -c $(1) $$(CFLAGS) $$(INC)) -MMD -o $$@
endef
define web_rule
$(call obj,$(1)): $(1) $(wildcard webcfg/*.h) webcfg/lwipopts.h | check-sdk
	@mkdir -p $$(dir $$@)
	@echo "  CC  $(1)"
	@$$(CC) -c $(1) $$(CFLAGS) $$(WEBINC) -MMD -o $$@
endef
$(foreach s,$(SDK_SRCS),$(eval $(call sdk_rule,$(s))))
$(foreach s,$(WEB_SRCS),$(eval $(call web_rule,$(s))))
-include $(SDK_OBJS:.o=.d) $(WEB_OBJS:.o=.d)

$(OUT)/txw4002a.elf: $(SDK_OBJS) $(WEB_OBJS)
	@echo "  LD  $@"
	@$(CC) -o $@ $(SDK_OBJS) $(WEB_OBJS) -L$(SDK)/sdk -Wl,--whole-archive -ltxw4002a \
	   -Wl,--no-whole-archive -mcpu=ck803 -nostartfiles -Wl,--gc-sections \
	   -T $(SDK)/project/utilities/gcc_csky.ld -Wl,-zmax-page-size=1024 \
	   -Wl,-Map=$(OUT)/txw4002a.map -lm
	@$(SIZE) $@
	@python3 tools/mem_check.py $(NM) $@ $(RXBUF)

$(OUT)/halow-webcfg.bin: $(OUT)/txw4002a.elf tools/wnb_pack.py
	@$(OBJCOPY) -O binary $< $(OUT)/txw4002a_raw.bin
	@python3 tools/wnb_pack.py $(OUT)/txw4002a_raw.bin --template $(TEMPLATE) -o $@
	@python3 -c "import os,sys; n=os.path.getsize('$@'); print('image size: %d B (limit 819200)' % n); sys.exit(n > 819200)"
	@cp $@ $(OUT)/halow-webcfg-$(VERSION).bin
	@sha256sum $@

clean:
	rm -rf $(OUT)
