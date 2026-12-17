/*
 *  linux/mm/swap.c
 *
 *  Linux 0.11 swap partition & Clock (Second-Chance) page replacement.
 */
#include <stdarg.h>
#include <string.h>
#include <linux/mm.h>
#include <linux/fs.h>
#include <linux/sched.h>
#include <linux/head.h>
#include <linux/kernel.h>
#include <asm/system.h>

volatile void do_exit(long code);

#define LOW_MEM 0x100000UL
#define PTE_PRESENT 0x001UL
#define PTE_RW      0x002UL
#define PTE_USER    0x004UL
#define PTE_ACCESSED 0x020UL
#define PTE_SHARED  0x200UL

#define MAX_SWAP_PAGES 1024

#define invalidate() \
__asm__("movl %%eax,%%cr3"::"a" (0))

static int swap_active = 0;
static unsigned int swap_total_pages = 0;
static unsigned int swap_used_pages = 0;
static unsigned long swap_out_count = 0;
static unsigned long swap_in_count = 0;
static unsigned long swap_io_errors = 0;
static unsigned long clock_second_chances = 0;
static unsigned long clock_scans = 0;

/* 0 = unused/unavailable, 1..255 = reference count; bitmask tracks valid slots */
static unsigned char swap_usable[MAX_SWAP_PAGES];
static unsigned char swap_map[MAX_SWAP_PAGES];

static int clock_dir = 16;
static int clock_pte = 0;

static int swap_locked = 0;
static struct task_struct *swap_wait = NULL;

static void lock_swap(void)
{
	cli();
	while (swap_locked)
		sleep_on(&swap_wait);
	swap_locked = 1;
	sti();
}

static void unlock_swap(void)
{
	cli();
	swap_locked = 0;
	wake_up(&swap_wait);
	sti();
}

static unsigned int get_swap_slot_locked(void)
{
	unsigned int i;
	for (i = 1; i < MAX_SWAP_PAGES; i++) {
		if (swap_usable[i] && swap_map[i] == 0) {
			swap_map[i] = 1;
			swap_used_pages++;
			return i;
		}
	}
	return 0;
}

static void free_swap_slot_locked(unsigned int swap_nr)
{
	if (!swap_nr || swap_nr >= MAX_SWAP_PAGES)
		return;
	if (!swap_map[swap_nr]) {
		printk("swap_free: trying to free unused swap slot %u\n\r", swap_nr);
		return;
	}
	swap_map[swap_nr]--;
	if (swap_map[swap_nr] == 0)
		swap_used_pages--;
}

void swap_free(unsigned int swap_nr)
{
	if (!swap_active || !swap_nr)
		return;
	lock_swap();
	free_swap_slot_locked(swap_nr);
	unlock_swap();
}

void swap_dup(unsigned int swap_nr)
{
	if (!swap_active || !swap_nr || swap_nr >= MAX_SWAP_PAGES)
		panic("swap_dup: bad swap entry");
	lock_swap();
	if (!swap_map[swap_nr] || swap_map[swap_nr] == 255)
		panic("swap_dup: invalid swap_map count");
	swap_map[swap_nr]++;
	unlock_swap();
}

void swap_init(void)
{
	unsigned long sects, max_pages;
	unsigned long hdr_page;
	unsigned char *hdr;
	unsigned int i;

	swap_active = 0;
	swap_total_pages = 0;
	swap_used_pages = 0;
	memset(swap_usable, 0, sizeof(swap_usable));
	memset(swap_map, 0, sizeof(swap_map));

	sects = hd_partition_sectors(SWAP_DEV);
	if (sects < 16)
		return;
	max_pages = sects >> 3;
	if (max_pages > MAX_SWAP_PAGES)
		max_pages = MAX_SWAP_PAGES;

	hdr_page = get_raw_free_page();
	if (!hdr_page)
		return;
	hdr = (unsigned char *) hdr_page;
	if (!ll_rw_page(READ, SWAP_DEV, 0, (char *) hdr)) {
		swap_io_errors++;
		free_page(hdr_page);
		printk("swap_init: unable to read swap header\n\r");
		return;
	}

	if (memcmp(hdr + 4086, "SWAP-SPACE", 10) != 0) {
		free_page(hdr_page);
		return;
	}

	for (i = 1; i < max_pages; i++) {
		if (hdr[i >> 3] & (1 << (i & 7))) {
			swap_usable[i] = 1;
			swap_total_pages++;
		}
	}
	free_page(hdr_page);

	if (swap_total_pages > 0) {
		swap_active = 1;
		printk("Swap space active: %u pages (%u KB) on dev 0x%04x\n\r",
			swap_total_pages, swap_total_pages * 4, SWAP_DEV);
	}
}

