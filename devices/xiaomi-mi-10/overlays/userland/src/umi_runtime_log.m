/*
 * Lightweight rotating runtime logger for Xiaomi Mi 10 (umi) iOS 16.5.
 *
 * Captures live kernel + userspace os_log events via LoggingSupport.framework's
 * OSLogEventLiveStream (the same diagnosticd stream used by syslog_relay) and
 * writes date-stamped 2 MiB rotating log files (keeping at most 5 files):
 *   1) Primary: /private/var/log/umi-runtime/umi-YYYY-MM-DD_HHMMSS.log
 *   2) Mirror:  <LocalStorageFileProvider>/File Provider Storage/Logs/umi-*.log
 *      (visible directly in Files -> On My iPhone -> Logs, owned by mobile:mobile)
 */
#import <Foundation/Foundation.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define PRIMARY_LOG_DIR "/private/var/log/umi-runtime"
#define MAX_FILE_BYTES  (2U * 1024U * 1024U)
#define MAX_FILES       5
#define FLUSH_BUF_CAP   (16U * 1024U)
#define MOBILE_UID      501
#define MOBILE_GID      501

@interface NSObject (UMIOSLogPrivate)
+ (id)liveLocalStore;
- (void)prepareWithCompletionHandler:(void (^)(id source, NSError *error))handler;
- (id)initWithLiveSource:(id)source;
- (void)setFlags:(NSUInteger)flags;
- (void)setEventHandler:(void (^)(id event))handler;
- (void)setInvalidationHandler:(void (^)(NSUInteger reason, id position))handler;
- (void)activate;
- (void)invalidate;
- (NSDate *)date;
- (int)processIdentifier;
- (NSString *)process;
- (NSString *)processImagePath;
- (NSString *)subsystem;
- (NSString *)category;
- (NSString *)composedMessage;
- (unsigned char)logType;
@end

static dispatch_queue_t g_log_queue;
static int g_fd = -1;
static size_t g_file_bytes = 0;
static char g_cur_name[128];
static char g_buf[FLUSH_BUF_CAP];
static size_t g_buf_len = 0;
static BOOL g_dirty_for_mirror = NO;
static pid_t g_my_pid = 0;
static id g_active_stream = nil;

static void ensure_dir(const char *path, mode_t mode, int chown_mobile)
{
    if (mkdir(path, mode) == 0 || errno == EEXIST) {
        chmod(path, mode);
        if (chown_mobile) (void)chown(path, MOBILE_UID, MOBILE_GID);
    }
}

static int cmp_str_asc(const void *a, const void *b)
{
    const char *sa = *(const char * const *)a;
    const char *sb = *(const char * const *)b;
    return strcmp(sa, sb);
}

static void prune_directory(const char *dir_path, size_t max_keep)
{
    DIR *d = opendir(dir_path);
    if (!d) return;

    char **names = NULL;
    size_t count = 0, cap = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        size_t len = strlen(ent->d_name);
        if (strncmp(ent->d_name, "umi-", 4) != 0) continue;
        if (len < 8 || strcmp(ent->d_name + len - 4, ".log") != 0) continue;
        if (count == cap) {
            size_t ncap = cap ? cap * 2 : 16;
            char **nnames = realloc(names, ncap * sizeof(*names));
            if (!nnames) break;
            names = nnames;
            cap = ncap;
        }
        names[count] = strdup(ent->d_name);
        if (names[count]) count++;
    }
    closedir(d);

    if (count > max_keep) {
        qsort(names, count, sizeof(*names), cmp_str_asc);
        size_t to_remove = count - max_keep;
        for (size_t i = 0; i < to_remove; i++) {
            char full[512];
            snprintf(full, sizeof(full), "%s/%s", dir_path, names[i]);
            unlink(full);
        }
    }
    for (size_t i = 0; i < count; i++) free(names[i]);
    free(names);
}

