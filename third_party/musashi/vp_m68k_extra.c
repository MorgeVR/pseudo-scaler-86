/* Vanishing Point helper: size of the plain-data part of Musashi's CPU
   context (everything before the first pointer field). Save states store
   only this part; table and callback pointers are kept from the live context. */
#include <stddef.h>
#include "m68kcpu.h"

unsigned int vp_m68k_state_prefix_size(void)
{
    return (unsigned int)offsetof(m68ki_cpu_core, cyc_instruction);
}
