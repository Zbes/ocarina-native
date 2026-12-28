// Included once by the NVN interface, after the replay mutex declaration.
// Vulkan takes program snapshots by value, pins textures under g_pin_mu and
// uses a separate lock for performance hints. Capturing the next job need not
// wait for an older job's Vulkan commands, uploads or present to finish.
// Serialize capture with other submitters and publication of guest programs.
// The worker still serializes backend state, queue teardown and job cleanup
// under g_sub_mu. No path from replay takes the capture mutex.
#pragma once
#include <pthread.h>

#if DM_ANDROID
static pthread_mutex_t g_nvn_capture_mu = PTHREAD_MUTEX_INITIALIZER;
#else
// Backends retaining compiled shaders during capture need the replay lock.
#define g_nvn_capture_mu g_sub_mu
#endif
