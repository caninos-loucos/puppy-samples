#ifndef ATB_HOST_KERNEL_H
#define ATB_HOST_KERNEL_H
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include <errno.h>
typedef int k_timeout_t;
#define K_NO_WAIT 0
#define K_FOREVER -1
#define K_MSEC(n) (n)
#define ARG_UNUSED(x) ((void)(x))
struct k_mutex { pthread_mutex_t m; };
#define K_MUTEX_DEFINE(n) struct k_mutex n = { PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP }
static inline int k_mutex_lock(struct k_mutex *m,int timeout) {
 if(timeout<0) return -pthread_mutex_lock(&m->m);
 if(timeout==0) return -pthread_mutex_trylock(&m->m);
 struct timespec t;clock_gettime(CLOCK_REALTIME,&t);t.tv_sec+=timeout/1000;t.tv_nsec+=(timeout%1000)*1000000L;
 if(t.tv_nsec>=1000000000L){t.tv_sec++;t.tv_nsec-=1000000000L;}return -pthread_mutex_timedlock(&m->m,&t);
}
static inline void k_mutex_unlock(struct k_mutex *m){pthread_mutex_unlock(&m->m);}
struct k_sem { pthread_mutex_t m; pthread_cond_t c; unsigned count; };
#define K_SEM_DEFINE(n,initial,max) struct k_sem n={PTHREAD_MUTEX_INITIALIZER,PTHREAD_COND_INITIALIZER,initial}
int k_sem_take(struct k_sem *,int);
void k_sem_give(struct k_sem *);
void k_sem_reset(struct k_sem *);
struct k_msgq { pthread_mutex_t m; pthread_cond_t c; uint8_t *p; size_t size,capacity,head,tail,count; };
#define K_MSGQ_DEFINE(n,s,d,a) static uint8_t n##_buf[(s)*(d)]; struct k_msgq n={PTHREAD_MUTEX_INITIALIZER,PTHREAD_COND_INITIALIZER,n##_buf,s,d,0,0,0}
int k_msgq_put(struct k_msgq *,const void *,int);
int k_msgq_get(struct k_msgq *,void *,int);
void k_msgq_purge(struct k_msgq *);
uint32_t k_msgq_num_used_get(struct k_msgq *);
struct k_thread { pthread_t id; void(*entry)(void*,void*,void*); void *a,*b,*c; };
#define K_THREAD_STACK_DEFINE(n,s) unsigned char n[s]
#define K_THREAD_STACK_SIZEOF(n) sizeof(n)
struct k_thread *k_thread_create(struct k_thread *,void *,size_t,void(*)(void*,void*,void*),void*,void*,void*,int,int,int);
struct k_thread *k_current_get(void);
extern _Thread_local bool host_isr;
static inline bool k_is_in_isr(void){return host_isr;}
uint32_t k_uptime_get_32(void);
void k_msleep(int);
#endif
