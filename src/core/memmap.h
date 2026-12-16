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
#define CODE_BANK0     1    /* code banks 1-17 (see bank.h), from LOGO.BNK */
#define CODE_BANKS_MAX 17   /* 17 since Step 9 (motion, WHEN): +16 KB */
#define STACK_BANK0    (CODE_BANK0 + CODE_BANKS_MAX)   /* 18 */
#define STACK_BANKS    8    /* evaluator stack: up to 32512 entries      */
#define HEAP_BANK0     (STACK_BANK0 + STACK_BANKS)     /* 26 */
#define HEAP_BANKS_MAX 32   /* 32 x 1024 nodes = 32768 handles (15 bits) */
#define HEAP_BANKS_MIN 8
#define MIN_BANKS      (HEAP_BANK0 + HEAP_BANKS_MIN)   /* 34 = 272 KB (every X16 has 512 KB) */

#endif
