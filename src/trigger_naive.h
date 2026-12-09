#ifndef BLURTRIGGER_TRIGGER_NAIVE_H
#define BLURTRIGGER_TRIGGER_NAIVE_H

#include "trigger_rt.h"

typedef struct trigger_naive trigger_naive_t;

int trigger_naive_start(trigger_naive_t **out, const trigger_args_t *args);
void trigger_naive_join(trigger_naive_t *trig);

#endif
