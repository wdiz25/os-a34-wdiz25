// uthreadtest: tests for the user-level thread library
// (user/uthread.c, user/uthread_switch.S).

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "user/uthread.h"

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
    printf("uthreadtest: OK\n");
  else
    printf("uthreadtest: %d FAILED\n", failures);
  exit(failures != 0);
}
