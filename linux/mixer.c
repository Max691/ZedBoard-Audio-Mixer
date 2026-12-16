/**
 * File: mixer.c
 * Author: Max Pörner
 * Description: Command line and playback threads for the ZedBoard mixer.
 */

#include "mixer_hw.h"
#include "oled.h"
#include "udp_audio.h"

#include <errno.h>
#include <inttypes.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

struct playback {
    const struct mixer_hw *hw;
    struct audio_queue *queue;
    atomic_bool *stop;
};

static volatile sig_atomic_t interrupted;

/**
 * Request shutdown. Leave thread cleanup to the main loop.
 */
static void stop_signal(int signal_number)
{
    (void)signal_number;
    interrupted = 1;
}

/**
 * Feed the hardware FIFO from the playback queue until stopped.
 */
static void *feed_fpga(void *context)
{
    /* With 48 kHz audio, 8192 samples cover about 171 ms of arrival jitter.
     * The short-stream timeout also lets a brief burst reach the FPGA.
     */
    enum { PLAYBACK_PREFILL = 8192, SHORT_STREAM_WAIT_POLLS = 200 };
    struct playback *playback = context;
    int32_t samples[PACKET_SAMPLES_MAX];
    const struct timespec pause = { .tv_nsec = 1000000 };
    unsigned prefill_wait = 0;
    while (!atomic_load(playback->stop)) {
        const uint32_t fifo = mixer_read(playback->hw, FIFO_LEVEL);
        const unsigned level = fifo & FIFO_LEVEL_MASK;
        if (level == 0 && !(fifo & FIFO_PLAYING)) {
            const size_t pending = audio_pending(playback->queue);
            if (pending == 0)
                prefill_wait = 0;
            if (pending == 0 || (pending < PLAYBACK_PREFILL && prefill_wait < SHORT_STREAM_WAIT_POLLS)) {
                prefill_wait += pending != 0;
                nanosleep(&pause, NULL);
                continue;
            }
        }
        prefill_wait = 0;
        if (level < FIFO_TARGET) {
            const size_t space = FIFO_TARGET - level;
            const size_t batch = space < PACKET_SAMPLES_MAX ? space : PACKET_SAMPLES_MAX;
            const size_t count = audio_take(playback->queue, samples, batch);
            for (size_t i = 0; i < count; ++i)
                mixer_write(playback->hw, FIFO_DATA, (uint32_t)samples[i]);
            if (count == PACKET_SAMPLES_MAX)
                continue;
        }
        nanosleep(&pause, NULL);
    }
    return NULL;
}

/**
 * List the commands supported by the loaded bitstream.
 */
static void print_help(const struct mixer_hw *hw)
{
    puts("gain line|udp 0..256   256 = unity");
    puts("bands line|udp 0..7    1 = low, 2 = mid, 4 = high, 7 = bypass");
    if (hw->has_echo)
        puts("echo on|off           switch the 100 ms stereo echo");
    puts("status                gain, bands, FIFO, packet counts and raw stereo ADC");
    puts("help                  show commands");
    puts("quit                  stop receiving and switch off the OLED");
}

/**
 * Report packet counts, FIFO state and a stereo input sample.
 */
