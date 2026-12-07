// pgtbl: print this process's page table using the vmprint() system call.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  vmprint();
  exit(0);
}
