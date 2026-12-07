// uthread: a cooperative user-level thread library, plus tests.
//
// All threads live inside one xv6 process. The kernel does not
// know they exist: a thread runs until it calls into the library
// (thread_yield, thread_join, thread_exit, mutex_lock).

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

#define MAX_THREADS 8    // including thread 0 (main)
#define STACK_SIZE  8192 // bytes per thread stack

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

// the thread API (from the assignment spec)
void thread_init(void);
int  thread_create(void (*fn)(void *), void *arg);
void thread_yield(void);
void thread_exit(void) __attribute__((noreturn));
int  thread_join(int tid);
int  thread_self(void);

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
// mutex

struct mutex {
  int locked;
};

void mutex_lock(struct mutex *m);
void mutex_unlock(struct mutex *m);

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

// ---------------------------------------------------------------
// tests

static int failures = 0;

static void
check(int ok, char *what)
{
  if (!ok) {
    printf("FAIL %s\n", what);
    failures++;
  }
}

// a thread that returns right away.
static void
noop(void *arg)
{
}

// print 3 lines, yielding after each one.
static void
worker(void *arg)
{
  char *name = (char *)arg;
  for (int i = 0; i < 3; i++) {
    printf("%s (tid %d): %d\n", name, thread_self(), i);
    thread_yield();
  }
  // returning here exits the thread via thread_start().
}

#define NADDERS 4
#define NADDS   100

static struct mutex counter_lock;
static int counter;

// counter++ done as read, yield, write: yielding in the middle
// lets other threads into the critical section.
static void
adder_unlocked(void *arg)
{
  for (int i = 0; i < NADDS; i++) {
    int v = counter;
    thread_yield();
    counter = v + 1;
  }
}

// the same update, but protected by the mutex.
static void
adder_locked(void *arg)
{
  for (int i = 0; i < NADDS; i++) {
    mutex_lock(&counter_lock);
    int v = counter;
    thread_yield(); // others run, but block in mutex_lock
    counter = v + 1;
    mutex_unlock(&counter_lock);
  }
}

// run NADDERS copies of fn and join them all.
static void
run_adders(void (*fn)(void *))
{
  int ids[NADDERS];
  counter = 0;
  for (int i = 0; i < NADDERS; i++)
    ids[i] = thread_create(fn, 0);
  for (int i = 0; i < NADDERS; i++)
    thread_join(ids[i]);
}

#define MAXTRACE 32

static int trace[MAXTRACE]; // thread ids, in the order they ran
static int ntrace;

static void
record(void)
{
  if (ntrace < MAXTRACE)
    trace[ntrace++] = thread_self();
}

// record our id once per turn for 3 turns, then return.
static void
tracer(void *arg)
{
  for (int i = 0; i < 3; i++) {
    record();
    thread_yield();
  }
}

// record our id for 2 turns, then call thread_exit() explicitly.
static void
tracer_exit(void *arg)
{
  for (int i = 0; i < 2; i++) {
    record();
    thread_yield();
  }
  thread_exit();
}

int
main(int argc, char *argv[])
{
  thread_init();
  printf("main is tid %d\n", thread_self());

  thread_yield(); // nothing else runnable: must return at once
  printf("yield with no other threads: returned\n");

  // --- interleaving: A and B take turns, joined by main.
  int a = thread_create(worker, "A");
  int b = thread_create(worker, "B");
  printf("created A=%d B=%d (they have not run yet)\n", a, b);
  check(a == 1 && b == 2, "first ids are 1 and 2");
  check(thread_join(a) == 0, "join A returns 0");
  check(thread_join(b) == 0, "join B returns 0"); // B already exited
  printf("A and B joined, main is tid %d\n", thread_self());

  // --- bad joins return -1.
  check(thread_join(0) == -1, "join self returns -1");
  check(thread_join(-1) == -1, "join -1 returns -1");
  check(thread_join(MAX_THREADS) == -1, "join 8 returns -1");
  check(thread_join(3) == -1, "join unused slot returns -1");
  check(thread_join(a) == -1, "join an already-joined thread returns -1");

  // --- limit: main + 7 threads, then the table is full.
  int ids[MAX_THREADS];
  for (int i = 1; i < MAX_THREADS; i++) {
    ids[i] = thread_create(noop, 0);
    check(ids[i] == i, "create fills ids 1..7 in order");
  }
  check(thread_create(noop, 0) == -1, "8th create returns -1");
  for (int i = 1; i < MAX_THREADS; i++)
    check(thread_join(ids[i]) == 0, "join each of the 7");

  // --- joined slots are reused.
  int r = thread_create(noop, 0);
  check(r == 1, "after joins, create reuses slot 1");
  check(thread_join(r) == 0, "join the reused slot");

  // --- mutex: without it updates are lost, with it none are.
  run_adders(adder_unlocked);
  printf("without mutex: counter = %d (want %d)\n", counter, NADDERS * NADDS);
  check(counter < NADDERS * NADDS, "unlocked adders lose updates");

  run_adders(adder_locked);
  printf("with mutex:    counter = %d (want %d)\n", counter, NADDERS * NADDS);
  check(counter == NADDERS * NADDS, "locked adders lose nothing");
  check(counter_lock.locked == 0, "mutex is free at the end");

  // --- scheduling order: yield picks the next runnable id after
  // the caller, wrapping around, and skips exited threads.
  // Thread 2 exits after 2 turns, so the last round is just 1, 3.
  int expect[] = {1, 2, 3, 1, 2, 3, 1, 3};
  int nexpect = sizeof(expect) / sizeof(expect[0]);
  int t1 = thread_create(tracer, 0);
  int t2 = thread_create(tracer_exit, 0);
  int t3 = thread_create(tracer, 0);
  check(t1 == 1 && t2 == 2 && t3 == 3, "tracers get ids 1, 2, 3");
  check(thread_join(t1) == 0, "join tracer 1");
  check(thread_join(t2) == 0, "join tracer 2 (called thread_exit)");
  check(thread_join(t3) == 0, "join tracer 3");

  printf("order:");
  for (int i = 0; i < ntrace; i++)
    printf(" %d", trace[i]);
  printf("\n");
  int same = (ntrace == nexpect);
  for (int i = 0; same && i < nexpect; i++)
    if (trace[i] != expect[i])
      same = 0;
  check(same, "scheduling order is 1 2 3 1 2 3 1 3");

  if (failures == 0)
    printf("uthread: OK\n");
  else
    printf("uthread: %d FAILED\n", failures);
  exit(failures != 0);
}
