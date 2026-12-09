#ifndef NIXEL_DRIVER_TPM_H
#define NIXEL_DRIVER_TPM_H
#include "../types.h"

/* Developer builds only (make DEV_BUILD=1). Sends TPM2_Clear to the discrete or
 * firmware TPM 2.0 at the standard TIS/FIFO address, locality 0, authorised by
 * the lockout hierarchy with an empty password. This DESTROYS every key and
 * sealed secret held in the storage and endorsement hierarchies.
 * Returns 0 on success, otherwise a negative step code (see tpm.c). */
#ifdef NIXEL_DEV_BUILD
int tpm_dev_clear(void);
#else
static inline int tpm_dev_clear(void) { return 0; }
#endif

#endif
