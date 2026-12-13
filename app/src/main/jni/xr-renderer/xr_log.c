// The native half of the file log. Lines go to logcat as they always did,
// and to the file the Java side opened when the user turned it on.
#include <signal.h>

#include "xr_renderer.h"

// Where the Java side put the log, if the user turned it on. Globals rather
// than context fields, since this is configured before any context exists.
static char fileLogPath[512];
static int fileLogLevel = FILE_LOG_OFF;

// Lines wait here for the writer thread. The render and depth threads only
// ever format a line and drop it in, so the file never costs them a syscall,
// and a stuck disk costs them nothing at all. Deep enough for a burst of
// startup lines, shallow enough to be a fixed block of memory.
#define LOG_QUEUE_LINES 256
#define LOG_LINE_MAX 1024
static char logQueue[LOG_QUEUE_LINES][LOG_LINE_MAX];
static int logQueueLens[LOG_QUEUE_LINES];
static int logHead;
static int logCount;
static int logDropped;
// How many lines have gone in and how many have reached the file, so a caller
// that has to know its line landed can wait for exactly that
static unsigned long logEnqueued;
static unsigned long logWritten;
static int logWriterStarted;
static pthread_mutex_t logMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t logLinesReady = PTHREAD_COND_INITIALIZER;
static pthread_cond_t logLineWritten = PTHREAD_COND_INITIALIZER;

// An error is the line most worth having when the process dies a moment later,
// so those wait for the writer, but not longer than this
#define LOG_ERROR_FLUSH_MS 250

// Owned by the writer thread alone. The log is held open rather than reopened
// per line: in the Download folder every open goes through the media provider,
// which measured 339 us on average and 10 ms at worst.
static int logFd = -1;
static ino_t logIno;
static char logOpenPath[512];

/**
 * Appends one line to the file the Java logger is also writing, in a single
 * write so the two writers cannot interleave halfway through a line.
 *
 * The fd is kept across calls, so it has to be checked before each append:
 * when the log fills, the Java side deletes it out from under us, and the fd
 * would go on filling an inode nothing can reach any more. Comparing the
 * inode at the path against the one we opened catches that, and a user
 * deleting the file by hand, for one stat rather than one open. A path that
 * changed under a new session starts the file over the same way.
 */
static void appendLine(const char* path, const char* line, int n) {
    if (logFd >= 0) {
        struct stat current;
        if (strcmp(path, logOpenPath) != 0 || stat(path, &current) != 0
                || current.st_ino != logIno) {
            close(logFd);
            logFd = -1;
        }
    }

    if (logFd < 0) {
        struct stat opened;
        logFd = open(path, O_WRONLY | O_APPEND | O_CREAT, 0644);
        if (logFd < 0 || fstat(logFd, &opened) != 0) {
            if (logFd >= 0) {
                close(logFd);
                logFd = -1;
            }
            // The next line tries again
            return;
        }
        logIno = opened.st_ino;
        strncpy(logOpenPath, path, sizeof(logOpenPath) - 1);
        logOpenPath[sizeof(logOpenPath) - 1] = '\0';
    }

    ssize_t ignored = write(logFd, line, (size_t)n);
    (void)ignored;
}

// Stamps a line the way the Java side stamps its own, so the two read as one
// log. Returns its length, or 0 for a line that would not fit at all.
static int formatLine(char* line, size_t size, char level, const char* fmt, va_list args) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm parts;
    localtime_r(&ts.tv_sec, &parts);

    int n = snprintf(line, size, "%02d-%02d %02d:%02d:%02d.%03d %c xr: ",
                     parts.tm_mon + 1, parts.tm_mday, parts.tm_hour, parts.tm_min,
                     parts.tm_sec, (int)(ts.tv_nsec / 1000000), level);
    if (n < 0 || (size_t)n >= size) {
        return 0;
    }

    size_t room = size - (size_t)n - 1;
    int m = vsnprintf(line + n, room, fmt, args);
    if (m < 0) {
        return 0;
    }
    if ((size_t)m >= room) {
        m = (int)room - 1;
    }
    n += m;
    line[n++] = '\n';
    return n;
}

