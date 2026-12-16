/**
 * File: udp_audio.h
 * Author: Max Pörner
 * Description: UDP formats and the shared playback queue.
 */

#ifndef UDP_AUDIO_H
#define UDP_AUDIO_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stddef.h>

enum { UDP_PORT = 7891, PACKET_SAMPLES_MAX = 512, QUEUE_SAMPLES = 16384 };
enum pcm_format { PCM_S16LE, PCM_S16BE, PCM_S32LE24, PCM_S32BE24 };

struct audio_queue {
    pthread_mutex_t lock;
    int32_t samples[QUEUE_SAMPLES];
    size_t read_index, used;
    uint64_t accepted, rejected, dropped;
};

struct udp_receiver {
    struct audio_queue *queue;
    atomic_bool *stop;
    enum pcm_format format;
    int fd;
    atomic_int error;
};

int audio_format(const char *name, enum pcm_format *format);
int udp_open(uint16_t port);
void *udp_receive(void *context);
size_t audio_pending(struct audio_queue *queue);
size_t audio_take(struct audio_queue *queue, int32_t *samples, size_t max_samples);

#endif
