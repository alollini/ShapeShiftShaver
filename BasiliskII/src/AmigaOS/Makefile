# AmigaOS makefile for Basilisk II: a 68020 or better, AmigaOS 3.0 to 3.2.
# Mac OS runs on the Amiga's own processor (no emulated CPU).
#
# Made on another computer, with GCC for m68k-amigaos, its NDK and vasm; for
# example the Docker image amigadev/crosstools:m68k-amigaos. From this folder:
#     make                                   settings in a text file only
#     make GTLAYOUT=/path/to/gtlayout/Include   with the settings window
# GTLAYOUT: the developer files of gtlayout.library (Aminet, dev/gui/gtlayout);
# that library is then needed in LIBS: on the Amiga.

## System specific configuration
PREFIX = m68k-amigaos-
CC = $(PREFIX)gcc
CXX = $(PREFIX)g++
SFDC = sfdc
NDK = $(shell dirname $$(dirname $$(command -v $(CXX))))/m68k-amigaos/ndk-include
CXXFLAGS = -O2 -fomit-frame-pointer -noixemul -m68020 -msoft-float -fpermissive -w
CPPFLAGS = -I../include -I../native_cpu -I. -I../slirp
DEFS =
LDFLAGS = -noixemul -m68020 -msoft-float
LIBS = -ldebug
AS = vasmm68k_mot
ASFLAGS = -quiet -Fhunk -m68060 -m68881 -opt-allbra -I$(NDK)

## Files
SRCS = ../main.cpp main_amiga.cpp ../prefs.cpp ../prefs_items.cpp \
    prefs_amiga.cpp sys_amiga.cpp ../rom_patches.cpp \
    ../slot_rom.cpp ../rsrc_patches.cpp ../emul_op.cpp \
    ../macos_util.cpp ../xpram.cpp xpram_amiga.cpp ../timer.cpp \
    timer_amiga.cpp clip_amiga.cpp ../adb.cpp ../serial.cpp \
    serial_amiga.cpp ../ether.cpp ether_amiga.cpp ../sony.cpp ../disk.cpp \
    ../cdrom.cpp ../scsi.cpp scsi_amiga.cpp ../video.cpp video_amiga.cpp \
    ../audio.cpp audio_amiga.cpp ../extfs.cpp extfs_amiga.cpp \
    ../user_strings.cpp user_strings_amiga.cpp asm_support.asm
ifdef GTLAYOUT
SRCS += prefs_editor_amiga.cpp
CPPFLAGS += -I$(OBJ_DIR)/gtlayout
GTL_H = $(OBJ_DIR)/gtlayout/proto/gtlayout.h
else
SRCS += ../dummy/prefs_editor_dummy.cpp
endif
APP = BasiliskII

## Rules
.PHONY: all clean distclean
.SUFFIXES:
.SUFFIXES: .c .cpp .asm .o .h

OBJ_DIR = obj

all: $(APP)

$(OBJ_DIR)::
	@[ -d $(OBJ_DIR) ] || mkdir $(OBJ_DIR) > /dev/null 2>&1

define SRCS_LIST_TO_OBJS
	$(addprefix $(OBJ_DIR)/, $(addsuffix .o, $(foreach file, $(SRCS), \
	$(basename $(notdir $(file))))))
endef
OBJS = $(SRCS_LIST_TO_OBJS)

SRC_PATHS += $(sort $(foreach file, $(SRCS), $(dir $(file))))
VPATH :=
VPATH += $(addprefix :, $(subst  ,:, $(filter-out $($(subst, :, ,$(VPATH))), $(SRC_PATHS))))

$(APP): $(OBJ_DIR) $(OBJS)
	$(CXX) -o $(APP) $(LDFLAGS) $(OBJS) $(LIBS)

clean:
	rm -rf $(APP) $(OBJ_DIR)/* *~ *.bak

distclean: clean
	rm -rf $(OBJ_DIR)

$(OBJ_DIR)/%.o : %.cpp
	$(CXX) $(CPPFLAGS) $(DEFS) $(CXXFLAGS) -c $< -o $@
$(OBJ_DIR)/%.o : %.asm
	$(AS) $(ASFLAGS) -o $@ $<

# gtlayout.library's headers for GCC, made from the archive's own files
$(OBJ_DIR)/prefs_editor_amiga.o: $(GTL_H)
$(OBJ_DIR)/gtlayout/proto/gtlayout.h: $(GTLAYOUT)/fd/gtlayout_lib.sfd
	mkdir -p $(OBJ_DIR)/gtlayout/proto $(OBJ_DIR)/gtlayout/inline
	cp -r $(GTLAYOUT)/clib $(GTLAYOUT)/libraries $(OBJ_DIR)/gtlayout/
	$(SFDC) --mode=macros --target=m68k-unknown-amigaos -o $(OBJ_DIR)/gtlayout/inline/gtlayout.h $<
	$(SFDC) --mode=proto --target=m68k-unknown-amigaos -o $@ $<
