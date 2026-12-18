#include <pthread.h>
#include <pthread/qos.h>
#include <stdio.h>
#include <stdint.h>
#include <time.h>
static double now(void){struct timespec t; clock_gettime(CLOCK_MONOTONIC_RAW,&t); return t.tv_sec+t.tv_nsec*1e-9;}
static int hist[64]; static double tsum[64]; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static void *run(void *arg) {
    qos_class_t q = (qos_class_t)(intptr_t)arg;
    pthread_set_qos_class_self_np(q, 0);
    int h[64]={0}; double ts[64]={0};
    volatile double x = 0;
    for (int i = 0; i < 40000; ++i) {
        double t0 = now();
        for (int k = 0; k < 20000; ++k) x += k;
        double dt = now() - t0;
        size_t c = 0; pthread_cpu_number_np(&c); if (c < 64) { h[c]++; ts[c] += dt; }
    }
    pthread_mutex_lock(&mu); for (int c=0;c<64;++c){hist[c]+=h[c]; tsum[c]+=ts[c];} pthread_mutex_unlock(&mu);
    return 0;
}
int main(void) {
    pthread_t t[18];
    for (int i = 0; i < 14; ++i) pthread_create(&t[i], 0, run, (void *)(intptr_t)QOS_CLASS_USER_INTERACTIVE);
    for (int i = 14; i < 18; ++i) pthread_create(&t[i], 0, run, (void *)(intptr_t)QOS_CLASS_BACKGROUND);
    for (int i = 0; i < 18; ++i) pthread_join(t[i], 0);
    for (int c = 0; c < 64; ++c) if (hist[c]) printf("cpu%d samples=%d mean_us=%.2f\n", c, hist[c], 1e6*tsum[c]/hist[c]);
}
