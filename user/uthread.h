// uthread.h: public interface of the user-level thread library
// (user/uthread.c and user/uthread_switch.S).

#ifndef UTHREAD_H
#define UTHREAD_H

#define MAX_THREADS 8 // threads that can exist at once, including thread 0

void thread_init(void);
int  thread_create(void (*fn)(void *), void *arg);
void thread_yield(void);
void thread_exit(void) __attribute__((noreturn));
int  thread_join(int tid);
int  thread_self(void);

struct mutex {
  int locked;
};

void mutex_lock(struct mutex *m);
void mutex_unlock(struct mutex *m);

#endif
