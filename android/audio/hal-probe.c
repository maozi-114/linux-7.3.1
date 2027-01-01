// SPDX-License-Identifier: Apache-2.0
/* Exercise the real Android loader and legacy HAL ABI without streaming PCM. */
#include <dlfcn.h>
#include <hardware/audio.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s /path/to/audio.primary.uws6152.so\n", argv[0]);
        return 2;
    }
    void *library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        fprintf(stderr, "dlopen: %s\n", dlerror());
        return 1;
    }
    struct hw_module_t *module = dlsym(library, HAL_MODULE_INFO_SYM_AS_STR);
    if (!module || module->tag != HARDWARE_MODULE_TAG ||
        strcmp(module->id, AUDIO_HARDWARE_MODULE_ID) || !module->methods) {
        fprintf(stderr, "invalid module ABI\n");
        dlclose(library);
        return 1;
    }
    struct hw_device_t *base = NULL;
    int error = module->methods->open(module, AUDIO_HARDWARE_INTERFACE, &base);
    if (error || !base) {
        fprintf(stderr, "module open: %d\n", error);
        dlclose(library);
        return 1;
    }
    struct audio_hw_device *device = (struct audio_hw_device *)base;
    printf("module=%s device_api=%#x\n", module->name, base->version);
    int failures = device->init_check(device) != 0;
    struct audio_config output_config = {.sample_rate = 48000,
            .channel_mask = AUDIO_CHANNEL_OUT_STEREO, .format = AUDIO_FORMAT_PCM_16_BIT};
    struct audio_stream_out *output = NULL;
    error = device->open_output_stream(device, 0, AUDIO_DEVICE_OUT_SPEAKER,
            AUDIO_OUTPUT_FLAG_PRIMARY, &output_config, &output, "");
    if (error || !output) {
        fprintf(stderr, "open output ABI: %d\n", error);
        ++failures;
    } else {
        printf("output rate=%u bytes=%zu format=%#x channels=%#x\n",
                output->common.get_sample_rate(&output->common),
                output->common.get_buffer_size(&output->common),
                output->common.get_format(&output->common),
                output->common.get_channels(&output->common));
        output->common.standby(&output->common);
        device->close_output_stream(device, output);
    }
    struct audio_config input_config = {.sample_rate = 48000,
            .channel_mask = AUDIO_CHANNEL_IN_MONO, .format = AUDIO_FORMAT_PCM_16_BIT};
    struct audio_stream_in *input = NULL;
    error = device->open_input_stream(device, 0, AUDIO_DEVICE_IN_BUILTIN_MIC,
            &input_config, &input, AUDIO_INPUT_FLAG_NONE, "", AUDIO_SOURCE_MIC);
    if (error || !input) {
        fprintf(stderr, "open input ABI: %d\n", error);
        ++failures;
    } else {
        printf("input rate=%u bytes=%zu format=%#x channels=%#x\n",
                input->common.get_sample_rate(&input->common),
                input->common.get_buffer_size(&input->common),
                input->common.get_format(&input->common),
                input->common.get_channels(&input->common));
        input->common.standby(&input->common);
        device->close_input_stream(device, input);
    }
    base->close(base);
    dlclose(library);
    printf("HAL_ABI_%s (PCM not started)\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
