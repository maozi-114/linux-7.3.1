// SPDX-License-Identifier: Apache-2.0
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sound/asound.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

/* Query the real kernel ALSA API without starting playback or capture. */
int main(void)
{
    DIR *directory = opendir("/dev/snd");
    struct dirent *entry;
    unsigned int endpoints = 0;
    int errors = 0;

    if (!directory) {
        fprintf(stderr, "/dev/snd: %s\n", strerror(errno));
        return 2;
    }
    while ((entry = readdir(directory))) {
        struct snd_pcm_info info = {0};
        struct snd_pcm_hw_params params = {0};
        unsigned int card, device;
        char direction, path[300];
        int consumed = 0, fd;

        if (sscanf(entry->d_name, "pcmC%uD%u%c%n", &card, &device,
                   &direction, &consumed) != 3 || entry->d_name[consumed] ||
            (direction != 'p' && direction != 'c'))
            continue;
        ++endpoints;
        snprintf(path, sizeof(path), "/dev/snd/%s", entry->d_name);
        fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            fprintf(stderr, "%s: %s\n", path, strerror(errno));
            ++errors;
            continue;
        }
        if (ioctl(fd, SNDRV_PCM_IOCTL_INFO, &info)) {
            fprintf(stderr, "%s: PCM_INFO: %s\n", path, strerror(errno));
            ++errors;
            close(fd);
            continue;
        }
        printf("%s id=%.64s name=%.80s\n", path, info.id, info.name);
        for (unsigned int i = 0; i < sizeof(params.masks) / sizeof(params.masks[0]); ++i)
            for (unsigned int j = 0; j < sizeof(params.masks[i].bits) /
                                          sizeof(params.masks[i].bits[0]); ++j)
                params.masks[i].bits[j] = UINT_MAX;
        for (unsigned int i = 0; i < sizeof(params.intervals) /
                                      sizeof(params.intervals[0]); ++i)
            params.intervals[i].max = UINT_MAX;
        params.rmask = UINT_MAX;
        params.info = UINT_MAX;
        if (ioctl(fd, SNDRV_PCM_IOCTL_HW_REFINE, &params)) {
            fprintf(stderr, "%s: HW_REFINE: %s\n", path, strerror(errno));
            ++errors;
        } else {
            const struct snd_interval *rate = &params.intervals[
                    SNDRV_PCM_HW_PARAM_RATE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
            const struct snd_interval *channels = &params.intervals[
                    SNDRV_PCM_HW_PARAM_CHANNELS - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
            printf("  rates=%u..%u channels=%u..%u info=%#x\n",
                   rate->min, rate->max, channels->min, channels->max, params.info);
        }
        close(fd);
    }
    closedir(directory);
    printf("PCM endpoints=%u errors=%d\n", endpoints, errors);
    return errors ? 1 : (endpoints ? 0 : 2);
}
