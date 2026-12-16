// Variante von Beispiel 1: join und Locks haengen an derselben Bedingung.
// Real deadlockfrei: Die Locks in main laufen nur, wenn vorher gejoint wurde.
// Gemessen (Branch rebased-deadlock-analysis, abc1c23): cycles 1, non-concurrency checks 1, potential deadlocks 1
// Grund: Die Analyse ist pfad-insensitiv. In der ICFA gibt es den Pfad
//        create -> [!seq] -> [seq] -> lock(...), auf dem kein join liegt.
//        -> join dominiert die Lock-Stelle nicht -> False Positive.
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

int main(int argc, char **argv)
{
    pthread_t tid;
    int seq = (argc > 1);             // zur Compile-Zeit unbekannt

    pthread_create(&tid, NULL, thread1, NULL);

    if (seq)
        pthread_join(tid, NULL);

    if (seq) {
        pthread_mutex_lock(&mutex2);
        pthread_mutex_lock(&mutex1);
        pthread_mutex_unlock(&mutex1);
        pthread_mutex_unlock(&mutex2);
    }

    if (!seq)
        pthread_join(tid, NULL);
    return 0;
}