static void status(const struct mixer_hw *hw, struct audio_queue *queue)
{
    pthread_mutex_lock(&queue->lock);
    const uint64_t accepted = queue->accepted, rejected = queue->rejected, dropped = queue->dropped;
    const size_t used = queue->used;
    pthread_mutex_unlock(&queue->lock);
    const uint32_t line = mixer_read(hw, LINE_CONTROL);
    const uint32_t udp = mixer_read(hw, UDP_CONTROL);
    const uint32_t fifo = mixer_read(hw, FIFO_LEVEL);
    // Reading LEFT latches RIGHT so both samples come from the same frame.
    const int32_t left = (int32_t)mixer_read(hw, LINE_LEFT);
    const int32_t right = (int32_t)mixer_read(hw, LINE_RIGHT);
    printf("line gain=%u bands=%u, udp gain=%u bands=%u\n",
           line & CONTROL_GAIN_MASK, line >> CONTROL_BANDS_SHIFT,
           udp & CONTROL_GAIN_MASK, udp >> CONTROL_BANDS_SHIFT);
    if (hw->has_echo)
        printf("echo %s\n", mixer_read(hw, ECHO_CONTROL) ? "on" : "off");
    printf("UDP accepted=%" PRIu64 " rejected=%" PRIu64 " software_dropped_samples=%" PRIu64
           " queued=%zu\n", accepted, rejected, dropped, used);
    printf("FPGA fifo=%u playing=%u underruns=%u overflows=%u\n",
           fifo & FIFO_LEVEL_MASK, (fifo & FIFO_PLAYING) != 0,
           mixer_read(hw, FIFO_UNDERRUNS), mixer_read(hw, FIFO_OVERFLOWS));
    printf("ADC samples=%u left=%" PRId32 " right=%" PRId32 "\n", mixer_read(hw, SAMPLE_COUNT), left, right);
}

/**
 * Store a value in the inclusive range or return -1 on bad input.
 */
static int read_number(const char *text, unsigned min, unsigned max, unsigned *value)
{
    char *end;
    if (!text || text[0] < '0' || text[0] > '9')
        return -1;
    errno = 0;
    const unsigned long number = strtoul(text, &end, 10);
    if (*end || errno || number < min || number > max)
        return -1;
    *value = (unsigned)number;
    return 0;
}

/**
 * Split the input line in place. Return false on quit.
 */
static bool command(char *text, const struct mixer_hw *hw, struct audio_queue *queue)
{
    char *rest;
    const char *separator = " \t\r";
    const char *name = strtok_r(text, separator, &rest);
    if (!name)
        return true;
    const char *source = strtok_r(NULL, separator, &rest);
    const char *number = strtok_r(NULL, separator, &rest);
    const bool extra = strtok_r(NULL, separator, &rest) != NULL;
    if (!source && strcmp(name, "help") == 0) {
        print_help(hw);
    } else if (!source && strcmp(name, "status") == 0) {
        status(hw, queue);
    } else if (!source && strcmp(name, "quit") == 0) {
        return false;
    } else if (strcmp(name, "echo") == 0) {
        if (!source || number || (strcmp(source, "on") != 0 && strcmp(source, "off") != 0)) {
            puts("Usage: echo on|off");
        } else if (!hw->has_echo) {
            puts("Echo requires mixer FPGA revision 2.");
        } else {
            mixer_write(hw, ECHO_CONTROL, strcmp(source, "on") == 0);
            printf("echo %s\n", mixer_read(hw, ECHO_CONTROL) ? "on" : "off");
        }
    } else {
        const bool gain = strcmp(name, "gain") == 0;
        const bool bands = strcmp(name, "bands") == 0;
        const bool line = source && strcmp(source, "line") == 0;
        const bool udp = source && strcmp(source, "udp") == 0;
        unsigned value;
        if (extra || (!gain && !bands) || (!line && !udp) ||
            read_number(number, 0, gain ? GAIN_UNITY : ALL_BANDS, &value) < 0) {
            puts("Invalid command. Enter help.");
            return true;
        }
        const enum mixer_register reg = line ? LINE_CONTROL : UDP_CONTROL;
        uint32_t control = mixer_read(hw, reg);
        control = gain ? ((control & ~(uint32_t)CONTROL_GAIN_MASK) | value)
                       : ((control & CONTROL_GAIN_MASK) | (value << CONTROL_BANDS_SHIFT));
        mixer_write(hw, reg, control);
        printf("%s %s %u\n", name, source, value);
    }
    return true;
}

/**
 * Handle console input and OLED updates. Return 0 or an error code.
 */
