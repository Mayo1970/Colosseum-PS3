# The PSP's side of the delay test. Builds in the image pspdev/pspdev.
TARGET = linktest
OBJS = main.o
CFLAGS = -O2 -G0 -Wall
BUILD_PRX = 1
# Only what build.mak and the psp-gcc specs do not add: a second mention can break the import table.
LIBS = -lpsppower -lpspwlan
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Link delay test
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
