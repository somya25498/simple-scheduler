#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <signal.h>
#include <errno.h>
#include <time.h>

#include "scheduler.h"

static volatile sig_atomic_t schedpid = -1;
static volatile sig_atomic_t gotsigint = 0;
static int tslicems = 0;

#define records (shared->records)
#define record_count (shared->record_count)

static void split_command(char *input, char *args[]){
    int count = 0;
    char *part = strtok(input, " \t\n");
    while (part != NULL && count < Max_Args - 1){
        args[count++] = part;
        part = strtok(NULL, " \t\n");
    }
    args[count] = NULL;}

static void save_record(const char *command, pid_t pid){
    int n = record_count;
    if (n >= Max_Jobs){
        return;}
    strncpy(records[n].command, command, Max_Input - 1);
    records[n].command[Max_Input - 1] = '\0';
    records[n].pid = pid;
    shstore(record_count, n + 1);
}

static void wait_for(pid_t pid){
    while (waitpid(pid, NULL, 0) < 0){
        if (errno == ECHILD){
            break;}
        if (errno != EINTR){
            perror("waitpid");
            break;
        }
    }
}

static void hsigc(int sig){
    (void)sig;
    int saved = errno;
    pid_t pid;
    while ((pid = waitpid(-1, NULL, WNOHANG)) > 0){
        if (pid == schedpid){
            schedpid = -1;
            continue;
        }
        int n = shload(record_count);
        for (int i = 0; i < n; i++){
            if (records[i].pid == pid){
                shstore(records[i].finished, 1);
                break;
            }
        }
    }
    errno = saved;
}

void printexecd(void){
    for (int i = 0; i < record_count; i++){
        unsigned long total = records[i].ticksrun + records[i].tickswait;
        if (total < 1){
            total = 1;}
        printf("\ncommand: %s\n", records[i].command);
        printf("pid: %d\n", (int)records[i].pid);
        if (shload(records[i].done)){
            printf("completion time: %lu x TSLICE (%lu ms)\n", total, total * (unsigned long)tslicems);
            printf("wait time: %lu x TSLICE (%lu ms)\n", records[i].tickswait,
                   records[i].tickswait * (unsigned long)tslicems);
        } else {
            printf("completion time: not completed (shell terminated first)\n");
            printf("wait time so far: %lu x TSLICE (%lu ms)\n", records[i].tickswait,
                   records[i].tickswait * (unsigned long)tslicems);
        }
    }
}

static void endshell(void){
    signal(SIGCHLD, SIG_DFL);
    if (schedpid > 0){
        kill(schedpid, SIGTERM);
        wait_for(schedpid);
        schedpid = -1;
    }
    for (int i = 0; i < record_count; i++){
        if (!shload(records[i].finished)){
            kill(records[i].pid, SIGKILL);
            wait_for(records[i].pid);
        }
    }
    printf("\nexecution details:\n");
    printexecd();
}

static void hsigi(int sig){
    (void)sig;
    gotsigint = 1;}

static void waitalljobs(void){
    for (;;){
        int alldone = 1;
        int n = shload(record_count);
        for (int i = 0; i < n; i++){
            if (!shload(records[i].done)){
                alldone = 0;
                break;}
        }
        if (alldone || gotsigint || schedpid < 0){
            return;}
        struct timespec ts = {0, 50 * 1000000L};
        nanosleep(&ts, NULL);
    }
}

static void runcmd(char *input){
    char *args[Max_Args];
    split_command(input, args);
    if (args[0] == NULL){
        return;
    }
    if (strcmp(args[0], "submit") != 0){
        fprintf(stderr, "SimpleShell: unknown command '%s' (use: submit ./a.out)\n", args[0]);
        return;
    }
    if (args[1] == NULL || args[2] != NULL){
        fprintf(stderr, "SimpleShell: usage: submit <executable> (no arguments allowed)\n");
        return;
    }
    if (access(args[1], X_OK) < 0){
        perror(args[1]);
        return;
    }
    if (record_count >= Max_Jobs){
        fprintf(stderr, "SimpleShell: too many jobs (max %d)\n", Max_Jobs);
        return;
    }

    sigset_t blockset, oldset;
    sigemptyset(&blockset);
    sigaddset(&blockset, SIGCHLD);
    sigaddset(&blockset, SIGUSR1);
    sigprocmask(SIG_BLOCK, &blockset, &oldset);

    pid_t child = fork();
    if (child < 0){
        perror("fork");
        sigprocmask(SIG_SETMASK, &oldset, NULL);
        return;
    }
    if (child == 0){
        setpgid(0, 0);
        signal(SIGINT, SIG_DFL);
        sigset_t childmask = oldset;
        sigaddset(&childmask, SIGUSR1);
        sigprocmask(SIG_SETMASK, &childmask, NULL);
        execvp(args[1], args + 1);
        perror("execvp");
        _exit(EXIT_FAILURE);
    }
    setpgid(child, child);
    save_record(args[1], child);
    sigprocmask(SIG_SETMASK, &oldset, NULL);
    wakesched();
}

void execcmd(char *input){
    if (strchr(input, '|') != NULL){
        fprintf(stderr, "SimpleShell: pipes are not supported with submit\n");}
    else{
        runcmd(input);}
}

static int parsepos(const char *s, int *out){
    char *end;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno != 0 || *end != '\0' || v <= 0 || v > 1000000){
        return -1;}
    *out = (int)v;
    return 0;
}

int main(int argc, char **argv){
    char input[Max_Input];
    int ncpu;

    if (argc != 3 || parsepos(argv[1], &ncpu) < 0 || parsepos(argv[2], &tslicems) < 0){
        fprintf(stderr, "Usage: %s <NCPU> <TSLICE_in_ms>   (both positive integers)\n", argv[0]);
        return 1;
    }

    schedpid = startsched(ncpu, tslicems);
    if (schedpid < 0){
        fprintf(stderr, "SimpleShell: could not start SimpleScheduler\n");
        return 1;
    }

    struct sigaction chldact;
    memset(&chldact, 0, sizeof(chldact));
    chldact.sa_handler = hsigc;
    sigemptyset(&chldact.sa_mask);
    chldact.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    if (sigaction(SIGCHLD, &chldact, NULL) < 0){
        perror("sigaction");
        return 1;
    }
    struct sigaction intact;
    memset(&intact, 0, sizeof(intact));
    intact.sa_handler = hsigi;
    sigemptyset(&intact.sa_mask);
    intact.sa_flags = 0;
    if (sigaction(SIGINT, &intact, NULL) < 0){
        perror("sigaction");
        return 1;
    }

    while (!gotsigint){
        printf("SimpleShell> ");
        fflush(stdout);
        if (fgets(input, sizeof(input), stdin) == NULL){
            if (errno == EINTR && gotsigint){
                break;}
            if (feof(stdin)){
                printf("\n");
                waitalljobs();}
            break;}
        input[strcspn(input, "\n")] = '\0';
        if (strlen(input) == 0){
            continue;}
        execcmd(input);}

    if (gotsigint){
        printf("\nsimpleShell terminated\n");}
    endshell();
    return 0;}
