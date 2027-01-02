// SPDX-License-Identifier: Apache-2.0
/* Standard audio_hw_device ABI for the Android 12 AOSP HIDL adapter. */
#define LOG_TAG "uws6152-primary"
#include <errno.h>
#include <hardware/audio.h>
#include <android/log.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tinyalsa/asoundlib.h>

struct watch_device {
    struct audio_hw_device hw;
    pthread_mutex_t lock;
    bool mic_mute;
};

struct watch_stream {
    union {
        struct audio_stream_out out;
        struct audio_stream_in in;
    } api;
    pthread_mutex_t lock;
    struct pcm *pcm;
    struct pcm_config config;
    struct watch_device *device;
    audio_channel_mask_t channels;
    audio_devices_t devices;
    bool input;
    uint64_t frames;
    uint64_t render_base;
};

static uint32_t sample_rate(const struct audio_stream *api)
{
    return ((const struct watch_stream *)api)->config.rate;
}

static int stream_standby(struct audio_stream *api)
{
    struct watch_stream *stream = (struct watch_stream *)api;
    pthread_mutex_lock(&stream->lock);
    if (stream->pcm) pcm_close(stream->pcm);
    stream->pcm = NULL;
    pthread_mutex_unlock(&stream->lock);
    return 0;
}

static int set_sample_rate(struct audio_stream *api, uint32_t rate)
{
    struct watch_stream *stream = (struct watch_stream *)api;
    pthread_mutex_lock(&stream->lock);
    if (stream->pcm) pcm_close(stream->pcm);
    stream->pcm = NULL;
    stream->config.rate = rate;
    pthread_mutex_unlock(&stream->lock);
    return 0;
}

static size_t buffer_size(const struct audio_stream *api)
{
    const struct watch_stream *stream = (const struct watch_stream *)api;
    return stream->config.period_size * stream->config.channels * sizeof(int16_t);
}

static audio_channel_mask_t channel_mask(const struct audio_stream *api)
{
    return ((const struct watch_stream *)api)->channels;
}

static audio_format_t sample_format(const struct audio_stream *api)
{
    (void)api;
    return AUDIO_FORMAT_PCM_16_BIT;
}

static int set_format(struct audio_stream *api, audio_format_t format)
{
    (void)api;
    return format == AUDIO_FORMAT_PCM_16_BIT ? 0 : -ENOSYS;
}

static int stream_dump(const struct audio_stream *api, int fd)
{
    const struct watch_stream *stream = (const struct watch_stream *)api;
    dprintf(fd, "UWS6152 ALSA C0D0 %s rate=%u channels=%u frames=%llu\n",
            stream->input ? "capture" : "playback", stream->config.rate,
            stream->config.channels, (unsigned long long)stream->frames);
    return 0;
}

static audio_devices_t stream_device(const struct audio_stream *api)
{
    struct watch_stream *stream = (struct watch_stream *)api;
    pthread_mutex_lock(&stream->lock);
    audio_devices_t devices = stream->devices;
    pthread_mutex_unlock(&stream->lock);
    return devices;
}

static int stream_set_device(struct audio_stream *api, audio_devices_t devices)
{
    struct watch_stream *stream = (struct watch_stream *)api;
    pthread_mutex_lock(&stream->lock);
    stream->devices = devices;
    pthread_mutex_unlock(&stream->lock);
    return 0;
}

static int stream_set_parameters(struct audio_stream *api, const char *parameters)
{
    const char *routing = strstr(parameters, "routing=");
    if (routing) stream_set_device(api, strtoul(routing + strlen("routing="), NULL, 0));
    /* The machine driver owns the built-in speaker/microphone route. */
    return 0;
}

static char *stream_get_parameters(const struct audio_stream *api, const char *keys)
{
    if (strstr(keys, "routing")) {
        char result[48];
        snprintf(result, sizeof(result), "routing=%u", stream_device(api));
        return strdup(result);
    }
    return strdup("");
}

static int stream_effect(const struct audio_stream *api, effect_handle_t effect)
{
    (void)api;
    (void)effect;
    return -ENOSYS;
}

