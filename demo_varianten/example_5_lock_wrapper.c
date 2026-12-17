// Lock-Wrapper nach dem Vorbild von VLC (Paper, Fig. 1).
// Beide Worker sperren in DERSELBEN Reihenfolge a -> b  =>  kein Deadlock moeglich.
//
// Mit Places (kontextsensitiv) wird jeder Aufruf von vlc_mutex_lock getrennt analysiert:
//   Place (create1, c1, L): vs(m) = {a}      Place (create1, c2, L): vs(m) = {b}
//   Place (create2, c3, L): vs(m) = {a}      Place (create2, c4, L): vs(m) = {b}
//   => einzige Kante a -> b, kein Zyklus.
#include <pthread.h>

typedef pthread_mutex_t vlc_mutex_t;

vlc_mutex_t a = PTHREAD_MUTEX_INITIALIZER;
vlc_mutex_t b = PTHREAD_MUTEX_INITIALIZER;

void vlc_mutex_lock(vlc_mutex_t *m)
{
    pthread_mutex_lock(m);            // Position L: die EINZIGE echte Lock-Stelle
}

void vlc_mutex_unlock(vlc_mutex_t *m)
{
    pthread_mutex_unlock(m);
}

static void *worker1(void *arg)
{
    vlc_mutex_lock(&a);               // Aufrufstelle c1
    vlc_mutex_lock(&b);               // Aufrufstelle c2
    vlc_mutex_unlock(&b);
    vlc_mutex_unlock(&a);
    return NULL;
}

static void *worker2(void *arg)
{
    vlc_mutex_lock(&a);               // Aufrufstelle c3
    vlc_mutex_lock(&b);               // Aufrufstelle c4
    vlc_mutex_unlock(&b);
    vlc_mutex_unlock(&a);
    return NULL;
}

int main(void)
{
    pthread_t t1, t2;
    pthread_create(&t1, NULL, worker1, NULL);   // create1
    pthread_create(&t2, NULL, worker2, NULL);   // create2
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);
    return 0;
}
