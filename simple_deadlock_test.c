#include <stdio.h>
#include <pthread.h>
#include <unistd.h>

pthread_mutex_t mutex1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex2 = PTHREAD_MUTEX_INITIALIZER;


// Thread function that locks mutex1 and then tries to lock mutex2
void* thread1(void* arg) {
    pthread_mutex_lock(&mutex1);
    pthread_mutex_lock(&mutex2);

    pthread_mutex_unlock(&mutex2);
    pthread_mutex_unlock(&mutex1);

    return NULL;
}



int main() {
    pthread_t t1;

    // Create a thread that will lock mutex1 and then try to lock mutex2
    pthread_create(&t1, NULL, thread1, NULL);

    
    // Main thread locks mutex2 and then tries to lock mutex1, leading to a potential deadlock
    pthread_mutex_lock(&mutex2);
    pthread_mutex_lock(&mutex1);

    pthread_mutex_unlock(&mutex1);
    pthread_mutex_unlock(&mutex2);


    // Wait for the thread to finish
    pthread_join(t1, NULL);

    // Clean up mutexes
    pthread_mutex_destroy(&mutex1);
    pthread_mutex_destroy(&mutex2);

    return 0;
}