static int ensure_pcm(struct watch_stream *stream)
{
    if (stream->pcm) return 0;
    stream->pcm = pcm_open(0, 0, (stream->input ? PCM_IN : PCM_OUT) | PCM_MONOTONIC,
                           &stream->config);
    if (!stream->pcm || !pcm_is_ready(stream->pcm)) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "PCM C0D0 %s: %s", stream->input ? "capture" : "playback",
              stream->pcm ? pcm_get_error(stream->pcm) : "allocation failed");
        if (stream->pcm) pcm_close(stream->pcm);
        stream->pcm = NULL;
        return -ENODEV;
    }
    /* Presentation and capture positions span standby. Only the legacy
     * render position starts again at the first write after standby. */
    stream->render_base = stream->frames;
    return 0;
}

static ssize_t output_write(struct audio_stream_out *api, const void *buffer, size_t bytes)
{
    struct watch_stream *stream = (struct watch_stream *)api;
    pthread_mutex_lock(&stream->lock);
    int result = ensure_pcm(stream);
    if (!result) result = pcm_write(stream->pcm, buffer, bytes);
    if (!result) stream->frames += bytes / (stream->config.channels * sizeof(int16_t));
    pthread_mutex_unlock(&stream->lock);
    return result ? (result < 0 ? result : -EIO) : (ssize_t)bytes;
}

static ssize_t input_read(struct audio_stream_in *api, void *buffer, size_t bytes)
{
    struct watch_stream *stream = (struct watch_stream *)api;
    pthread_mutex_lock(&stream->lock);
    int result = ensure_pcm(stream);
    if (!result) result = pcm_read(stream->pcm, buffer, bytes);
    if (!result) {
        stream->frames += bytes / (stream->config.channels * sizeof(int16_t));
        pthread_mutex_lock(&stream->device->lock);
        if (stream->device->mic_mute) memset(buffer, 0, bytes);
        pthread_mutex_unlock(&stream->device->lock);
    }
    pthread_mutex_unlock(&stream->lock);
    return result ? (result < 0 ? result : -EIO) : (ssize_t)bytes;
}

static uint32_t output_latency(const struct audio_stream_out *api)
{
    const struct watch_stream *stream = (const struct watch_stream *)api;
    return stream->config.rate ? 1000ULL * stream->config.period_size *
            stream->config.period_count / stream->config.rate : 0;
}

static int output_volume(struct audio_stream_out *api, float left, float right)
{
    (void)api; (void)left; (void)right;
    return -ENOSYS; /* AudioFlinger applies software gain. */
}

static int playback_position(const struct audio_stream_out *api, uint64_t *frames,
                             struct timespec *timestamp, bool since_standby)
{
    struct watch_stream *stream = (struct watch_stream *)api;
    unsigned int available;
    pthread_mutex_lock(&stream->lock);
    int result = stream->pcm ? pcm_get_htimestamp(stream->pcm, &available, timestamp) : -ENODATA;
    if (!result) {
        const unsigned int size = pcm_get_buffer_size(stream->pcm);
        const unsigned int queued = available < size ? size - available : 0;
        const uint64_t written = stream->frames - stream->render_base;
        *frames = written > queued ? written - queued : 0;
        if (!since_standby) *frames += stream->render_base;
    }
    pthread_mutex_unlock(&stream->lock);
    return result;
}

static int output_position(const struct audio_stream_out *api, uint64_t *frames,
                           struct timespec *timestamp)
{
    return playback_position(api, frames, timestamp, false);
}

static int output_render_position(const struct audio_stream_out *api, uint32_t *frames)
{
    uint64_t presented;
    struct timespec timestamp;
    int result = playback_position(api, &presented, &timestamp, true);
    if (!result) *frames = presented;
    return result;
}

static int output_next_timestamp(const struct audio_stream_out *api, int64_t *timestamp)
{
    (void)api; (void)timestamp;
    return -ENOSYS;
}

