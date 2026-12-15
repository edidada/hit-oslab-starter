#ifndef _MM_H
#define _MM_H

#define PAGE_SIZE 4096
#define SHM_SLOTS 32
#define SHM_BASE 0x03000000UL
#define SWAP_DEV 0x0306

extern unsigned long get_free_page(void);
extern unsigned long get_raw_free_page(void);
extern unsigned long put_page(unsigned long page,unsigned long address);
extern void free_page(unsigned long addr);
extern int map_shared_page(unsigned long page, unsigned long address);
extern unsigned long mm_high_memory(void);
extern unsigned char mm_mem_map_ref(unsigned long addr);
extern int mm_free_page_count(void);

extern void swap_init(void);
extern unsigned long swap_out_page(void);
extern void swap_in(unsigned long *table_entry);
extern void swap_free(unsigned int swap_nr);
extern void swap_dup(unsigned int swap_nr);
extern int swap_format_info(char *buf);
extern void ll_rw_page(int rw, int dev, int page, char *buffer);
extern unsigned long hd_partition_sectors(int dev);

#endif
