// vmstattest: check the vmstat() system call against lazy sbrk.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/riscv.h"
#include "kernel/vmstat.h"
#include "user/user.h"

static int failures = 0;

// Call vmstat(), print the result, and check resident + lazy.
static void
get(char *label, struct vmstat *st)
{
  if (vmstat(st) != 0) {
    printf("FAIL %s: vmstat returned -1\n", label);
    exit(1);
  }
  printf("%s: sz=%ld resident=%ld lazy=%ld ptpages=%ld freepages=%ld\n",
         label, st->sz, st->resident, st->lazy, st->ptpages, st->freepages);
  if (st->resident + st->lazy != PGROUNDUP(st->sz) / PGSIZE) {
    printf("FAIL %s: resident + lazy != sz pages\n", label);
    failures++;
  }
}

static void
check(int ok, char *what)
{
  if (!ok) {
    printf("FAIL %s\n", what);
    failures++;
  }
}

int
main(int argc, char *argv[])
{
  struct vmstat a, b, c;

  get("start", &a);
  check(a.lazy == 0, "a fresh process has no lazy pages");
  check(a.ptpages >= 5, "at least 5 page-table pages");

  // grow by 10 pages without allocating them.
  char *p = sbrklazy(10 * PGSIZE);
  get("after sbrklazy(10 pages)", &b);
  check(b.sz == a.sz + 10 * PGSIZE, "sz grew by 10 pages");
  check(b.lazy == a.lazy + 10, "lazy grew by 10");
  check(b.resident == a.resident, "resident unchanged");

  // touch 3 of the new pages: each store faults one page in.
  p[0] = 1;
  p[4 * PGSIZE] = 1;
  p[9 * PGSIZE] = 1;
  get("after touching 3 pages", &c);
  check(c.lazy == b.lazy - 3, "lazy dropped by 3");
  check(c.resident == b.resident + 3, "resident grew by 3");
  check(c.freepages <= b.freepages - 3, "freepages dropped by at least 3");

  // bad pointers must fail, not crash the kernel.
  check(vmstat(0) == -1, "vmstat(0) (read-only text) returns -1");
  check(vmstat((struct vmstat *)(c.sz + 10 * PGSIZE)) == -1,
        "vmstat(past sz) returns -1");

  if (failures == 0)
    printf("vmstattest: OK\n");
  else
    printf("vmstattest: %d FAILED\n", failures);
  exit(failures != 0);
}
