#pragma once
/* Hayes modem functions; serial (PUP_SERIAL) version only. The network
version's discon() is in driver.c. */
void init_modem(char *initstr);
void discon(void);
int answer(void);
int dial(char *string);
