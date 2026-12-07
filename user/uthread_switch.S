# User-level thread context switch.
#
#   void thread_switch(struct context *old, struct context *new);
#
# a0 = old, a1 = new (the first two C arguments).
# Save the callee-saved registers into *old, then load them from
# *new. Offsets match struct context in uthread.c: 8 bytes each,
# ra at 0, sp at 8, s0 at 16, ... s11 at 104.
#
# The final ret jumps to the ra we just loaded, so it "returns"
# into the new thread: back into its own thread_switch call, or,
# for a brand-new thread, into its start function.

.globl thread_switch
thread_switch:
        # save the current thread's registers into old (a0)
        sd ra, 0(a0)
        sd sp, 8(a0)
        sd s0, 16(a0)
        sd s1, 24(a0)
        sd s2, 32(a0)
        sd s3, 40(a0)
        sd s4, 48(a0)
        sd s5, 56(a0)
        sd s6, 64(a0)
        sd s7, 72(a0)
        sd s8, 80(a0)
        sd s9, 88(a0)
        sd s10, 96(a0)
        sd s11, 104(a0)

        # load the next thread's registers from new (a1)
        ld ra, 0(a1)
        ld sp, 8(a1)
        ld s0, 16(a1)
        ld s1, 24(a1)
        ld s2, 32(a1)
        ld s3, 40(a1)
        ld s4, 48(a1)
        ld s5, 56(a1)
        ld s6, 64(a1)
        ld s7, 72(a1)
        ld s8, 80(a1)
        ld s9, 88(a1)
        ld s10, 96(a1)
        ld s11, 104(a1)

        ret
