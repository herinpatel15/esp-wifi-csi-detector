#include "csi_features.h"

#include <math.h>
#include <string.h>

void csi_window_init(csi_window_t *w)
{
    memset(w, 0, sizeof(*w));
}

bool csi_window_push(csi_window_t *w, const uint8_t *amp, int n_sub, float rssi)
{
    if (n_sub > CSI_MAX_SUB) n_sub = CSI_MAX_SUB;
    if (n_sub <= 0) return false;

    if (n_sub != w->n_sub) {          /* subcarrier count changed: start over */
        csi_window_init(w);
        w->n_sub = n_sub;
    }

    memcpy(w->amp[w->head], amp, (size_t)n_sub);
    w->rssi[w->head] = rssi;
    w->head = (w->head + 1) % CSI_WIN;          /* ring buffer: overwrite the oldest row */
    if (w->count < CSI_WIN) w->count++;
    w->since_emit++;

    if (w->count >= CSI_WIN && w->since_emit >= CSI_HOP) {
        w->since_emit = 0;
        return true;                            /* a window is ready */
    }
    return false;
}

/*
 * Features (must stay identical to window_features() in tools/csi_common.py):
 *   0 mean_std  1 max_std  2 mean_absdiff  3 total_std  4 cv  5 rssi_std  6 mean_decorr
 *   7 motion_var   variance of the per-packet-pair motion
 *   8 absdiff_p90  90th percentile of the per-packet-pair motion
 * Unused subcarriers (0 in every packet) are skipped, and every packet is scaled so its average equals
 * the window average, which removes the packet-to-packet gain noise.
 * The big arrays are static (not on the stack); this function is not re-entrant.
 */