static int interface(const struct mixer_hw *hw, struct udp_receiver *receiver)
{
    char line[128];
    size_t used = 0;
    bool too_long = false;
    uint32_t shown_line = UINT32_MAX, shown_udp = UINT32_MAX, shown_active = UINT32_MAX;
    struct pollfd input = { .fd = STDIN_FILENO, .events = POLLIN };
    print_help(hw);
    while (!interrupted && !atomic_load(&receiver->error)) {
        const uint32_t line_control = mixer_read(hw, LINE_CONTROL);
        const uint32_t udp_control = mixer_read(hw, UDP_CONTROL);
        const uint32_t active = mixer_read(hw, FIFO_LEVEL) & FIFO_PLAYING;
        if (line_control != shown_line || udp_control != shown_udp || active != shown_active) {
            oled_status(hw, line_control, udp_control, active);
            shown_line = line_control;
            shown_udp = udp_control;
            shown_active = active;
        }
        const int ready = poll(&input, 1, 200);
        if (ready == 0 || (ready < 0 && errno == EINTR))
            continue;
        if (ready < 0)
            return errno;
        char data[128];
        const ssize_t length = read(STDIN_FILENO, data, sizeof(data));
        if (length < 0 && errno == EINTR)
            continue;
        if (length < 0)
            return errno;
        if (length == 0) {
            if (used && !too_long) {
                line[used] = '\0';
                command(line, hw, receiver->queue);
            }
            break;
        }
        for (ssize_t i = 0; i < length; ++i) {
            if (data[i] == '\n') {
                line[used] = '\0';
                if (too_long)
                    puts("Command too long.");
                else if (!command(line, hw, receiver->queue))
                    return 0;
                used = 0;
                too_long = false;
            } else if (used == sizeof(line) - 1) {
                too_long = true;
            } else {
                line[used++] = data[i];
            }
        }
    }
    return atomic_load(&receiver->error);
}

/**
 * Start both workers and release the board on exit.
 */
int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    puts("Max Pörner");
    enum pcm_format format;
    unsigned port = UDP_PORT;
    if (argc < 2 || argc > 3 || audio_format(argv[1], &format) < 0 ||
        (argc == 3 && read_number(argv[2], 1, UINT16_MAX, &port) < 0)) {
        fprintf(stderr, "Usage: %s s16le|s16be|s32le24|s32be24 [port]\n", argv[0]);
        return EXIT_FAILURE;
    }
    struct mixer_hw hw;
    if (mixer_open(&hw) < 0) {
        perror("AUDIO_MIXER UIO");
        return EXIT_FAILURE;
    }
    const int fd = udp_open((uint16_t)port);
    if (fd < 0) {
        perror("UDP bind");
        mixer_close(&hw);
        return EXIT_FAILURE;
    }
    const struct sigaction action = { .sa_handler = stop_signal };
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);

    struct audio_queue queue = { .lock = PTHREAD_MUTEX_INITIALIZER };
    atomic_bool stop = false;
    struct udp_receiver receiver = { .fd = fd, .queue = &queue, .format = format, .stop = &stop };
    struct playback playback = { .hw = &hw, .queue = &queue, .stop = &stop };
    pthread_t network, feeder;
    // Match the FPGA reset gain of one quarter for both sources.
    const uint32_t startup_control = (ALL_BANDS << CONTROL_BANDS_SHIFT)
                                   | (GAIN_UNITY / 4u);
    mixer_write(&hw, FIFO_CLEAR, 1);
    mixer_write(&hw, LINE_CONTROL, startup_control);
    mixer_write(&hw, UDP_CONTROL, startup_control);
    if (hw.has_echo)
        mixer_write(&hw, ECHO_CONTROL, 0);
    int error = pthread_create(&network, NULL, udp_receive, &receiver);
    if (!error) {
        error = pthread_create(&feeder, NULL, feed_fpga, &playback);
        if (!error) {
            oled_start(&hw);
            printf("Listening on UDP %u (%s). LD0 indicates buffered playback.\n", port, argv[1]);
            error = interface(&hw, &receiver);
            atomic_store(&stop, true);
            pthread_join(feeder, NULL);
            oled_stop(&hw);
        }
        atomic_store(&stop, true);
        pthread_join(network, NULL);
    }
    mixer_write(&hw, FIFO_CLEAR, 1);
    close(fd);
    mixer_close(&hw);
    pthread_mutex_destroy(&queue.lock);
    if (error) {
        fprintf(stderr, "Mixer: %s\n", strerror(error));
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
