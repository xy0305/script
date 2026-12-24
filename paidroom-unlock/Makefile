TARGET := iphone:clang:latest:13.0
ARCHS := arm64
INSTALL_TARGET_PROCESSES = JYZB

include $(THEOS)/makefiles/common.mk

TWEAK_NAME = PaidRoomUnlock

PaidRoomUnlock_FILES = Tweak.x
PaidRoomUnlock_CFLAGS = -fobjc-arc -I.
PaidRoomUnlock_FRAMEWORKS = Foundation UIKit

include $(THEOS_MAKE_PATH)/tweak.mk