static NSString *find_files_app_logs_dir(void)
{
    NSString *base = @"/private/var/mobile/Containers/Shared/AppGroup";
    NSFileManager *fm = [NSFileManager defaultManager];
    NSArray<NSString *> *entries = [fm contentsOfDirectoryAtPath:base error:nil];
    for (NSString *uuid in entries) {
        NSString *dir = [base stringByAppendingPathComponent:uuid];
        NSString *meta = [dir stringByAppendingPathComponent:@".com.apple.mobile_container_manager.metadata.plist"];
        NSDictionary *dict = [NSDictionary dictionaryWithContentsOfFile:meta];
        if (![dict isKindOfClass:[NSDictionary class]]) continue;
        NSString *ident = dict[@"MCMMetadataIdentifier"];
        if (![ident isEqualToString:@"group.com.apple.FileProvider.LocalStorage"]) continue;
        NSString *storage = [dir stringByAppendingPathComponent:@"File Provider Storage"];
        BOOL isDir = NO;
        if ([fm fileExistsAtPath:storage isDirectory:&isDir] && isDir) {
            return [storage stringByAppendingPathComponent:@"Logs"];
        }
    }
    return nil;
}

static void copy_file_atomic(const char *src_path, const char *dst_path)
{
    int in_fd = open(src_path, O_RDONLY);
    if (in_fd < 0) return;

    char tmp_path[512];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", dst_path);
    int out_fd = open(tmp_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out_fd < 0) {
        close(in_fd);
        return;
    }

    char copybuf[16384];
    ssize_t n;
    while ((n = read(in_fd, copybuf, sizeof(copybuf))) > 0) {
        ssize_t off = 0;
        while (off < n) {
            ssize_t w = write(out_fd, copybuf + off, (size_t)(n - off));
            if (w <= 0) break;
            off += w;
        }
    }
    close(in_fd);
    (void)fchown(out_fd, MOBILE_UID, MOBILE_GID);
    (void)fchmod(out_fd, 0644);
    close(out_fd);
    if (rename(tmp_path, dst_path) != 0) {
        unlink(tmp_path);
    }
}

static void sync_mirror_dir(void)
{
    @autoreleasepool {
        NSString *mirror = find_files_app_logs_dir();
        if (!mirror) return;
        const char *mdir = mirror.fileSystemRepresentation;
        ensure_dir(mdir, 0755, 1);

        DIR *d = opendir(PRIMARY_LOG_DIR);
        if (!d) return;
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            size_t len = strlen(ent->d_name);
            if (strncmp(ent->d_name, "umi-", 4) != 0) continue;
            if (len < 8 || strcmp(ent->d_name + len - 4, ".log") != 0) continue;
            char src[512], dst[512];
            snprintf(src, sizeof(src), "%s/%s", PRIMARY_LOG_DIR, ent->d_name);
            snprintf(dst, sizeof(dst), "%s/%s", mdir, ent->d_name);
            struct stat st_src, st_dst;
            if (stat(src, &st_src) != 0) continue;
            if (stat(dst, &st_dst) == 0 && st_dst.st_size == st_src.st_size &&
                st_dst.st_mtimespec.tv_sec >= st_src.st_mtimespec.tv_sec) {
                continue;
            }
            copy_file_atomic(src, dst);
        }
        closedir(d);
        prune_directory(mdir, MAX_FILES);
        g_dirty_for_mirror = NO;
    }
}

static void flush_buffer_locked(void)
{
    if (g_fd < 0 || g_buf_len == 0) return;
    size_t off = 0;
    while (off < g_buf_len) {
        ssize_t w = write(g_fd, g_buf + off, g_buf_len - off);
        if (w <= 0) break;
        off += (size_t)w;
    }
    g_file_bytes += off;
    g_buf_len = 0;
    g_dirty_for_mirror = YES;
}

static void open_new_log_file_locked(void)
{
    flush_buffer_locked();
    if (g_fd >= 0) {
        close(g_fd);
        g_fd = -1;
    }

    ensure_dir("/private/var/log", 0755, 0);
    ensure_dir(PRIMARY_LOG_DIR, 0755, 0);

    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);

    char base[64];
    strftime(base, sizeof(base), "umi-%Y-%m-%d_%H%M%S", &lt);

    char path[512];
    for (int seq = 0; seq < 100; seq++) {
        if (seq == 0) {
            snprintf(g_cur_name, sizeof(g_cur_name), "%s.log", base);
        } else {
            snprintf(g_cur_name, sizeof(g_cur_name), "%s-%02d.log", base, seq);
        }
        snprintf(path, sizeof(path), "%s/%s", PRIMARY_LOG_DIR, g_cur_name);
        int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
        if (fd >= 0) {
            g_fd = fd;
            g_file_bytes = 0;
            break;
        }
        if (errno != EEXIST) break;
    }
    if (g_fd < 0) {
        snprintf(g_cur_name, sizeof(g_cur_name), "%s.log", base);
        snprintf(path, sizeof(path), "%s/%s", PRIMARY_LOG_DIR, g_cur_name);
        g_fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        g_file_bytes = 0;
    }

    prune_directory(PRIMARY_LOG_DIR, MAX_FILES);
}

