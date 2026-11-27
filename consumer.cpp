#include <iostream>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <semaphore.h>
#include <iomanip>
#include <signal.h>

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

struct Commodity {
    char name[11];
    double prices[5];
    int count;
    int next;
    double currentPrice;
    double average;
    double previousPrice;
    double previousAverage;
    bool hasPrevious;
};

Commodity commodities[11] = {
    {"ALUMINIUM", {}, 0, 0, 0, 0, 0, 0, false},
    {"COPPER", {}, 0, 0, 0, 0, 0, 0, false},
    {"COTTON", {}, 0, 0, 0, 0, 0, 0, false},
    {"CRUDEOIL", {}, 0, 0, 0, 0, 0, 0, false},
    {"GOLD", {}, 0, 0, 0, 0, 0, 0, false},
    {"LEAD", {}, 0, 0, 0, 0, 0, 0, false},
    {"MENTHAOIL", {}, 0, 0, 0, 0, 0, 0, false},
    {"NATURALGAS", {}, 0, 0, 0, 0, 0, 0, false},
    {"NICKEL", {}, 0, 0, 0, 0, 0, 0, false},
    {"SILVER", {}, 0, 0, 0, 0, 0, 0, false},
    {"ZINC", {}, 0, 0, 0, 0, 0, 0, false}
};

const char* getArrow(double current, double previous) {
    if (current > previous) return "^";
    if (current < previous) return "v";
    return "-";
}

int findCommodity(const char* name) {
    for (int i = 0; i < 11; i++) {
        if (strcmp(commodities[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

void updateCommodity(const char* name, double price) {

    int index = findCommodity(name);

    if (index == -1) {
        return;
    }

    Commodity& c = commodities[index];

    if (c.count > 0) {
        c.previousPrice = c.currentPrice;
        c.previousAverage = c.average;
        c.hasPrevious = true;
    }

    c.currentPrice = price;

    c.prices[c.next] = price;
    c.next = (c.next + 1) % 5;

    if (c.count < 5) {
        c.count++;
    }

    double sum = 0;

    for (int i = 0; i < c.count; i++) {
        sum += c.prices[i];
    }

    c.average = sum / c.count;
}

void drawTable() {
    system("clear");

    cout << "=============================================\n";
    cout << "          COMMODITY PRICE DASHBOARD          \n";
    cout << "=============================================\n";

    cout << left << setw(15) << "COMMODITY"
         << setw(20) << "CURRENT PRICE"
         << setw(15) << "AVERAGE" << endl;

    cout << "---------------------------------------------\n";

    for (int i = 0; i < 11; i++) {

        cout << left << setw(15) << commodities[i].name;

        cout << fixed << setprecision(2)
             << setw(12) << commodities[i].currentPrice
             << getArrow(commodities[i].currentPrice,
                         commodities[i].previousPrice);

        cout << "       "
             << setw(10) << commodities[i].average
             << getArrow(commodities[i].average,
                         commodities[i].previousAverage);

        cout << endl;
    }

}


void stop(int) {
    shm_unlink("/price_shm");
    exit(0);
}

int main(int argc, char* argv[]) {
signal(SIGINT, stop);

    if (argc != 2) {
        fprintf(stderr, "Usage: ./consumer <buffer_size>\n");
        return 1;
    }

    int n = atoi(argv[1]);

    if (n <= 0) {
        fprintf(stderr, "Buffer size must be greater than zero\n");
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
        fprintf(stderr, "Buffer size does not match\n");
        munmap(memory, totalSize);
        return 1;
    }

    drawTable();

    while (true) {

        sem_wait(&shared->full);

        sem_wait(&shared->mutex);

        PriceEntry item;
        strcpy(item.name, buffer[shared->out].name);
        item.price = buffer[shared->out].price;

        shared->out = (shared->out + 1) % n;

        sem_post(&shared->mutex);

        sem_post(&shared->empty);

        updateCommodity(item.name, item.price);

        drawTable();
    }

    munmap(memory, totalSize);

    return 0;
}
