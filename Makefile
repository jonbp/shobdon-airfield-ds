# Shobdon Airfield DS.  Built with BlocksDS (see build.sh for the Docker wrapper).
BLOCKSDS	?= /opt/wonderful/thirdparty/blocksds/core

NAME		:= ShobdonAirfieldDS
GAME_TITLE	:= Shobdon Airfield DS
GAME_SUBTITLE	:= Flight simulator
GAME_AUTHOR	:= Marches map edition
GAME_ICON	:= assets/icon.png

SOURCEDIRS	:= source
INCLUDEDIRS	:= source
NITROFSDIR	:= nitrofs

# local wireless, without the internet part; the ARM7 has a program of our own (see arm7/main.c)
ARM7ELF		:= build/arm7.elf
LIBS		:= -ldswifi9_noip -lnds9
LIBDIRS		:= $(BLOCKSDS)/libs/dswifi $(BLOCKSDS)/libs/libnds

include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile

$(ROM): $(ARM7ELF)
$(ARM7ELF): $(wildcard arm7/*.c) Makefile
	$(V)+$(MAKE) -f $(BLOCKSDS)/sys/default_makefiles/rom_arm9arm7/Makefile.arm7 --no-print-directory BLOCKSDS=$(BLOCKSDS) \
		SOURCEDIRS=arm7 INCLUDEDIRS= DEFINES="-D__NDS__ -D__BLOCKSDS__ -DARM7" LIBS="-ldswifi7 -lnds7 -lc" \
		LIBDIRS="$(BLOCKSDS)/libs/dswifi $(BLOCKSDS)/libs/libnds"

# the Credits page tells when and from what the ROM was built: build.sh passes the last two
$(BUILDDIR)/source/version.c.o: CFLAGS += -DBUILD_ID='"$(BUILD_ID)"' -DBLOCKSDS_VERSION='"$(BLOCKSDS_VERSION)"'
$(BUILDDIR)/source/version.c.o: FORCE

# Small rather than fast where nobody can tell: whatever the program does not need holds scenery (worldStart() in source/world.c)
SMALL := scene menu lobby demo coach photo game bail panel mp audio main traffic save logbook hud ui combat arms airship race aircraft_data
$(SMALL:%=$(BUILDDIR)/source/%.c.o): CFLAGS += -Os
.PHONY: FORCE
FORCE:
