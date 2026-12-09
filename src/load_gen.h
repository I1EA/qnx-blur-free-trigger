#ifndef BLURTRIGGER_LOAD_GEN_H
#define BLURTRIGGER_LOAD_GEN_H

typedef struct load_gen load_gen_t;

int load_gen_start(load_gen_t **out, int nthreads, int churn);
void load_gen_stop(load_gen_t *load);

#endif