static int count_user_ptes(unsigned long phys)
{
	int d, i, cnt = 0;
	for (d = 16; d < 1024; d++) {
		unsigned long pde = pg_dir[d];
		unsigned long *tbl;
		if (!(pde & PTE_PRESENT))
			continue;
		tbl = (unsigned long *) (pde & 0xfffff000UL);
		for (i = 0; i < 1024; i++) {
			unsigned long v = tbl[i];
			if ((v & PTE_PRESENT) && !(v & PTE_SHARED) && ((v & 0xfffff000UL) == phys))
				cnt++;
		}
	}
	return cnt;
}

static void unmap_user_ptes(unsigned long phys, unsigned long swap_entry)
{
	int d, i;
	for (d = 16; d < 1024; d++) {
		unsigned long pde = pg_dir[d];
		unsigned long *tbl;
		if (!(pde & PTE_PRESENT))
			continue;
		tbl = (unsigned long *) (pde & 0xfffff000UL);
		for (i = 0; i < 1024; i++) {
			unsigned long v = tbl[i];
			if ((v & PTE_PRESENT) && !(v & PTE_SHARED) && ((v & 0xfffff000UL) == phys))
				tbl[i] = swap_entry;
		}
	}
}

static void restore_shared_user_ptes(unsigned long phys, unsigned long swap_entry)
{
	int d, i;
	for (d = 16; d < 1024; d++) {
		unsigned long pde = pg_dir[d];
		unsigned long *tbl;
		if (!(pde & PTE_PRESENT))
			continue;
		tbl = (unsigned long *) (pde & 0xfffff000UL);
		for (i = 0; i < 1024; i++) {
			if (tbl[i] == swap_entry)
				tbl[i] = phys | PTE_PRESENT | PTE_USER;
		}
	}
}

/*
 * Evict one user page using the Clock (Second-Chance) algorithm (supports both
 * private ref==1 and COW-shared ref>1 user pages), write it to SWAP_DEV,
 * update PTE(s) to (swap_nr << 1), zero the reclaimed physical frame, and
 * return its physical address (with mem_map == 1).
 */
