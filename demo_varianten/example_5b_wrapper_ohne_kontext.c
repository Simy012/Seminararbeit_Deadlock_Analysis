// SIMULATION: Was eine kontext-INsensitive Analyse aus example_5_lock_wrapper.c macht.
//
// Ohne Places gibt es fuer den Parameter m von vlc_mutex_lock nur EINEN abstrakten Wert
// fuer alle Aufrufstellen. Jede Aufrufstelle wirkt wie eine Zuweisung an dieselbe
// Variable:  m = &a;  ...  m = &b;   =>  vs(L, m) = {a, b}
//
// Das bilden wir hier nach: Der Wrapper-Parameter wird durch eine Variable pro Thread
// ersetzt, der beide Aufrufstellen zugewiesen werden (pro Thread, damit das reale
// Programm keinen Data Race hat und weiterhin deadlockfrei ist).
// Mit --flow-insensitive-value-set-analysis vergisst die Analyse die Reihenfolge der
// Zuweisungen, genau wie eine kontext-insensitive Analyse die Aufrufstellen vermischt.
//
// Folge (pro Worker):
//   1. Lock:   May-Lockset {}      -> keine Kante, danach {a, b}
//   2. Lock:   May-Lockset {a, b}  -> Kanten a -> b UND b -> a
//   => Zyklus a -> b -> a zwischen worker1 und worker2  =>  FALSE POSITIVE
#include <pthread.h>

pthread_mutex_t a = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t b = PTHREAD_MUTEX_INITIALIZER;

pthread_mutex_t *m_w1;                // "der" Parameter m, gesehen aus worker1
pthread_mutex_t *m_w2;                // "der" Parameter m, gesehen aus worker2

static void *worker1(void *arg)
{
    m_w1 = &a; pthread_mutex_lock(m_w1);      // entspricht vlc_mutex_lock(&a)
    m_w1 = &b; pthread_mutex_lock(m_w1);      // entspricht vlc_mutex_lock(&b)
    m_w1 = &b; pthread_mutex_unlock(m_w1);
    m_w1 = &a; pthread_mutex_unlock(m_w1);
    return NULL;
}

static void *worker2(void *arg)
{
    m_w2 = &a; pthread_mutex_lock(m_w2);
    m_w2 = &b; pthread_mutex_lock(m_w2);
    m_w2 = &b; pthread_mutex_unlock(m_w2);
    m_w2 = &a; pthread_mutex_unlock(m_w2);
    return NULL;
}

int main(void)
{
    pthread_t t1, t2;
    pthread_create(&t1, NULL, worker1, NULL);
    pthread_create(&t2, NULL, worker2, NULL);
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);
    return 0;
}
