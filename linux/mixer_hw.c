/**
 * File: mixer_hw.c
 * Author: Max Pörner
 * Description: Access the FPGA registers through Linux UIO.
 */

#include "mixer_hw.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

enum { MAP_BYTES = 4096 };

/**
 * Find AUDIO_MIXER by name. UIO numbers can change across boots.
 */
static int open_uio(void)
{
    const char *sysfs = "/sys/class/uio";
    DIR *dir = opendir(sysfs);
    if (!dir)
        return -1;
    int fd = -1;
    int error = ENODEV;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (strncmp(entry->d_name, "uio", 3) != 0)
            continue;
        char path[512], name[64];
        snprintf(path, sizeof(path), "%s/%s/name", sysfs, entry->d_name);
        FILE *file = fopen(path, "r");
        if (!file)
            continue;
        const int matches = fgets(name, sizeof(name), file) && strcmp(name, "AUDIO_MIXER\n") == 0;
        fclose(file);
        if (matches) {
            snprintf(path, sizeof(path), "/dev/%s", entry->d_name);
            fd = open(path, O_RDWR);
            error = errno;
            break;
        }
    }
    closedir(dir);
    if (fd < 0)
        errno = error;
    return fd;
}

/**
 * Lock and map the UIO device. Return -1 on failure with errno set.
 */
int mixer_open(struct mixer_hw *hw)
{
    const int fd = open_uio();
    if (fd < 0)
        return -1;
    struct flock lock = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
    if (fcntl(fd, F_SETLK, &lock) < 0) {
        const int error = errno;
        close(fd);
        errno = error;
        return -1;
    }
    void *mapping = mmap(NULL, MAP_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    const int error = errno;
    if (mapping == MAP_FAILED) {
        close(fd);
        errno = error;
        return -1;
    }
    hw->registers = mapping;
    hw->fd = fd;
    const uint32_t id = mixer_read(hw, MIXER_ID);
    hw->has_echo = id == MIXER_ID_V2;
    if (id != MIXER_ID_V1 && !hw->has_echo) {
        mixer_close(hw);
        errno = ENODEV;
        return -1;
    }
    return 0;
}

/**
 * Unmap the registers and release the device lock.
 */
void mixer_close(struct mixer_hw *hw)
{
    munmap((void *)hw->registers, MAP_BYTES);
    close(hw->fd);
}

/**
 * Read a 32-bit register at the given byte offset.
 */
uint32_t mixer_read(const struct mixer_hw *hw, enum mixer_register reg)
{
    return hw->registers[reg / sizeof(uint32_t)];
}

/**
 * Write a full word at the given register byte offset.
 */
void mixer_write(const struct mixer_hw *hw, enum mixer_register reg, uint32_t value)
{
    hw->registers[reg / sizeof(uint32_t)] = value;
}
