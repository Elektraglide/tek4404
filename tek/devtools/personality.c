#include <stdio.h>
#include <fcntl.h>

#define SEEK_SET 0

typedef struct {
    unsigned short ucpu_limit;
    unsigned short ucpu_delta;
    unsigned short sched_delta;
    unsigned short sched_limit;
    unsigned short divider;
} personality;

printperson(name, person)
char* name;
personality* person;
{
    printf(name);
    printf("%4d ucpu limit\n", person->ucpu_limit);
    printf("%4d ucpu delta\n", person->ucpu_delta);
    printf("%4d sched delta\n", person->sched_delta);
    printf("%4d sched limit\n", person->sched_limit);
    printf("%4d divider\n", person->divider);
}

int main(argc, argv)
int argc;
char **argv;
{
int fd,curr;
personality cpup, ttyp, diskp;

    fd = open("/dev/pmem", O_RDWR);	
    if (fd > 0)
    {
        lseek(fd, 0x474, 0);
        read(fd, &cpup, sizeof(personality));
        read(fd, &ttyp, sizeof(personality));
        read(fd, &diskp, sizeof(personality));

        printperson("cpu\n", &cpup);
        printperson("tty\n", &ttyp);
        printperson("disk\n", &diskp);

        if (argc > 1)
        {
            /* trying 25 to make CPU priority drop quickly */
            curr = atoi(argv[1]);
            cpup.ucpu_delta = curr;
            lseek(fd, 0x474, 0);
            write(fd, &cpup, sizeof(personality));
        }

        /* make tty never get -127 priority */
        ttyp.ucpu_limit = 15;
        lseek(fd, 0x474 + sizeof(cpup), 0);
        write(fd, &ttyp, sizeof(personality));

        close(fd);
    }
    else
    {
      perror("cannot open");	
    }

}