// Takes lines off the queue one at a time and puts them in the file, holding
// the lock only while it touches the queue
static void* logWriter(void* arg) {
    (void)arg;
    pthread_mutex_lock(&logMutex);
    for (;;) {
        while (logCount == 0) {
            pthread_cond_wait(&logLinesReady, &logMutex);
        }
        char line[LOG_LINE_MAX];
        int n = logQueueLens[logHead];
        memcpy(line, logQueue[logHead], (size_t)n);
        logHead = (logHead + 1) % LOG_QUEUE_LINES;
        logCount--;
        int dropped = logDropped;
        logDropped = 0;
        char path[sizeof(fileLogPath)];
        memcpy(path, fileLogPath, sizeof(path));
        pthread_mutex_unlock(&logMutex);

        if (path[0] != '\0') {
            if (dropped > 0) {
                // Taking that line made room, so the count of what was lost
                // while there was none goes in ahead of it
                char note[128];
                struct timespec ts;
                clock_gettime(CLOCK_REALTIME, &ts);
                struct tm parts;
                localtime_r(&ts.tv_sec, &parts);
                int len = snprintf(note, sizeof(note),
                                   "%02d-%02d %02d:%02d:%02d.%03d W xr: %d log lines dropped\n",
                                   parts.tm_mon + 1, parts.tm_mday, parts.tm_hour, parts.tm_min,
                                   parts.tm_sec, (int)(ts.tv_nsec / 1000000), dropped);
                if (len > 0 && (size_t)len < sizeof(note)) {
                    appendLine(path, note, len);
                }
            }
            appendLine(path, line, n);
        }

        pthread_mutex_lock(&logMutex);
        logWritten++;
        pthread_cond_broadcast(&logLineWritten);
    }
    return NULL;
}

// Caller holds logMutex
static void startWriterLocked(void) {
    if (logWriterStarted) {
        return;
    }
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&thread, &attr, logWriter, NULL) == 0) {
        pthread_setname_np(thread, "XR file log");
        logWriterStarted = 1;
    }
    pthread_attr_destroy(&attr);
}

// Queues one line for the file. Warnings and events go at every level, plain
// info only when the user asked for verbose, and errors wait for the writer
// so they are on disk before whatever comes after them.
static void writeFileLog(int prio, const char* fmt, va_list args) {
    char level;
    if (prio == ANDROID_LOG_ERROR) {
        level = 'E';
    }
    else if (prio == ANDROID_LOG_WARN) {
        level = 'W';
    }
    else if (prio == PRIO_EVENT) {
        level = 'I';
    }
    else if (fileLogLevel >= FILE_LOG_VERBOSE) {
        level = 'V';
    }
    else {
        return;
    }

    char line[LOG_LINE_MAX];
    int n = formatLine(line, sizeof(line), level, fmt, args);
    if (n == 0) {
        return;
    }

    pthread_mutex_lock(&logMutex);
    if (logCount == LOG_QUEUE_LINES) {
        logDropped++;
        pthread_mutex_unlock(&logMutex);
        return;
    }
    int tail = (logHead + logCount) % LOG_QUEUE_LINES;
    memcpy(logQueue[tail], line, (size_t)n);
    logQueueLens[tail] = n;
    logCount++;
    unsigned long mine = ++logEnqueued;
    startWriterLocked();
    pthread_cond_signal(&logLinesReady);

    if (prio == ANDROID_LOG_ERROR && logWriterStarted) {
        struct timespec deadline;
        clock_gettime(CLOCK_REALTIME, &deadline);
        deadline.tv_nsec += LOG_ERROR_FLUSH_MS * 1000000L;
        if (deadline.tv_nsec >= 1000000000L) {
            deadline.tv_sec++;
            deadline.tv_nsec -= 1000000000L;
        }
        while (logWritten < mine) {
            if (pthread_cond_timedwait(&logLineWritten, &logMutex, &deadline) != 0) {
                break;
            }
        }
    }
    pthread_mutex_unlock(&logMutex);
}

void xrLog(int prio, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    __android_log_vprint(prio == PRIO_EVENT ? ANDROID_LOG_INFO : prio, TAG, fmt, args);
    va_end(args);

    if (fileLogLevel == FILE_LOG_OFF || fileLogPath[0] == '\0') {
        return;
    }
    va_start(args, fmt);
    writeFileLog(prio, fmt, args);
    va_end(args);
}

// Points the native log lines at the file the Java side opened. Called before
// init, so there is no context to hang it off yet. The writer notices the new
// path on its next line and moves over to it.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetFileLog(JNIEnv* env, jclass clazz,
                                                             jstring path, jint level) {
    const char* chars = NULL;
    if (path != NULL && level > FILE_LOG_OFF) {
        chars = (*env)->GetStringUTFChars(env, path, NULL);
    }

    pthread_mutex_lock(&logMutex);
    if (chars == NULL) {
        fileLogLevel = FILE_LOG_OFF;
        fileLogPath[0] = '\0';
    }
    else {
        strncpy(fileLogPath, chars, sizeof(fileLogPath) - 1);
        fileLogPath[sizeof(fileLogPath) - 1] = '\0';
        fileLogLevel = level;
    }
    pthread_mutex_unlock(&logMutex);

    if (chars != NULL) {
        (*env)->ReleaseStringUTFChars(env, path, chars);
    }
}

