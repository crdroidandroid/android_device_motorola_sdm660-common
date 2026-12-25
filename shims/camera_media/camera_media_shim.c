/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 *
 * Make the camera HAL wait for the device nodes of the sensors it probes.
 *
 * The provider probes the sensors itself, through msm_sensor_init. Each
 * probed sensor registers a media and a video device in the kernel, and
 * right after the probe libmmcamera_interface.so counts the cameras by
 * opening /dev/media0, /dev/media1, ... until one is missing. The nodes in
 * /dev are made by ueventd, asynchronously: when it lags behind, as on the
 * first boot after a data wipe, the scan stops early, the HAL reports no
 * cameras and nothing counts them again until the provider restarts.
 *
 * extract-files.py renames the __wrap___open_2 import of the library (the
 * libhal_dbg wrapper of __open_2) to camshim___open2. When /dev/mediaN or
 * /dev/videoN is missing but the kernel has registered the device, it waits
 * for ueventd to make the node, up to WAIT_MS.
 */
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include <android/log.h>

#define TAG "camera_media_shim"
#define WAIT_MS 3000
#define STEP_MS 10

int __open_2(const char* path, int flags);

typedef int (*open_2_t)(const char*, int);

static int real_open_2(const char* path, int flags) {
    static open_2_t wrap;

    if (!wrap) {
        wrap = (open_2_t)dlsym(RTLD_DEFAULT, "__wrap___open_2");
        if (!wrap) wrap = __open_2;
    }
    return wrap(path, flags);
}

/* The sysfs entry of a /dev/mediaN or /dev/videoN node, if it is one. */
static int sysfs_entry(const char* path, char* buf, size_t len) {
    unsigned int n;
    char end;

    if (sscanf(path, "/dev/media%u%c", &n, &end) == 1) {
        snprintf(buf, len, "/sys/bus/media/devices/media%u", n);
        return 1;
    }
    if (sscanf(path, "/dev/video%u%c", &n, &end) == 1) {
        snprintf(buf, len, "/sys/class/video4linux/video%u", n);
        return 1;
    }
    return 0;
}

int camshim___open2(const char* path, int flags) {
    char entry[64];
    struct stat st;
    int fd, waited;

    fd = real_open_2(path, flags);
    if (fd >= 0 || errno != ENOENT || !sysfs_entry(path, entry, sizeof(entry)))
        return fd;
    if (lstat(entry, &st)) {
        errno = ENOENT;
        return -1;
    }

    for (waited = 0; waited < WAIT_MS; waited += STEP_MS) {
        usleep(STEP_MS * 1000);
        fd = real_open_2(path, flags);
        if (fd >= 0 || errno != ENOENT) {
            __android_log_print(ANDROID_LOG_INFO, TAG, "%s appeared after %d ms", path,
                                waited + STEP_MS);
            return fd;
        }
    }
    __android_log_print(ANDROID_LOG_ERROR, TAG, "%s is registered but was not made in %d ms",
                        path, WAIT_MS);
    errno = ENOENT;
    return -1;
}
