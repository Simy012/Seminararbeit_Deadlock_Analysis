#include <pthread.h>
pthread_mutex_t l1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l2 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l3 = PTHREAD_MUTEX_INITIALIZER;

// False negative example.

void* thread_l1_l2(void*) {
  pthread_mutex_lock(&l1); // acquire l1
  pthread_mutex_lock(&l2); // wants l2 -> potential deadlock here
  pthread_mutex_unlock(&l2);
  pthread_mutex_unlock(&l1);
return NULL;
}
void* thread_l1(void*) {
  pthread_mutex_lock(&l1); // wants l1 -> potential deadlock here
  pthread_mutex_unlock(&l1);
return NULL;
}

void false_negative_ex() {
  pthread_t tid1, tid2;
  pthread_create(&tid1, 0, thread_l1_l2, 0);
  pthread_mutex_lock(&l2); // acquire l2
  pthread_create(&tid2, 0, thread_l1, 0);
  pthread_join(tid2, 0); // waits for thread that wants l1
  pthread_mutex_unlock(&l2);
}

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
  pthread_create(&tid1, 0, thread_l1_l2_l3, 0);
  pthread_mutex_lock(&l1);
  pthread_create(&tid2, 0, thread_l3_l2, 0);
  pthread_join(tid2, 0);
  pthread_mutex_unlock(&l2);
}


int main() {
  // try one example at a time
  // false_negative_ex();
  // false_positive_ex();

}