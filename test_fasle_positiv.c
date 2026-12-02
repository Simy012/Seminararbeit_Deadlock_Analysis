#include <pthread.h>
pthread_mutex_t l1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l2 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l3 = PTHREAD_MUTEX_INITIALIZER;

// False positive example.

void* thread_l1_l2_l3(void*) {
  pthread_mutex_lock(&l1);
  pthread_mutex_lock(&l2);
  pthread_mutex_lock(&l3);
  pthread_mutex_unlock(&l3);
  pthread_mutex_unlock(&l2);
  pthread_mutex_unlock(&l1);
return NULL;
}

void* thread_l3_l2(void*) {
  pthread_mutex_lock(&l3);
  pthread_mutex_lock(&l2);
  pthread_mutex_unlock(&l2);
  pthread_mutex_unlock(&l3);
return NULL;
}

void false_positive_ex() {
  pthread_t tid1, tid2;
  pthread_create(&tid1, NULL, thread_l1_l2_l3, NULL);
  pthread_mutex_lock(&l1);
  pthread_create(&tid2, NULL, thread_l3_l2, NULL);
  pthread_join(tid2, NULL);
  pthread_join(tid2, NULL);
  pthread_mutex_unlock(&l1);
  return 0;
}