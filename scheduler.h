#ifndef SCHEDULER_H
#define SCHEDULER_H
#include <sys/types.h>
#define Max_Input 1024
#define Max_Args 100
#define Max_Jobs 1024

typedef struct {
    char command[Max_Input];
    pid_t pid;
    int finished;
    int started;
    int done;
    unsigned long ticksrun;
    unsigned long tickswait;
} CommandRecord;
typedef struct {
    int record_count;
    CommandRecord records[Max_Jobs];
} SharedTable;

extern SharedTable *shared;
#define shload(x)     __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define shstore(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)
pid_t startsched(int ncpu, int tslicems);
void wakesched(void);
#endif
