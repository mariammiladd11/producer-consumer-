#include <iostream>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <semaphore.h>
#include <random>
#include <cerrno>

using namespace std;

struct PriceEntry {
    char name[11];
    double price;
};

struct SharedData {
    sem_t empty;
    sem_t full;
    sem_t mutex;
    int in;
    int out;
    int size;
    volatile int ready;
};

void printTime() {
    timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);

    tm t;
    localtime_r(&ts.tv_sec, &t);

    fprintf(stderr, "[%02d/%02d/%04d %02d:%02d:%02d.%03d] ", t.tm_mon + 1, t.tm_mday, t.tm_year + 1900,
            t.tm_hour, t.tm_min, t.tm_sec,(int)(ts.tv_nsec / 1000000));
}

int main(int argc, char* argv[]) {

    if (argc != 6) {
        fprintf(stderr, "usage: ./producer <name> <mean> <stddev> <sleep_ms> <buffer_size>\n");
        return 1;
    }

    char* name = argv[1];
    double mean = atof(argv[2]);
    double stddev = atof(argv[3]);
    int sleepMs = atoi(argv[4]);
    int n = atoi(argv[5]);

    if (strlen(name) > 10 || stddev < 0 || sleepMs <= 0 || n <= 0) {
        fprintf(stderr, "invalid arguments\n");
        return 1;
    }

    size_t totalSize = sizeof(SharedData) + n * sizeof(PriceEntry);

    int fd = shm_open("/price_shm", O_CREAT | O_EXCL | O_RDWR, 0666);
    bool creator = true;

    if (fd == -1 && errno == EEXIST) {
        creator = false;
        fd = shm_open("/price_shm", O_RDWR, 0666);
    }

    if (fd == -1) {
        perror("shm_open");
        return 1;
    }

    if (creator) {
        if (ftruncate(fd, totalSize) == -1) {
            perror("ftruncate");
            close(fd);
            shm_unlink("/price_shm");
            return 1;
        }
    }
    else {
        struct stat st;

        while (true) {
            fstat(fd, &st);

            if (st.st_size > 0)
                break;

            usleep(100000);
        }

        if ((size_t)st.st_size != totalSize) {
            fprintf(stderr, "Buffer size does not match\n");
            close(fd);
            return 1;
        }
    }

    void* memory = mmap(NULL, totalSize, PROT_READ | PROT_WRITE,
                        MAP_SHARED, fd, 0);

    if (memory == MAP_FAILED) {
        perror("mmap");
        close(fd);
        return 1;
    }

    close(fd);

    SharedData* shared = (SharedData*)memory;

    PriceEntry* buffer = (PriceEntry*)
        ((char*)memory + sizeof(SharedData));

    if (creator) {

        shared->ready = 0;
        shared->in = 0;
        shared->out = 0;
        shared->size = n;

        sem_init(&shared->empty, 1, n);
        sem_init(&shared->full, 1, 0);
        sem_init(&shared->mutex, 1, 1);

        shared->ready = 1;
    }

    while (shared->ready != 1) {
        usleep(100000);
    }

    if (shared->size != n) {
        fprintf(stderr, "buffer size doesn't match consumer's\n");
        munmap(memory, totalSize);
        return 1;
    }

    random_device rd;
    default_random_engine generator(rd());
    normal_distribution<double> distribution(mean, stddev);

    while (true) {

        double price = distribution(generator);

        printTime();
        fprintf(stderr, "%s: generating a new value %.2f\n",
                name, price);

        printTime();
        fprintf(stderr, "%s: waiting for an empty slot\n", name);

        sem_wait(&shared->empty);

        printTime();
        fprintf(stderr, "%s: trying to get mutex on shared buffer\n",
                name);

        sem_wait(&shared->mutex);

        strcpy(buffer[shared->in].name, name);
        buffer[shared->in].price = price;

        shared->in = (shared->in + 1) % n;

        printTime();
        fprintf(stderr, "%s: placing %.2f on shared buffer\n",
                name, price);

        sem_post(&shared->mutex);
        sem_post(&shared->full);

        printTime();
        fprintf(stderr, "%s: sleeping for %d ms\n", name, sleepMs);

        usleep(sleepMs * 1000);
    }

    munmap(memory, totalSize);

    return 0;
}