static int input_gain(struct audio_stream_in *api, float gain)
{
    (void)api; (void)gain;
    return -ENOSYS;
}

static uint32_t input_lost(struct audio_stream_in *api)
{
    (void)api;
    return 0;
}

static int input_position(const struct audio_stream_in *api, int64_t *frames, int64_t *time_ns)
{
    struct watch_stream *stream = (struct watch_stream *)api;
    struct timespec timestamp;
    unsigned int available;
    pthread_mutex_lock(&stream->lock);
    int result = stream->pcm ? pcm_get_htimestamp(stream->pcm, &available, &timestamp) : -ENODATA;
    if (!result) {
        *frames = stream->frames + available;
        *time_ns = (int64_t)timestamp.tv_sec * 1000000000LL + timestamp.tv_nsec;
    }
    pthread_mutex_unlock(&stream->lock);
    return result;
}

static struct watch_stream *new_stream(struct watch_device *device, struct audio_config *config,
                                       bool input)
{
    struct watch_stream *stream = calloc(1, sizeof(*stream));
    if (!stream) return NULL;
    pthread_mutex_init(&stream->lock, NULL);
    stream->device = device;
    stream->input = input;
    if (!config->sample_rate) config->sample_rate = 48000;
    if (!config->channel_mask) config->channel_mask =
            input ? AUDIO_CHANNEL_IN_MONO : AUDIO_CHANNEL_OUT_STEREO;
    config->format = AUDIO_FORMAT_PCM_16_BIT;
    stream->channels = config->channel_mask;
    stream->config = (struct pcm_config){
        .channels = input ? audio_channel_count_from_in_mask(stream->channels) :
                            audio_channel_count_from_out_mask(stream->channels),
        .rate = config->sample_rate, .period_size = 320, .period_count = 4,
        .format = PCM_FORMAT_S16_LE,
    };
    struct audio_stream *common = &stream->api.out.common;
    *common = (struct audio_stream){
        .get_sample_rate = sample_rate, .set_sample_rate = set_sample_rate,
        .get_buffer_size = buffer_size, .get_channels = channel_mask,
        .get_format = sample_format, .set_format = set_format, .standby = stream_standby,
        .dump = stream_dump, .set_parameters = stream_set_parameters,
        .get_device = stream_device, .set_device = stream_set_device,
        .get_parameters = stream_get_parameters,
        .add_audio_effect = stream_effect, .remove_audio_effect = stream_effect,
    };
    return stream;
}

static int open_output(struct audio_hw_device *api, audio_io_handle_t handle,
                       audio_devices_t devices, audio_output_flags_t flags,
                       struct audio_config *config, struct audio_stream_out **result,
                       const char *address)
{
    (void)handle; (void)flags; (void)address;
    struct watch_stream *stream = new_stream((struct watch_device *)api, config, false);
    if (!stream) return -ENOMEM;
    stream->devices = devices;
    stream->api.out.write = output_write;
    stream->api.out.get_latency = output_latency;
    stream->api.out.set_volume = output_volume;
    stream->api.out.get_render_position = output_render_position;
    stream->api.out.get_presentation_position = output_position;
    stream->api.out.get_next_write_timestamp = output_next_timestamp;
    *result = &stream->api.out;
    return 0;
}

static int open_input(struct audio_hw_device *api, audio_io_handle_t handle,
                      audio_devices_t devices, struct audio_config *config,
                      struct audio_stream_in **result, audio_input_flags_t flags,
                      const char *address, audio_source_t source)
{
    (void)handle; (void)flags; (void)address; (void)source;
    struct watch_stream *stream = new_stream((struct watch_device *)api, config, true);
    if (!stream) return -ENOMEM;
    stream->devices = devices;
    stream->api.in.read = input_read;
    stream->api.in.set_gain = input_gain;
    stream->api.in.get_input_frames_lost = input_lost;
    stream->api.in.get_capture_position = input_position;
    *result = &stream->api.in;
    return 0;
}

static void close_stream(struct watch_stream *stream)
{
    stream_standby(&stream->api.out.common);
    pthread_mutex_destroy(&stream->lock);
    free(stream);
}