void csi_extract_features(const csi_window_t *w, float out[CSI_NFEAT])
{
    const int W = CSI_WIN;

    static const uint8_t *row[CSI_WIN];
    static float pm[CSI_WIN];       /* raw average of each packet over the active subcarriers */
    static float sc[CSI_WIN];       /* scale that equalises each packet                         */
    static float nm[CSI_WIN];       /* average of each scaled packet                            */
    static float dm[CSI_WIN - 1];   /* motion between neighbouring packets                      */
    float col_mean[CSI_MAX_SUB];
    float col_std[CSI_MAX_SUB];
    int act[CSI_MAX_SUB];
    int S = 0;

    for (int i = 0; i < CSI_NFEAT; i++) out[i] = 0.f;

    /* Oldest row is at head when the buffer is full. */
    for (int t = 0; t < W; t++) row[t] = w->amp[(w->head + t) % CSI_WIN];

    for (int k = 0; k < w->n_sub; k++) {          /* active = not 0 in every packet */
        int any = 0;
        for (int t = 0; t < W && !any; t++) any = row[t][k] != 0;
        if (any) act[S++] = k;
    }
    if (S == 0) return;

    float level = 0.f;
    for (int t = 0; t < W; t++) {
        float s = 0.f;
        for (int j = 0; j < S; j++) s += row[t][act[j]];
        pm[t] = s / (float)S;
        level += pm[t];
    }
    level /= (float)W;
    for (int t = 0; t < W; t++) sc[t] = pm[t] > 1e-6f ? level / pm[t] : 1.f;

#define V(t, j) ((float)row[t][act[j]] * sc[t])

    for (int t = 0; t < W; t++) {
        float s = 0.f;
        for (int j = 0; j < S; j++) s += V(t, j);
        nm[t] = s / (float)S;
    }
    for (int j = 0; j < S; j++) {
        float s = 0.f;
        for (int t = 0; t < W; t++) s += V(t, j);
        col_mean[j] = s / (float)W;
    }
    for (int j = 0; j < S; j++) {
        float s = 0.f;
        for (int t = 0; t < W; t++) {
            float d = V(t, j) - col_mean[j];
            s += d * d;
        }
        col_std[j] = sqrtf(s / (float)W);
    }

    float mean_std = 0.f, max_std = 0.f, cm = 0.f;
    for (int j = 0; j < S; j++) {
        mean_std += col_std[j];
        cm       += col_mean[j];
        if (col_std[j] > max_std) max_std = col_std[j];
    }
    mean_std /= (float)S;
    cm       /= (float)S;

    const int N = W - 1;
    float dsum = 0.f;
    for (int t = 1; t < W; t++) {
        float s = 0.f;
        for (int j = 0; j < S; j++) s += fabsf(V(t, j) - V(t - 1, j));
        dm[t - 1] = s / (float)S;
        dsum += dm[t - 1];
    }
    float absdiff = dsum / (float)N;

    float pmm = 0.f;                               /* total_std: spread of the raw packet average */
    for (int t = 0; t < W; t++) pmm += pm[t];
    pmm /= (float)W;
    float pv = 0.f;
    for (int t = 0; t < W; t++) { float d = pm[t] - pmm; pv += d * d; }
    float total_std = sqrtf(pv / (float)W);

    float rm = 0.f;
    for (int t = 0; t < W; t++) rm += w->rssi[(w->head + t) % CSI_WIN];
    rm /= (float)W;
    float rv = 0.f;
    for (int t = 0; t < W; t++) {
        float d = w->rssi[(w->head + t) % CSI_WIN] - rm;
        rv += d * d;
    }
    float rssi_std = sqrtf(rv / (float)W);

    float decorr = 0.f;
    for (int t = 1; t < W; t++) {
        float ma = nm[t], mb = nm[t - 1];
        float cov = 0.f, va = 0.f, vb = 0.f;
        for (int j = 0; j < S; j++) {
            float a = V(t, j) - ma;
            float b = V(t - 1, j) - mb;
            cov += a * b;
            va  += a * a;
            vb  += b * b;
        }
        float corr = 1.f;
        if (va > 1e-9f && vb > 1e-9f) corr = cov / sqrtf(va * vb);
        decorr += 1.f - corr;
    }
    decorr /= (float)N;

    float dmean = dsum / (float)N;
    float dvar = 0.f;
    for (int i = 0; i < N; i++) { float e = dm[i] - dmean; dvar += e * e; }
    dvar /= (float)N;

    for (int i = 1; i < N; i++) {                  /* insertion sort, then 90th percentile */
        float v = dm[i];
        int j = i - 1;
        while (j >= 0 && dm[j] > v) { dm[j + 1] = dm[j]; j--; }
        dm[j + 1] = v;
    }
    float pos = 0.9f * (float)(N - 1);
    int lo = (int)pos;
    float frac = pos - (float)lo;
    float p90 = (lo + 1 < N) ? dm[lo] + frac * (dm[lo + 1] - dm[lo]) : dm[lo];

#undef V

    out[0] = mean_std;
    out[1] = max_std;
    out[2] = absdiff;
    out[3] = total_std;
    out[4] = mean_std / (cm + 1e-6f);
    out[5] = rssi_std;
    out[6] = decorr;
    out[7] = dvar;
    out[8] = p90;
}

int csi_predict(const float feat[CSI_NFEAT], float probs[MODEL_NCLASS])
{
    float x[CSI_NFEAT];
    for (int i = 0; i < CSI_NFEAT; i++)
        x[i] = (feat[i] - MODEL_MEAN[i]) / MODEL_STD[i];      /* same scaling as training */

    float h[MODEL_HIDDEN];
    for (int j = 0; j < MODEL_HIDDEN; j++) {                    /* hidden layer with ReLU */
        float s = MODEL_B1[j];
        for (int i = 0; i < CSI_NFEAT; i++) s += MODEL_W1[j][i] * x[i];
        h[j] = s > 0.f ? s : 0.f;
    }

    float o[MODEL_NCLASS];
    float omax = -1e30f;
    for (int k = 0; k < MODEL_NCLASS; k++) {                    /* output layer */
        float s = MODEL_B2[k];
        for (int j = 0; j < MODEL_HIDDEN; j++) s += MODEL_W2[k][j] * h[j];
        o[k] = s;
        if (s > omax) omax = s;
    }

    float sum = 0.f;                                            /* softmax -> probabilities */
    for (int k = 0; k < MODEL_NCLASS; k++) { probs[k] = expf(o[k] - omax); sum += probs[k]; }
    int best = 0;
    for (int k = 0; k < MODEL_NCLASS; k++) {
        probs[k] /= sum;
        if (probs[k] > probs[best]) best = k;
    }
    return best;
}

