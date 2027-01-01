#ifndef DUMMY_MAIN_H
#define DUMMY_MAIN_H
#include <signal.h>

int dummy_main(int argc, char **argv);
int main(int argc, char **argv) {
    sigset_t startset;
    int startsig;
    sigemptyset(&startset);
    sigaddset(&startset, SIGUSR1);
    sigprocmask(SIG_BLOCK, &startset, NULL);
    if (sigwait(&startset, &startsig) != 0) {
        return 1;}
    sigprocmask(SIG_UNBLOCK, &startset, NULL);
int ret = dummy_main(argc, argv);
return ret;
}
#define main dummy_main
#endif
