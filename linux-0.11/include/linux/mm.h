#ifndef _MM_H
#define _MM_H

#define PAGE_SIZE 4096
#define SHM_SLOTS 32
#define SHM_BASE 0x03000000UL

extern unsigned long get_free_page(void);
extern unsigned long put_page(unsigned long page,unsigned long address);
extern void free_page(unsigned long addr);
extern int map_shared_page(unsigned long page, unsigned long address);

#endif
