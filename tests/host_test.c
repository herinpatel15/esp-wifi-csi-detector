#include <stdio.h>
#include <stdlib.h>
#include "csi_features.h"

static csi_window_t w;

int main(void)
{
    int n_sub;
    if (scanf("%d", &n_sub) != 1) return 1;       /* first number: subcarriers per packet */
    csi_window_init(&w);
    for (;;) {
        float rssi;
        uint8_t amp[CSI_MAX_SUB];
        if (scanf("%f", &rssi) != 1) break;       /* then one packet per line: rssi, amplitudes */
        for (int i = 0; i < n_sub; i++) {
            int v;
            if (scanf("%d", &v) != 1) return 2;
            amp[i] = (uint8_t)v;
        }
        if (csi_window_push(&w, amp, n_sub, rssi)) {
            float f[CSI_NFEAT], p[MODEL_NCLASS];
            csi_extract_features(&w, f);
            csi_predict(f, p);
            printf("F");
            for (int i = 0; i < CSI_NFEAT; i++) printf(" %.7g", f[i]);
            printf(" P");
            for (int k = 0; k < MODEL_NCLASS; k++) printf(" %.7g", p[k]);
            printf("\n");
        }
    }
    return 0;
}
