KDIR ?= /lib/modules/$(shell uname -r)/build
obj-m += tsu_uptime.o
tsu_uptime-y := tsulab.o

.PHONY: all clean
all:
	$(MAKE) -C "$(KDIR)" M="$(CURDIR)" modules

clean:
	$(MAKE) -C "$(KDIR)" M="$(CURDIR)" clean
