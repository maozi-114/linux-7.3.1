UWS6152_AUDIO_PATH := $(call my-dir)
PRODUCT_PACKAGES += android.hardware.audio.service-aidl.uws6152
PRODUCT_PACKAGES_DEBUG += uws6152-alsa-probe
PRODUCT_COPY_FILES += \
    $(UWS6152_AUDIO_PATH)/audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/r_submix_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/r_submix_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/audio_policy_volumes.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_volumes.xml \
    frameworks/av/services/audiopolicy/config/default_volume_tables.xml:$(TARGET_COPY_OUT_VENDOR)/etc/default_volume_tables.xml