static void append_line_locked(const char *line, size_t len)
{
    if (len == 0) return;
    if (g_fd < 0) open_new_log_file_locked();
    if (g_fd < 0) return;

    if (g_file_bytes + g_buf_len + len > MAX_FILE_BYTES) {
        open_new_log_file_locked();
        sync_mirror_dir();
    }

    if (len >= FLUSH_BUF_CAP) {
        flush_buffer_locked();
        size_t off = 0;
        while (off < len) {
            ssize_t w = write(g_fd, line + off, len - off);
            if (w <= 0) break;
            off += (size_t)w;
        }
        g_file_bytes += off;
        g_dirty_for_mirror = YES;
        return;
    }

    if (g_buf_len + len > FLUSH_BUF_CAP) {
        flush_buffer_locked();
    }
    memcpy(g_buf + g_buf_len, line, len);
    g_buf_len += len;
}

static const char *log_type_label(unsigned char t)
{
    switch (t) {
    case 0x00: return "Default";
    case 0x01: return "Info";
    case 0x02: return "Debug";
    case 0x10: return "Error";
    case 0x11: return "Fault";
    default:   return "Notice";
    }
}

static void start_stream(void);

static void schedule_restart(uint64_t delay_sec)
{
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(delay_sec * NSEC_PER_SEC)),
                   g_log_queue, ^{
        start_stream();
    });
}

