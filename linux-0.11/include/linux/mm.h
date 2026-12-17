#ifndef _MM_H
#define _MM_H

#define PAGE_SIZE 4096
#define SHM_SLOTS 32
#define SHM_BASE 0x03000000UL
#define SWAP_DEV 0x0306

struct swap_stats {
	int swap_active;
	unsigned int swap_total_pages;
	unsigned int swap_used_pages;
	unsigned long swap_out;
	unsigned long swap_in;
	unsigned long swap_io_errors;
	unsigned long clock_second_chances;
	unsigned long clock_scans;
	int free_pages;
};

extern unsigned long get_free_page(void);
extern unsigned long get_raw_free_page(void);
extern unsigned long put_page(unsigned long page,unsigned long address);
extern void free_page(unsigned long addr);
extern int map_shared_page(unsigned long page, unsigned long address);
extern unsigned long mm_high_memory(void);
extern unsigned char mm_mem_map_ref(unsigned long addr);
extern void mm_mem_map_set(unsigned long addr, unsigned char val);
extern int mm_free_page_count(void);

extern void swap_init(void);
extern unsigned long swap_out_page(void);
extern void swap_in(unsigned long *table_entry);
extern void swap_free(unsigned int swap_nr);
extern void swap_dup(unsigned int swap_nr);
extern void swap_get_stats(struct swap_stats *st);
extern int sys_swapctl(int mask);
extern void ll_rw_page_set_fail_mask(int mask);
extern int ll_rw_page(int rw, int dev, int page, char *buffer);
extern unsigned long hd_partition_sectors(int dev);

#endif
