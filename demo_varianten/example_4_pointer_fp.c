// False Positive durch Pointer-Ungenauigkeit.
// Real deadlockfrei: Kein Thread haelt jemals zwei Locks gleichzeitig.
// Gemessen (Branch rebased-deadlock-analysis, abc1c23):
//   mit --flow-insensitive-value-set-analysis: cycles 91, potential deadlocks 1 (False Positive)
//   ohne Option (Default, flow-sensitiv):      cycles 0,  potential deadlocks 0
// Grund: flow-insensitiv gilt vs(p) = {m1, m2} an jeder Stelle.
//   lock(p)   -> May-Lockset {m1, m2}
//   unlock(p) -> nicht eindeutig -> May-Lockset bleibt {m1, m2}
//   lock(p)   -> Kanten m1 -> m2 und m2 -> m1 (in beiden Threads)
// Ohne die Option (Default im Branch: flow-sensitive Pointer-Analyse)
// ist p an jeder Stelle eindeutig -> kein Alarm.
#include <pthread.h>

pthread_mutex_t m1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t m2 = PTHREAD_MUTEX_INITIALIZER;

static void *worker12(void *arg)
{
    pthread_mutex_t *p;

    p = &m1;
    pthread_mutex_lock(p);
    pthread_mutex_unlock(p);

    p = &m2;
    pthread_mutex_lock(p);
    pthread_mutex_unlock(p);
    return NULL;
}

static void *worker21(void *arg)
{
    pthread_mutex_t *q;

    q = &m2;
    pthread_mutex_lock(q);
    pthread_mutex_unlock(q);

    q = &m1;
    pthread_mutex_lock(q);
    pthread_mutex_unlock(q);
    return NULL;
}

int main(void)
{
    pthread_t t1, t2;
    pthread_create(&t1, NULL, worker12, NULL);
    pthread_create(&t2, NULL, worker21, NULL);
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);
    return 0;
}
