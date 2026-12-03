#include <zephyr/kernel.h>
#include <string.h>
#include <unistd.h>
_Thread_local bool host_isr;
static _Thread_local struct k_thread *current;
uint32_t k_uptime_get_32(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint32_t)((uint64_t)t.tv_sec*1000+t.tv_nsec/1000000);}
void k_msleep(int n){struct timespec t={n/1000,(n%1000)*1000000L};nanosleep(&t,NULL);}
static int wait_cond(pthread_cond_t *c,pthread_mutex_t *m,int timeout){
 if(timeout==0)return ETIMEDOUT;
 if(timeout<0)return pthread_cond_wait(c,m);
 struct timespec t;clock_gettime(CLOCK_REALTIME,&t);t.tv_sec+=timeout/1000;t.tv_nsec+=(timeout%1000)*1000000L;
 if(t.tv_nsec>=1000000000L){t.tv_sec++;t.tv_nsec-=1000000000L;}return pthread_cond_timedwait(c,m,&t);
}
int k_sem_take(struct k_sem *s,int timeout){pthread_mutex_lock(&s->m);int rc=0;while(!s->count&&!rc)rc=wait_cond(&s->c,&s->m,timeout);if(!rc)--s->count;pthread_mutex_unlock(&s->m);return rc?-EAGAIN:0;}
void k_sem_give(struct k_sem *s){pthread_mutex_lock(&s->m);s->count=1;pthread_cond_signal(&s->c);pthread_mutex_unlock(&s->m);}
void k_sem_reset(struct k_sem *s){pthread_mutex_lock(&s->m);s->count=0;pthread_mutex_unlock(&s->m);}
int k_msgq_put(struct k_msgq *q,const void *p,int timeout){(void)timeout;pthread_mutex_lock(&q->m);int rc=0;if(q->count==q->capacity)rc=-ENOSPC;else{memcpy(q->p+q->tail*q->size,p,q->size);q->tail=(q->tail+1)%q->capacity;q->count++;pthread_cond_signal(&q->c);}pthread_mutex_unlock(&q->m);return rc;}
int k_msgq_get(struct k_msgq *q,void *p,int timeout){pthread_mutex_lock(&q->m);int rc=0;while(!q->count&&!rc)rc=wait_cond(&q->c,&q->m,timeout);if(!rc){memcpy(p,q->p+q->head*q->size,q->size);q->head=(q->head+1)%q->capacity;q->count--;}pthread_mutex_unlock(&q->m);return rc?-ENOMSG:0;}
uint32_t k_msgq_num_used_get(struct k_msgq *q){pthread_mutex_lock(&q->m);uint32_t n=q->count;pthread_mutex_unlock(&q->m);return n;}
static void *entry(void *p){current=p;current->entry(current->a,current->b,current->c);return NULL;}
struct k_thread *k_thread_create(struct k_thread *t,void *stack,size_t size,void(*fn)(void*,void*,void*),void *a,void *b,void *c,int priority,int options,int delay){(void)stack;(void)size;(void)priority;(void)options;(void)delay;t->entry=fn;t->a=a;t->b=b;t->c=c;pthread_create(&t->id,NULL,entry,t);pthread_detach(t->id);return t;}
struct k_thread *k_current_get(void){return current;}

void k_msgq_purge(struct k_msgq *q){pthread_mutex_lock(&q->m);q->head=q->tail=q->count=0;pthread_mutex_unlock(&q->m);}
