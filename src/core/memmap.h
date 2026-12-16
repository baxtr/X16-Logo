/* memmap.h — how X16 Logo divides banked RAM. Same layout on the host. */
#ifndef MEMMAP_H
#define MEMMAP_H

/* golden RAM $0400-$07FF (low RAM the KERNAL leaves free):
   $0400-$0454  background sound queue (src/hal/x16/sndirq.s)
   $0455-$045A  the 60 Hz dispatcher: the KERNAL's vector, VERA state
                saved for tasks (vsync.s)
   $0460-$046A  registers saved around ROM audio calls (fm.s)
   $0470-$047B  the mouse as the dispatcher last saw it (mouseirq.s)
   $047C        vs_on: the dispatcher is installed (vsync.s)
   $047D-$0490  turtle motion and WHEN: flags, the task's temporaries,
                the mouse's press count (x16/motion.s; services/motion.h)
   $0491-$04F8  demand-paged bank cache tables (x16/bankasm.s; bankcache.c)
   $0500-$05FF  txt_a, $0600-$06FF txt_b: the word primitives' text
                buffers (prims.h), moved here from resident RAM
   $0500-$06FF  also PLAY's note string (FM_TEXT_MAX + 256 = 511 bytes;
                the ROM player wants it in low RAM). PLAY never runs
                while a word primitive is using txt_a/txt_b.
   $0700-$07FF  pbuf: the printer's word buffer (print.c) */
#define GOLDEN_SOUND 0x0400
#define TXT_A        0x0500
#define TXT_B        0x0600
#define FM_TEXT      0x0500
#define PBUF         0x0700

/* bank 0: KERNAL */
#define PINNED_BANK      1    /* runtime tables (motion, WHEN, tiles, turtles) + VSYNC IRQ tasks */
#define CACHE_BANK0      2    /* demand-paged LRU cache slots for code banks 1..CODE_BANKS */
#define CACHE_BANKS      3    /* 3 x 8 KB = 24 KB code cache */
#define STACK_BANK0      (CACHE_BANK0 + CACHE_BANKS)       /* 5 */
#define STACK_BANKS_MIN  3    /* minimum evaluator stack: 3 banks (24 KB, 12032 entries) */
#define STACK_BANKS_MAX  7    /* full evaluator stack: 7 banks (56 KB, 28416 entries) */
#define HEAP_BANKS_MAX   32   /* 32 x 1024 nodes = 32768 handles (15 bits) */
#define HEAP_BANKS_MIN   4    /* 4 x 1024 = 4096 nodes (~2500 free after startup) */
#define MIN_BANKS        (STACK_BANK0 + STACK_BANKS_MIN + HEAP_BANKS_MIN) /* 12 = 96 KB */

#endif
