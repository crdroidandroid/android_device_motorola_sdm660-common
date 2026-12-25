/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 *
 * Fix the PDAF worker threads of libS5k2l7Pdaf.so.
 *
 * PAF_PDLSC_core::Generate_GainTable_Lib() starts its workers with
 * pthread_create(&tid, &attr_interpolate, ...), where attr_interpolate is
 * a global pthread_attr_t that is never passed to pthread_attr_init().
 * Being zeroed, it asks bionic for a 0-byte stack with no guard page: the
 * thread runs on the few hundred bytes left below its TLS and writes into
 * whatever is mapped under it. When that is a read-only library page the
 * camera provider dies with SEGV_ACCERR, with SIGSEGV blocked and no
 * tombstone; otherwise it silently corrupts that memory.
 *
 * extract-files.py renames the pthread_create import of the library to
 * camshim_create. A zeroed attribute is replaced by a default one (default
 * stack and guard page) that keeps the detach state.
 */
#include <pthread.h>

#include <android/log.h>

#define TAG "camera_pdaf_shim"

int camshim_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*),
                   void* arg) {
    pthread_attr_t fixed;
    size_t size = 0;
    void* base = NULL;
    int detach = PTHREAD_CREATE_JOINABLE;
    int ret;

    if (!attr) return pthread_create(thread, attr, start, arg);

    pthread_attr_getstack(attr, &base, &size);
    if (base || size) return pthread_create(thread, attr, start, arg);

    pthread_attr_getdetachstate(attr, &detach);
    pthread_attr_init(&fixed);
    pthread_attr_setdetachstate(&fixed, detach);
    ret = pthread_create(thread, &fixed, start, arg);
    pthread_attr_destroy(&fixed);

    __android_log_print(ANDROID_LOG_DEBUG, TAG, "uninitialized pthread_attr_t replaced, ret %d",
                        ret);
    return ret;
}
