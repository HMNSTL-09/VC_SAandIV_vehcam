LOCAL_PATH := $(call my-dir)

# ---- wall light
include $(CLEAR_VARS)
LOCAL_MODULE    := VCWallLight
LOCAL_SRC_FILES := main.cpp
LOCAL_CPPFLAGS  := -std=c++17 -O2 -fno-exceptions -fno-rtti -fvisibility=hidden -Wall -Wno-unused-function -Wno-misleading-indentation
LOCAL_LDLIBS    := -llog -ldl
include $(BUILD_SHARED_LIBRARY)

# ---- GTA IV camera
include $(CLEAR_VARS)
LOCAL_MODULE    := VCIVCam
LOCAL_SRC_FILES := ivcam.cpp
LOCAL_CPPFLAGS  := -std=c++17 -O2 -fno-exceptions -fno-rtti -fvisibility=hidden -Wall -Wno-unused-function -Wno-misleading-indentation
LOCAL_LDLIBS    := -llog -ldl
include $(BUILD_SHARED_LIBRARY)
