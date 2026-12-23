/* Switch: controller rumble straight through libnx HID vibration. SDL's rumble on the Switch did not reach the
 * Joy-Con or Pro Controller, so scePadSetVibration did nothing. Player 1 also drives the handheld Joy-Con. */
#include <switch.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "nx_rumble.h"

#define STYLES 5
static const u32 style_tags[STYLES] = {HidNpadStyleTag_NpadFullKey, HidNpadStyleTag_NpadHandheld,
                                       HidNpadStyleTag_NpadJoyDual, HidNpadStyleTag_NpadJoyLeft,
                                       HidNpadStyleTag_NpadJoyRight};
typedef struct {
    HidVibrationDeviceHandle handles[2];
    int count; /* 0: not set up yet */
    u64 retry; /* tick of the next try after a failure */
} Devices;
static Devices devices[9][STYLES];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int logged, failures;

/* 1 when a controller of this id took the values. */
static int send(HidNpadIdType id, float low, float high) {
    const u32 style = hidGetNpadStyleSet(id);
    const int index = id == HidNpadIdType_Handheld ? 8 : (int)id;
    for (int s = 0; s < STYLES; ++s) {
        if (!(style & style_tags[s])) continue;
        Devices *d = &devices[index][s];
        if (d->count == 0) {
            const int n = (style_tags[s] == HidNpadStyleTag_NpadJoyLeft || style_tags[s] == HidNpadStyleTag_NpadJoyRight) ? 1 : 2;
            const u64 now = armGetSystemTick();
            if (now < d->retry) continue;
            const Result rc = hidInitializeVibrationDevices(d->handles, n, id, (HidNpadStyleTag)style_tags[s]);
            if (R_SUCCEEDED(rc)) d->count = n;
            else {
                d->retry = now + armGetSystemTickFreq() * 2;
                if (failures < 8) {
                    ++failures;
                    printf("Rumble: player %d style %#x setup failed rc=%#x\n", index + 1, style_tags[s], rc);
                }
            }
        }
        if (d->count <= 0) continue;
        HidVibrationValue v[2];
        for (int k = 0; k < 2; ++k) {
            v[k].amp_low = low;
            v[k].freq_low = 160.0f;
            v[k].amp_high = high;
            v[k].freq_high = 320.0f;
        }
        const Result rc = hidSendVibrationValues(d->handles, v, d->count);
        if (logged < 4 && (low > 0 || high > 0)) {
            ++logged;
            printf("Rumble: player %d style %#x low %.2f high %.2f rc=%#x\n", index + 1, style_tags[s], low, high, rc);
        }
        return R_SUCCEEDED(rc);
    }
    return 0;
}

void nx_rumble(int player, unsigned char large, unsigned char small) {
    if (player < 0 || player > 7) return;
    /* The PS4's large motor is the low rumble, the small one the high buzz. */
    const float low = large / 255.0f, high = small / 255.0f;
    pthread_mutex_lock(&lock);
    int sent = send((HidNpadIdType)player, low, high);
    if (player == 0) sent |= send(HidNpadIdType_Handheld, low, high);
    static int missed;
    if (!sent && (low > 0 || high > 0) && missed < 4) {
        ++missed;
        printf("Rumble: player %d: no controller took it (styles %#x, handheld %#x)\n", player + 1,
               hidGetNpadStyleSet((HidNpadIdType)player), hidGetNpadStyleSet(HidNpadIdType_Handheld));
    }
    pthread_mutex_unlock(&lock);
}

static void *test_pulse(void *arg) {
    (void)arg;
    bool permitted = false;
    const Result rc = hidIsVibrationPermitted(&permitted);
    printf("Rumble: test pulse (system vibration %s, rc=%#x)\n", permitted ? "on" : "off", rc);
    nx_rumble(0, 200, 120);
    usleep(400000);
    nx_rumble(0, 0, 0);
    return NULL;
}
void nx_rumble_test(void) {
    pthread_t t;
    if (!pthread_create(&t, NULL, test_pulse, NULL)) pthread_detach(t);
}