// Last words: one line the app keeps saying what it is in the middle of, the
// depth size and step before a new size's first maps, which a fatal signal
// handler appends to the log before the process goes. The GPU delegate's
// native code can end the process with nothing thrown, and then this line is
// the only thing that says what it was doing. Only async signal safe calls
// in the handler: open, write, close, clock_gettime and sigaction.
#define LAST_WORDS_MAX 240
static char lastWords[LAST_WORDS_MAX];
static volatile sig_atomic_t lastWordsLen;
static const int LAST_WORDS_SIGNALS[] = { SIGSEGV, SIGABRT, SIGBUS, SIGILL, SIGFPE };
#define LAST_WORDS_SIGNAL_COUNT 5
static struct sigaction lastWordsOld[LAST_WORDS_SIGNAL_COUNT];
static int lastWordsInstalled;

// Digits of v into out, returns how many
static int lastWordsDigits(char* out, long v) {
    char tmp[24];
    int n = 0;
    if (v < 0) {
        v = 0;
    }
    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v > 0 && n < (int)sizeof(tmp));
    for (int i = 0; i < n; i++) {
        out[i] = tmp[n - 1 - i];
    }
    return n;
}

static void lastWordsHandler(int sig, siginfo_t* info, void* context) {
    (void)info;
    (void)context;
    int len = lastWordsLen;
    if (fileLogPath[0] != '\0' && len > 0) {
        char line[LAST_WORDS_MAX + 96];
        int n = 0;
        static const char HEAD[] = "-- F xr: fatal signal ";
        memcpy(line, HEAD, sizeof(HEAD) - 1);
        n += (int)sizeof(HEAD) - 1;
        n += lastWordsDigits(line + n, sig);
        static const char AT[] = " at epoch ";
        memcpy(line + n, AT, sizeof(AT) - 1);
        n += (int)sizeof(AT) - 1;
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        n += lastWordsDigits(line + n, (long)ts.tv_sec);
        static const char WHILE[] = " s, last words: ";
        memcpy(line + n, WHILE, sizeof(WHILE) - 1);
        n += (int)sizeof(WHILE) - 1;
        if (len > LAST_WORDS_MAX) {
            len = LAST_WORDS_MAX;
        }
        memcpy(line + n, lastWords, (size_t)len);
        n += len;
        line[n++] = '\n';
        int fd = open(fileLogPath, O_WRONLY | O_APPEND);
        if (fd >= 0) {
            ssize_t ignored = write(fd, line, (size_t)n);
            (void)ignored;
            close(fd);
        }
    }
    // The handler that was there goes back and the signal is left to happen
    // again: a fault repeats on return and abort raises once more, so the
    // system's own crash report is made as it always was
    for (int i = 0; i < LAST_WORDS_SIGNAL_COUNT; i++) {
        if (LAST_WORDS_SIGNALS[i] == sig) {
            sigaction(sig, &lastWordsOld[i], NULL);
        }
    }
}

static void installLastWords(void) {
    if (lastWordsInstalled) {
        return;
    }
    lastWordsInstalled = 1;
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = lastWordsHandler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    for (int i = 0; i < LAST_WORDS_SIGNAL_COUNT; i++) {
        sigaction(LAST_WORDS_SIGNALS[i], &action, &lastWordsOld[i]);
    }
}

// What the app is in the middle of, or null for nothing worth saying. Any
// thread. Written while the handler could read it, at worst a line comes out
// half old, half new, which still says enough.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetLastWords(JNIEnv* env, jclass clazz,
                                                               jstring words) {
    if (words == NULL) {
        lastWordsLen = 0;
        return;
    }
    const char* chars = (*env)->GetStringUTFChars(env, words, NULL);
    if (chars == NULL) {
        return;
    }
    size_t n = strlen(chars);
    if (n > LAST_WORDS_MAX) {
        n = LAST_WORDS_MAX;
    }
    lastWordsLen = 0;
    memcpy(lastWords, chars, n);
    lastWordsLen = (sig_atomic_t)n;
    (*env)->ReleaseStringUTFChars(env, words, chars);
    installLastWords();
}
