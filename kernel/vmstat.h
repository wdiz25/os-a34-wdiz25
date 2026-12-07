struct vmstat {
  uint64 sz;        // p->sz in bytes
  uint64 resident;  // user pages below sz that are mapped
  uint64 lazy;      // pages below sz that are not mapped yet
  uint64 ptpages;   // page-table pages, including the root
  uint64 freepages; // free physical pages in the whole system
};
