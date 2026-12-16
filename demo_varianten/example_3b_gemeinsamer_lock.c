// Gegenprobe zu Beispiel 3: Beide Worker sperren das Gate l1 SELBST.
// (vgl. Paper, Fig. 4: m2/m3 vertauscht, aber durch m1 geschuetzt)
// Gemessen (Branch rebased-deadlock-analysis, abc1c23): cycles 4, non-concurrency checks 4, potential deadlocks 0
// (das Tool zaehlt den Zyklus l2 <-> l3 mehrfach; alle Kandidaten werden verworfen)
// Grund: Must(T1@lock(l3)) = {l1,l2}, Must(T2@lock(l2)) = {l1,l3}
//        Schnitt = {l1} != {} -> Common Lock -> Zyklus l2 -> l3 -> l2 verworfen.
#include <pthread.h>

pthread_mutex_t l1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l2 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l3 = PTHREAD_MUTEX_INITIALIZER;

static void *thread_l1_l2_l3(void *arg)
{
    pthread_mutex_lock(&l1);
    pthread_mutex_lock(&l2);
    pthread_mutex_lock(&l3);
    pthread_mutex_unlock(&l3);
    pthread_mutex_unlock(&l2);
    pthread_mutex_unlock(&l1);
    return NULL;
}

static void *thread_l1_l3_l2(void *arg)
{
    pthread_mutex_lock(&l1);          // <-- Gate jetzt im Worker selbst
    pthread_mutex_lock(&l3);
    pthread_mutex_lock(&l2);
    pthread_mutex_unlock(&l2);
    pthread_mutex_unlock(&l3);
    pthread_mutex_unlock(&l1);
    return NULL;
}

int main(void)
{
    pthread_t tid1, tid2;
    pthread_create(&tid1, NULL, thread_l1_l2_l3, NULL);
    pthread_create(&tid2, NULL, thread_l1_l3_l2, NULL);
    pthread_join(tid1, NULL);
    pthread_join(tid2, NULL);
    return 0;
}
