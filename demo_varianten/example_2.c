#include <pthread.h>

pthread_mutex_t l1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l2 = PTHREAD_MUTEX_INITIALIZER;

static void *thread_l1_l2(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&l1);
    pthread_mutex_lock(&l2);

    pthread_mutex_unlock(&l2);
    pthread_mutex_unlock(&l1);
    return NULL;
}

static void *thread_l1(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&l1);
    pthread_mutex_unlock(&l1);
    return NULL;
}

int main(void)
{
    pthread_t tid1, tid2;

    pthread_create(&tid1, NULL, thread_l1_l2, NULL);
    pthread_mutex_lock(&l2);
    pthread_create(&tid2, NULL, thread_l1, NULL);

    pthread_join(tid2, NULL);

    pthread_mutex_unlock(&l2);
    pthread_join(tid1, NULL);
    return 0;
}