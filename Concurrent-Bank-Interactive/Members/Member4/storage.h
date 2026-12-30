#ifndef STORAGE_H
#define STORAGE_H

#define STATE_FILE "bank_state.txt"

int storage_lock(void);
void storage_unlock(void);
int load_state(void);
int save_state(void);

#endif
