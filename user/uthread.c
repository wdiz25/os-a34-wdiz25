// uthread: a cooperative user-level thread library.
// Interface in user/uthread.h, tests in user/uthreadtest.c.
//
// All threads live inside one xv6 process. The kernel does not
// know they exist: a thread runs until it calls into the library
// (thread_yield, thread_join, thread_exit, mutex_lock).

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "user/uthread.h" // the API, struct mutex, MAX_THREADS

#define STACK_SIZE 8192 // bytes per thread stack

// thread states
#define T_FREE     0 // slot unused
#define T_RUNNABLE 1 // running or ready to run
#define T_EXITED   2 // finished, waiting for thread_join

// Registers saved by thread_switch (uthread_switch.S).
// Only callee-saved registers: the compiler already saves
// the others around the call to thread_switch.
// The order must match the offsets used in uthread_switch.S.
struct context {
  uint64 ra; // return address: where thread_switch "returns" to
  uint64 sp; // stack pointer
  uint64 s0;
  uint64 s1;
  uint64 s2;
  uint64 s3;
  uint64 s4;
  uint64 s5;
  uint64 s6;
  uint64 s7;
  uint64 s8;
  uint64 s9;
  uint64 s10;
  uint64 s11;
};

struct thread {
  struct context ctx;
  int state;
  void (*fn)(void *); // function the thread runs
  void *arg;          // argument passed to fn
  // RISC-V wants sp 16-byte aligned, so align the stack too.
  char stack[STACK_SIZE] __attribute__((aligned(16)));
};

// in uthread_switch.S
void thread_switch(struct context *old, struct context *new);

static struct thread threads[MAX_THREADS];
static int current; // index (= thread id) of the running thread

// Turn the caller (main) into thread 0. Call once, first.
void
thread_init(void)
{
  // threads[] is a global, so C has already zeroed it:
  // every slot starts out T_FREE.
  current = 0;
  threads[0].state = T_RUNNABLE;
  // thread 0 keeps running on the process's normal stack;
  // its ctx gets filled in the first time it switches away.
}

// Return the id of the running thread.
int
thread_self(void)
{
  return current;
}

// Find the next runnable thread after the current one, in id
// order, wrapping around: current+1, current+2, ..., current-1.
// Returns its id, or -1 if no other thread is runnable.
static int
next_runnable(void)
{
  for (int k = 1; k < MAX_THREADS; k++) {
    int i = (current + k) % MAX_THREADS;
    if (threads[i].state == T_RUNNABLE)
      return i;
  }
  return -1;
}

// Save the running thread's registers and resume thread next.
// Returns when some thread later switches back to us.
static void
switch_to(int next)
{
  struct thread *old = &threads[current];
  current = next; // update before switching: next runs right away
  thread_switch(&old->ctx, &threads[next].ctx);
}

// Every new thread begins here: thread_create() puts this
// function's address in ctx.ra, so the first thread_switch()
// into the thread "returns" to the top of thread_start(),
// already running on the thread's own stack.
static void
thread_start(void)
{
  struct thread *t = &threads[current];
  t->fn(t->arg);
  thread_exit(); // fn returned: exit as if it called thread_exit()
}

// Start a thread that runs fn(arg). It does not run until
// some thread yields. Returns its id (1..7), or -1 if full.
int
thread_create(void (*fn)(void *), void *arg)
{
  // slot 0 always belongs to main, so look at 1..7.
  for (int i = 1; i < MAX_THREADS; i++) {
    struct thread *t = &threads[i];
    if (t->state != T_FREE)
      continue;

    t->fn = fn;
    t->arg = arg;
    memset(&t->ctx, 0, sizeof(t->ctx));
    t->ctx.ra = (uint64)thread_start;
    // stacks grow down, so sp starts at the top (highest
    // address) of the stack array. STACK_SIZE is a multiple of
    // 16 and the array is 16-byte aligned, so sp is too.
    t->ctx.sp = (uint64)(t->stack + STACK_SIZE);
    t->state = T_RUNNABLE;
    return i;
  }
  return -1;
}

// Let the next runnable thread (in id order) run.
// If no other thread is runnable, return at once.
void
thread_yield(void)
{
  int next = next_runnable();
  if (next < 0)
    return;
  switch_to(next);
}

// End the running thread. Its slot stays T_EXITED until
// someone calls thread_join() on it.
void
thread_exit(void)
{
  threads[current].state = T_EXITED;

  int next = next_runnable();
  if (next < 0)
    exit(0); // no thread left that could ever run: end the process

  // nothing ever switches to a T_EXITED thread, so this never returns.
  switch_to(next);
  printf("thread_exit: exited thread %d resumed\n", current);
  exit(1);
}

// Wait (by yielding) until thread tid has exited, then free its
// slot. Returns 0, or -1 if tid doesn't exist or is the caller.
int
thread_join(int tid)
{
  if (tid < 0 || tid >= MAX_THREADS)
    return -1;
  if (tid == current || threads[tid].state == T_FREE)
    return -1;

  // tid is runnable, so thread_yield() always switches away here:
  // we come back once every other runnable thread had a turn.
  while (threads[tid].state == T_RUNNABLE)
    thread_yield();

  // another thread may have joined tid while we were waiting.
  if (threads[tid].state != T_EXITED)
    return -1;

  threads[tid].state = T_FREE; // slot can be reused by thread_create
  return 0;
}

// ---------------------------------------------------------------
// mutex (struct mutex is defined in uthread.h)

// Take the lock. While another thread holds it, yield so that
// thread can run and eventually unlock (spinning would never let
// it run: our threads only switch when someone yields).
void
mutex_lock(struct mutex *m)
{
  // atomically: old = m->locked; m->locked = 1; return old.
  // old == 0 means it was free and is now ours.
  while (__sync_lock_test_and_set(&m->locked, 1) != 0)
    thread_yield();
}

// Release the lock (atomically store 0).
void
mutex_unlock(struct mutex *m)
{
  __sync_lock_release(&m->locked);
}
