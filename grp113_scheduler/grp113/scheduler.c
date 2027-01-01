#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/wait.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

#include "scheduler.h"

SharedTable *shared = NULL;
static int wakepipe[2] = {-1, -1};

typedef struct {
    int items[Max_Jobs];
    int head;
    int size;
} Queue;

static void enqueue(Queue *q, int idx){
    q->items[(q->head + q->size) % Max_Jobs] = idx;
    q->size++;}

static int dequeue(Queue *q){
    int idx = q->items[q->head];
    q->head = (q->head + 1) % Max_Jobs;
    q->size--;
    return idx;}

static void sendsig(pid_t pid, int sig){
    if (kill(pid, sig) < 0 && errno != ESRCH){
        perror("scheduler: kill");}
}

static void dispatch(CommandRecord *r){
    if (!r->started){
        r->started = 1;
        sendsig(r->pid, SIGUSR1);
    } else {
        sendsig(r->pid, SIGCONT);}
}

static void sleepquantum(int tslicems){
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    t.tv_sec += tslicems / 1000;
    t.tv_nsec += (long)(tslicems % 1000) * 1000000L;
    if (t.tv_nsec >= 1000000000L){
        t.tv_sec++;
        t.tv_nsec -= 1000000000L;}
    int rc;
    while ((rc = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL)) == EINTR){
    }
    if (rc != 0){
        fprintf(stderr, "scheduler: clock_nanosleep: %s\n", strerror(rc));
    }
}

static int waitjobs(void){
    char buf[64];
    ssize_t n = read(wakepipe[0], buf, sizeof(buf));
    if (n > 0){
        return 1;}
    if (n < 0 && errno == EINTR){
        return 1;}
    if (n < 0){
        perror("scheduler: read");}
    return 0;}

static void runsched(int ncpu, int tslicems){
    static Queue q;
    int running[Max_Jobs];
    int admitted = 0;

    if (ncpu > Max_Jobs){
        ncpu = Max_Jobs;}

    for (;;){
        int count = shload(shared->record_count);
        while (admitted < count){
            enqueue(&q, admitted++);}

        int nrun = 0;
        while (nrun < ncpu && q.size > 0){
            int j = dequeue(&q);
            CommandRecord *r = &shared->records[j];
            if (shload(r->finished)){
                shstore(r->done, 1);
                continue;}
            dispatch(r);
            running[nrun++] = j;}

        if (nrun == 0){
            if (!waitjobs()){
                break;}
            continue;}

        sleepquantum(tslicems);

        for (int k = 0; k < q.size; k++){
            shared->records[q.items[(q.head + k) % Max_Jobs]].tickswait++;}

        for (int k = 0; k < nrun; k++){
            CommandRecord *r = &shared->records[running[k]];
            r->ticksrun++;
            if (shload(r->finished)){
                shstore(r->done, 1);
            } else {
                sendsig(r->pid, SIGSTOP);
                enqueue(&q, running[k]);}
        }

        int arrived = shload(shared->record_count);
        while (admitted < arrived){
            shared->records[admitted].tickswait++;
            enqueue(&q, admitted++);}
    }
}

void wakesched(void){
    char c = 1;
    ssize_t n;
    do {
        n = write(wakepipe[1], &c, 1);
    } while (n < 0 && errno == EINTR);
    if (n < 0){
        perror("write");}
}

pid_t startsched(int ncpu, int tslicems){
    shared = mmap(NULL, sizeof(SharedTable), PROT_READ | PROT_WRITE,
                  MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (shared == MAP_FAILED){
        perror("mmap");
        shared = NULL;
        return -1;}
    if (pipe(wakepipe) < 0){
        perror("pipe");
        return -1;
    }
    fcntl(wakepipe[0], F_SETFD, FD_CLOEXEC);
    fcntl(wakepipe[1], F_SETFD, FD_CLOEXEC);

    pid_t shellpid = getpid();
    pid_t pid = fork();
    if (pid < 0){
        perror("fork");
        return -1;
    }
    if (pid == 0){
        setpgid(0, 0);
        signal(SIGINT, SIG_IGN);
        signal(SIGCHLD, SIG_DFL);
#ifdef __linux__
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (getppid() != shellpid){
            _exit(0);}
#endif
        close(wakepipe[1]);
        runsched(ncpu, tslicems);
        _exit(0);}
    close(wakepipe[0]);
    return pid;
}
