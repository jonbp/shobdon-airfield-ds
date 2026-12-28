#pragma once
#define IRQ_VBLANK 1
static inline void cothread_yield_irq(int n) { (void)n; }