unsigned long swap_out_page(void)
{
	int passes;
	unsigned long high_mem;

	if (!swap_active)
		return 0;

	lock_swap();

	/* Re-check if another task freed a page while we waited on swap_lock. */
	{
		unsigned long fast = get_raw_free_page();
		if (fast) {
			unlock_swap();
			return fast;
		}
	}

	high_mem = mm_high_memory();

	/* Up to two full sweeps: first sweep clears Accessed bits, second evicts. */
	for (passes = 0; passes < 2; passes++) {
		int dir_checked;
		for (dir_checked = 0; dir_checked < 1008; dir_checked++) {
			unsigned long pde;
			unsigned long *pg_table;

			if (clock_dir < 16 || clock_dir >= 1024)
				clock_dir = 16;

			pde = pg_dir[clock_dir];
			if (!(pde & PTE_PRESENT)) {
				clock_dir++;
				if (clock_dir >= 1024)
					clock_dir = 16;
				clock_pte = 0;
				continue;
			}

			pg_table = (unsigned long *) (pde & 0xfffff000UL);
			while (clock_pte < 1024) {
				unsigned long *pte = &pg_table[clock_pte];
				unsigned long val = *pte;
				unsigned long phys;
				unsigned char ref;
				unsigned int swap_nr;

				clock_pte++;
				clock_scans++;

				if (!(val & PTE_PRESENT))
					continue;
				if (val & PTE_SHARED)
					continue;
				phys = val & 0xfffff000UL;
				if (phys < LOW_MEM || phys >= high_mem)
					continue;
				ref = mm_mem_map_ref(phys);
				if (ref == 0 || ref >= 100)
					continue;

				/* Clock second chance: if Accessed bit is set, clear and skip. */
				if (val & PTE_ACCESSED) {
					*pte = val & ~PTE_ACCESSED;
					invalidate();
					clock_second_chances++;
					continue;
				}

				/* For shared COW pages, verify all references are swappable user PTEs. */
				if (ref > 1 && count_user_ptes(phys) != (int) ref)
					continue;

				/* Victim chosen! Allocate swap slot and evict. */
				swap_nr = get_swap_slot_locked();
				if (!swap_nr) {
					unlock_swap();
					return 0;
				}

				/* Mark non-present with swap slot BEFORE disk I/O. */
				if (ref == 1) {
					*pte = ((unsigned long) swap_nr) << 1;
				} else {
					unmap_user_ptes(phys, ((unsigned long) swap_nr) << 1);
					swap_map[swap_nr] = ref;
					mm_mem_map_set(phys, 1);
				}
				invalidate();

				if (!ll_rw_page(WRITE, SWAP_DEV, (int) swap_nr, (char *) phys)) {
					/* A failed write must not discard the resident page. */
					swap_io_errors++;
					if (ref == 1) {
						*pte = val;
						free_swap_slot_locked(swap_nr);
					} else {
						restore_shared_user_ptes(phys, ((unsigned long) swap_nr) << 1);
						mm_mem_map_set(phys, ref);
						swap_map[swap_nr] = 1;
						free_swap_slot_locked(swap_nr);
					}
					invalidate();
					printk("swap_out: write failed for slot %u, page preserved\n\r", swap_nr);
					continue;
				}
				swap_out_count++;

				/* Zero and hand reclaimed frame directly back to caller (refcount stays 1). */
				memset((void *) phys, 0, PAGE_SIZE);
				unlock_swap();
				return phys;
			}

			clock_pte = 0;
			clock_dir++;
			if (clock_dir >= 1024)
				clock_dir = 16;
		}
	}

	unlock_swap();
	return 0;
}

void swap_in(unsigned long *table_entry)
{
	unsigned long page, entry, flags;
	unsigned int swap_nr;

	/* Allocate physical page BEFORE acquiring swap_lock (may trigger swap_out_page). */
	page = get_free_page();
	if (!page) {
		printk("swap_in: out of memory\n\r");
		do_exit(11);
	}

	lock_swap();
	entry = *table_entry;
	if ((entry & PTE_PRESENT) || entry == 0) {
		unlock_swap();
		free_page(page);
		return;
	}
	swap_nr = (unsigned int) (entry >> 1);
	if (!swap_nr || swap_nr >= MAX_SWAP_PAGES || !swap_map[swap_nr])
		panic("swap_in: bad swap entry");

	if (!ll_rw_page(READ, SWAP_DEV, (int) swap_nr, (char *) page)) {
		/* Leave the non-present swap PTE intact so the fault can retry. */
		swap_io_errors++;
		free_page(page);
		printk("swap_in: read failed for slot %u, fault left pending\n\r", swap_nr);
		unlock_swap();
		return;
	}
	flags = (swap_map[swap_nr] > 1) ? (PTE_PRESENT | PTE_USER) : (PTE_PRESENT | PTE_RW | PTE_USER);
	*table_entry = page | flags;
	invalidate();

	free_swap_slot_locked(swap_nr);
	swap_in_count++;
	unlock_swap();
}

/*
 * Test-only hook used by the guest swap test to inject one failed page write or
 * read through the normal block layer completion path.  mask: bit0 = next
 * WRITE, bit1 = next READ.
 */
int sys_swapctl(int mask)
{
	ll_rw_page_set_fail_mask(mask);
	return 0;
}

void swap_get_stats(struct swap_stats *st)
{
	st->swap_active = swap_active;
	st->swap_total_pages = swap_total_pages;
	st->swap_used_pages = swap_used_pages;
	st->swap_out = swap_out_count;
	st->swap_in = swap_in_count;
	st->swap_io_errors = swap_io_errors;
	st->clock_second_chances = clock_second_chances;
	st->clock_scans = clock_scans;
	st->free_pages = mm_free_page_count();
}
