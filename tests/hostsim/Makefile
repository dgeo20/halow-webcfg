# Host test bench: builds the web configurator core + lwIP for Linux (TAP).
ROOT   := ../..
W      := $(ROOT)/webcfg
LW     := $(W)/lwip
SRCS   := plat_host.c $(W)/webcfg_core.c $(W)/webcfg_http.c $(W)/webcfg_api.c \
          $(W)/webcfg_util.c $(W)/webcfg_www.c $(W)/webcfg_client.c $(W)/webcfg_diag.c \
          $(wildcard $(LW)/src/core/*.c) $(wildcard $(LW)/src/core/ipv4/*.c) $(LW)/src/netif/ethernet.c
CFLAGS ?= -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
CFLAGS += -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -std=gnu11 \
          -iquote shim_q -Ishim -I$(W) -I$(LW)/include
hostsim: $(SRCS) $(wildcard $(W)/*.h)
	$(CC) $(CFLAGS) $(SRCS) -o $@ -lpthread
clean:
	rm -f hostsim