static void start_stream(void)
{
    Class storeCls = NSClassFromString(@"OSLogEventLiveStore");
    Class streamCls = NSClassFromString(@"OSLogEventLiveStream");
    if (!storeCls || !streamCls) {
        char msg[160];
        int n = snprintf(msg, sizeof(msg), "[umi-runtime-log] LoggingSupport classes unavailable\n");
        if (n > 0) append_line_locked(msg, (size_t)n);
        flush_buffer_locked();
        schedule_restart(10);
        return;
    }

    id store = [storeCls liveLocalStore];
    [store prepareWithCompletionHandler:^(id source, NSError *error) {
        dispatch_async(g_log_queue, ^{
            if (!source || error) {
                char msg[256];
                const char *desc = error ? error.localizedDescription.UTF8String : "nil source";
                int n = snprintf(msg, sizeof(msg),
                    "[umi-runtime-log] liveLocalStore prepare failed: %s\n", desc ? desc : "unknown");
                if (n > 0) append_line_locked(msg, (size_t)n);
                flush_buffer_locked();
                schedule_restart(3);
                return;
            }

            id stream = [[streamCls alloc] initWithLiveSource:source];
            if (!stream) {
                schedule_restart(3);
                return;
            }
            if ([stream respondsToSelector:@selector(setFlags:)]) {
                /* 0 = standard log messages without noisy signposts/debug */
                [stream setFlags:0];
            }
            [stream setEventHandler:^(id event) {
                @autoreleasepool {
                    if (!event) return;
                    int pid = [event processIdentifier];
                    if (pid == g_my_pid) return;

                    NSString *msgObj = [event composedMessage];
                    if (!msgObj || msgObj.length == 0) return;

                    NSString *procObj = [event process];
                    if (!procObj || procObj.length == 0) {
                        NSString *pathObj = [event processImagePath];
                        procObj = pathObj.lastPathComponent ?: @"unknown";
                    }
                    NSString *subObj = [event subsystem];
                    NSString *catObj = [event category];
                    NSDate *dateObj = [event date];
                    double ts = dateObj ? [dateObj timeIntervalSince1970] : (double)time(NULL);
                    time_t sec = (time_t)ts;
                    int ms = (int)((ts - (double)sec) * 1000.0);
                    if (ms < 0) ms = 0;
                    if (ms > 999) ms = 999;

                    struct tm lt;
                    localtime_r(&sec, &lt);
                    char tbuf[32];
                    strftime(tbuf, sizeof(tbuf), "%Y-%m-%d %H:%M:%S", &lt);

                    const char *proc = procObj.UTF8String ?: "unknown";
                    const char *lvl = log_type_label([event logType]);
                    const char *sub = (subObj && subObj.length > 0) ? subObj.UTF8String : NULL;
                    const char *cat = (catObj && catObj.length > 0) ? catObj.UTF8String : NULL;
                    const char *msg = msgObj.UTF8String ?: "";

                    char line[2048];
                    int n;
                    if (sub && cat) {
                        n = snprintf(line, sizeof(line), "%s.%03d %s[%d] <%s> [%s:%s] %s\n",
                                     tbuf, ms, proc, pid, lvl, sub, cat, msg);
                    } else if (sub) {
                        n = snprintf(line, sizeof(line), "%s.%03d %s[%d] <%s> [%s] %s\n",
                                     tbuf, ms, proc, pid, lvl, sub, msg);
                    } else {
                        n = snprintf(line, sizeof(line), "%s.%03d %s[%d] <%s> %s\n",
                                     tbuf, ms, proc, pid, lvl, msg);
                    }
                    if (n <= 0) return;
                    size_t wlen = (size_t)n < sizeof(line) ? (size_t)n : sizeof(line) - 1;
                    if (line[wlen - 1] != '\n') line[wlen - 1] = '\n';

                    NSData *lineData = [NSData dataWithBytes:line length:wlen];
                    dispatch_async(g_log_queue, ^{
                        append_line_locked((const char *)lineData.bytes, lineData.length);
                    });
                }
            }];
            [stream setInvalidationHandler:^(NSUInteger reason, __unused id position) {
                dispatch_async(g_log_queue, ^{
                    char msg[160];
                    int n = snprintf(msg, sizeof(msg),
                        "[umi-runtime-log] stream invalidated (reason=%lu), restarting\n",
                        (unsigned long)reason);
                    if (n > 0) append_line_locked(msg, (size_t)n);
                    flush_buffer_locked();
                    sync_mirror_dir();
                    g_active_stream = nil;
                    schedule_restart(3);
                });
            }];

            g_active_stream = stream;
            [stream activate];

            char banner[160];
            int n = snprintf(banner, sizeof(banner),
                "[umi-runtime-log] live stream active (max=%uB, keep=%d)\n",
                MAX_FILE_BYTES, MAX_FILES);
            if (n > 0) append_line_locked(banner, (size_t)n);
            flush_buffer_locked();
        });
    }];
}

int main(void)
{
    @autoreleasepool {
        g_my_pid = getpid();
        (void)setpriority(PRIO_DARWIN_BG, 0, PRIO_DARWIN_BG);

        dlopen("/System/Library/PrivateFrameworks/LoggingSupport.framework/LoggingSupport",
               RTLD_LAZY | RTLD_GLOBAL);

        g_log_queue = dispatch_queue_create("com.hakios.umi-runtime-log", DISPATCH_QUEUE_SERIAL);

        dispatch_sync(g_log_queue, ^{
            open_new_log_file_locked();
            char hdr[160];
            int n = snprintf(hdr, sizeof(hdr),
                "[umi-runtime-log] started pid=%d dir=%s max=%uB keep=%d\n",
                g_my_pid, PRIMARY_LOG_DIR, MAX_FILE_BYTES, MAX_FILES);
            if (n > 0) append_line_locked(hdr, (size_t)n);
            flush_buffer_locked();
            sync_mirror_dir();
        });

        /* Flush buffer every 2s and mirror to Files app every 10s when dirty */
        __block unsigned tick = 0;
        dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, g_log_queue);
        dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC),
                                  2 * NSEC_PER_SEC, 500 * NSEC_PER_MSEC);
        dispatch_source_set_event_handler(timer, ^{
            flush_buffer_locked();
            tick++;
            if ((tick % 5) == 0 && g_dirty_for_mirror) {
                sync_mirror_dir();
            }
        });
        dispatch_resume(timer);

        dispatch_async(g_log_queue, ^{
            start_stream();
        });

        dispatch_main();
    }
    return 0;
}
