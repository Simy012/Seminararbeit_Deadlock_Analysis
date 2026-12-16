// Variante von Beispiel 1: pthread_join steht VOR den Locks in main.
// Gemessen (Branch rebased-deadlock-analysis, abc1c23): cycles 1, non-concurrency checks 1, potential deadlocks 0
// Grund: join(tid) liegt auf allen Pfaden von create(tid) zu lock(mutex1)
//        (Dominator) -> die Stellen sind nicht nebenlaeufig -> Zyklus verworfen.
#include <pthread.h>

pthread_mutex_t mutex1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex2 = PTHREAD_MUTEX_INITIALIZER;

static void *thread1(void *arg)
{
    pthread_mutex_lock(&mutex1);
    pthread_mutex_lock(&mutex2);
    pthread_mutex_unlock(&mutex2);
    pthread_mutex_unlock(&mutex1);
    return NULL;
}

int main(void)
{
    pthread_t tid;
    pthread_create(&tid, NULL, thread1, NULL);

    pthread_join(tid, NULL);          // <-- vorgezogen

    pthread_mutex_lock(&mutex2);
    pthread_mutex_lock(&mutex1);
    pthread_mutex_unlock(&mutex1);
    pthread_mutex_unlock(&mutex2);
    return 0;
}