static void close_output(struct audio_hw_device *api, struct audio_stream_out *stream)
{
    (void)api; close_stream((struct watch_stream *)stream);
}
static void close_input(struct audio_hw_device *api, struct audio_stream_in *stream)
{
    (void)api; close_stream((struct watch_stream *)stream);
}
static int device_init(const struct audio_hw_device *api) { (void)api; return 0; }
static int device_mode(struct audio_hw_device *api, audio_mode_t mode)
{
    (void)api; (void)mode; return 0;
}
static int device_voice_volume(struct audio_hw_device *api, float volume)
{
    (void)api; (void)volume; return -ENOSYS;
}
static int device_master_volume(struct audio_hw_device *api, float volume)
{
    (void)api; (void)volume; return -ENOSYS;
}
static int device_set_mute(struct audio_hw_device *api, bool muted)
{
    struct watch_device *device = (struct watch_device *)api;
    pthread_mutex_lock(&device->lock);
    device->mic_mute = muted;
    pthread_mutex_unlock(&device->lock);
    return 0;
}
static int device_get_mute(const struct audio_hw_device *api, bool *muted)
{
    struct watch_device *device = (struct watch_device *)api;
    pthread_mutex_lock(&device->lock);
    *muted = device->mic_mute;
    pthread_mutex_unlock(&device->lock);
    return 0;
}
static int device_set_parameters(struct audio_hw_device *api, const char *parameters)
{
    (void)api; (void)parameters; return 0;
}
static char *device_get_parameters(const struct audio_hw_device *api, const char *keys)
{
    (void)api; (void)keys; return strdup("");
}
static size_t input_buffer_size(const struct audio_hw_device *api, const struct audio_config *config)
{
    (void)api;
    return 320 * sizeof(int16_t) * (config->channel_mask ?
            audio_channel_count_from_in_mask(config->channel_mask) : 1);
}
static int device_dump(const struct audio_hw_device *api, int fd)
{
    (void)api;
    dprintf(fd, "UWS6152 standard ALSA PCM primary; hardware route owned by kernel\n");
    return 0;
}
static int device_close(struct hw_device_t *api)
{
    struct watch_device *device = (struct watch_device *)api;
    pthread_mutex_destroy(&device->lock);
    free(device);
    return 0;
}
static int module_open(const struct hw_module_t *module, const char *name,
                       struct hw_device_t **result)
{
    if (strcmp(name, AUDIO_HARDWARE_INTERFACE)) return -EINVAL;
    struct watch_device *device = calloc(1, sizeof(*device));
    if (!device) return -ENOMEM;
    pthread_mutex_init(&device->lock, NULL);
    device->hw = (struct audio_hw_device){
        .common = {.tag = HARDWARE_DEVICE_TAG, .version = AUDIO_DEVICE_API_VERSION_2_0,
                   .module = (struct hw_module_t *)module, .close = device_close},
        .init_check = device_init, .set_voice_volume = device_voice_volume,
        .set_master_volume = device_master_volume, .set_mode = device_mode,
        .set_mic_mute = device_set_mute, .get_mic_mute = device_get_mute,
        .set_parameters = device_set_parameters, .get_parameters = device_get_parameters,
        .get_input_buffer_size = input_buffer_size,
        .open_output_stream = open_output, .close_output_stream = close_output,
        .open_input_stream = open_input, .close_input_stream = close_input, .dump = device_dump,
    };
    *result = &device->hw.common;
    return 0;
}
static struct hw_module_methods_t methods = {.open = module_open};
__attribute__((visibility("default"))) struct audio_module HAL_MODULE_INFO_SYM = {
    .common = {.tag = HARDWARE_MODULE_TAG, .module_api_version = AUDIO_MODULE_API_VERSION_0_1,
               .hal_api_version = HARDWARE_HAL_API_VERSION, .id = AUDIO_HARDWARE_MODULE_ID,
               .name = "UWS6152 standard ALSA audio", .author = "UWS6152 port",
               .methods = &methods},
};
