/**
 * File: udp_audio.c
 * Author: Max Pörner
 * Description: Decode mono PCM packets and buffer samples for playback.
 */

#include "udp_audio.h"

#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdbool.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/**
 * Map a command line name to a PCM format or return -1.
 */
int audio_format(const char *name, enum pcm_format *format)
{
    static const char *const names[] = { "s16le", "s16be", "s32le24", "s32be24" };
    for (unsigned i = 0; i < sizeof(names) / sizeof(*names); ++i) {
        if (strcmp(name, names[i]) == 0) {
            *format = (enum pcm_format)i;
            return 0;
        }
    }
    return -1;
}

/**
 * Bind a nonblocking IPv4 socket. Return its descriptor or -1.
 */
int udp_open(uint16_t port)
{
    const struct sockaddr_in address = {
        .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_ANY)
    };
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -1;
    const int receive_buffer = 128 * 1024;
    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0 ||
        setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &receive_buffer, sizeof(receive_buffer)) < 0 ||
        bind(fd, (const struct sockaddr *)&address, sizeof(address)) < 0) {
        const int error = errno;
        close(fd);
        errno = error;
        return -1;
    }
    return fd;
}

/**
 * Convert one packet to signed 24-bit PCM. Return 0 if malformed.
 */
static size_t decode(enum pcm_format format, const uint8_t *packet, size_t size, int32_t *samples)
{
    const bool pcm16 = format == PCM_S16LE || format == PCM_S16BE;
    const bool big_endian = format == PCM_S16BE || format == PCM_S32BE24;
    const size_t width = pcm16 ? 2 : 4;
    enum { PCM24_PACKET_SAMPLES = 64 };
    const size_t count = pcm16 ? PACKET_SAMPLES_MAX : PCM24_PACKET_SAMPLES;
    if (size != width * count)
        return 0;
    for (size_t sample = 0; sample < count; ++sample, packet += width) {
        uint32_t word = 0;
        for (size_t byte = 0; byte < width; ++byte) {
            const size_t index = big_endian ? byte : width - byte - 1;
            word = (word << 8) | packet[index];
        }
        if (pcm16) {
            const int32_t value = word < 0x8000 ? (int32_t)word : (int32_t)word - 0x10000;
            samples[sample] = value * 256;
        } else {
            // A 24-bit sample must be sign-extended to the full 32-bit word.
            const uint32_t pcm = word & 0xFFFFFF;
            const uint32_t extension = pcm < 0x800000 ? 0 : 0xFF000000;
            if (word != (pcm | extension))
                return 0;
            samples[sample] = (int32_t)pcm - (extension ? 0x1000000 : 0);
        }
    }
    return count;
}

/**
 * Drop the entire packet if it would overrun the ring buffer.
 */
static void queue_packet(struct audio_queue *queue, const int32_t *samples, size_t count)
{
    pthread_mutex_lock(&queue->lock);
    if (count == 0) {
        ++queue->rejected;
    } else {
        ++queue->accepted;
        if (count > QUEUE_SAMPLES - queue->used) {
            queue->dropped += count;
        } else {
            size_t index = (queue->read_index + queue->used) % QUEUE_SAMPLES;
            for (size_t i = 0; i < count; ++i) {
                queue->samples[index] = samples[i];
                index = (index + 1) % QUEUE_SAMPLES;
            }
            queue->used += count;
        }
    }
    pthread_mutex_unlock(&queue->lock);
}

/**
 * Return the number of samples currently queued in software.
 */
size_t audio_pending(struct audio_queue *queue)
{
    pthread_mutex_lock(&queue->lock);
    const size_t count = queue->used;
    pthread_mutex_unlock(&queue->lock);
    return count;
}

/**
 * Copy and remove up to max_samples. Return the number copied.
 */
size_t audio_take(struct audio_queue *queue, int32_t *samples, size_t max_samples)
{
    pthread_mutex_lock(&queue->lock);
    const size_t count = max_samples < queue->used ? max_samples : queue->used;
    for (size_t i = 0; i < count; ++i) {
        samples[i] = queue->samples[queue->read_index];
        queue->read_index = (queue->read_index + 1) % QUEUE_SAMPLES;
    }
    queue->used -= count;
    pthread_mutex_unlock(&queue->lock);
    return count;
}

/**
 * Receive until stopped. Save socket errors in the receiver.
 */
void *udp_receive(void *context)
{
    struct udp_receiver *receiver = context;
    struct pollfd descriptor = { .fd = receiver->fd, .events = POLLIN };
    // Keep an extra byte so oversized datagrams fail the length check.
    uint8_t packet[PACKET_SAMPLES_MAX * sizeof(int16_t) + 1];
    int32_t samples[PACKET_SAMPLES_MAX];
    while (!atomic_load(receiver->stop)) {
        const int ready = poll(&descriptor, 1, 100);
        if (ready == 0)
            continue;
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            atomic_store(&receiver->error, errno);
            break;
        }
        if (!(descriptor.revents & POLLIN)) {
            atomic_store(&receiver->error, EIO);
            break;
        }
        const ssize_t length = recv(receiver->fd, packet, sizeof(packet), 0);
        if (length < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            atomic_store(&receiver->error, errno);
            break;
        }
        queue_packet(receiver->queue, samples, decode(receiver->format, packet, (size_t)length, samples));
    }
    return NULL;
}
