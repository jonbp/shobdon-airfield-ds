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

include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile

# the Credits page tells when and from what the ROM was built: build.sh passes the last two
$(BUILDDIR)/source/version.c.o: CFLAGS += -DBUILD_ID='"$(BUILD_ID)"' -DBLOCKSDS_VERSION='"$(BLOCKSDS_VERSION)"'
$(BUILDDIR)/source/version.c.o: FORCE
.PHONY: FORCE
FORCE:
