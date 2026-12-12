#import <AppKit/AppKit.h>
#include "app.h"
#include "common.h"
#include "version.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

// "Get Latest Version…": the only network use of the app, and only when chosen. Each step runs as a
// child process (curl, the update script) watched by dispatch sources on the main queue, so the keyboard
// tap on the main run loop never waits and no networking code is linked in. The state is one flag.

extern char **environ;

// curl gets -q first: ~/.curlrc could turn off certificate checks or send the output elsewhere.

#define CHECK_CURL_TIMEOUT "15"
#define DOWNLOAD_CURL_TIMEOUT "300"
#define DOWNLOAD_MAX_BYTES "52428800" // the app zip is under 1MB
#define MAX_OUTPUT (64 * 1024) // what is kept of a child's stdout; the rest is read and dropped
#define UPDATE_SCRIPT "/Contents/Resources/update.sh" // appended to the bundle path
#define UPDATE_EXIT_UNPACK 11
#define UPDATE_EXIT_SIGNATURE 12
#define UPDATE_EXIT_NOTARIZATION 13
#define UPDATE_EXIT_VERSION 14

static bool busy; // a check or an update is in flight

// exit is the child's exit code, or -1 when it could not be started or did not exit normally.
typedef void (^child_done_t)(int exit, NSData *out);

// Starts args[0] (a full path) and calls done on the main thread once it has exited and, with capture,
// its stdout has been read to the end.
static void run_child(NSArray<NSString *> *args, bool capture, child_done_t done) {
    const char *argv[args.count + 1];
    for (NSUInteger i = 0; i < args.count; i++) argv[i] = args[i].fileSystemRepresentation;
    argv[args.count] = NULL;

    int fds[2] = {-1, -1};
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    if (capture && pipe(fds) == 0) {
        fcntl(fds[0], F_SETFD, FD_CLOEXEC);
        fcntl(fds[0], F_SETFL, O_NONBLOCK);
        fcntl(fds[1], F_SETFD, FD_CLOEXEC);
        posix_spawn_file_actions_adddup2(&fa, fds[1], STDOUT_FILENO);
    } else {
        capture = false;
        posix_spawn_file_actions_addopen(&fa, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    }
    pid_t pid;
    int err = posix_spawn(&pid, argv[0], &fa, NULL, (char *const *)argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    if (fds[1] >= 0) close(fds[1]);
    if (err != 0) {
        fprintf(stderr, "just-desktops: cannot run %s: %s\n", argv[0], strerror(err));
        if (fds[0] >= 0) close(fds[0]);
        done(-1, nil);
        return;
    }

    __block int pending = capture ? 2 : 1;
    __block int code = -1;
    NSMutableData *out = [NSMutableData new];
    // done shows alerts. An alert run from a block of the main queue would hold that queue until it
    // closes, and with it every hotkey action, so done runs from the run loop instead.
    void (^finish)(void) = ^{
        if (--pending != 0) return;
        CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopCommonModes, ^{ done(code, out); });
        CFRunLoopWakeUp(CFRunLoopGetMain());
    };

    dispatch_source_t proc = dispatch_source_create(DISPATCH_SOURCE_TYPE_PROC, (uintptr_t)pid, DISPATCH_PROC_EXIT, dispatch_get_main_queue());
    dispatch_source_set_event_handler(proc, ^{
        int st = 0;
        if (waitpid(pid, &st, 0) == pid && WIFEXITED(st)) code = WEXITSTATUS(st);
        dispatch_source_cancel(proc); // also releases this handler, which holds proc
        finish();
    });
    dispatch_resume(proc);

    if (!capture) return;
    int rfd = fds[0];
    dispatch_source_t rd = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)rfd, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(rd, ^{
        char buf[4096];
        ssize_t n = read(rfd, buf, sizeof buf);
        if (n > 0 && out.length < MAX_OUTPUT) [out appendBytes:buf length:(NSUInteger)n];
        if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) dispatch_source_cancel(rd);
    });
    dispatch_source_set_cancel_handler(rd, ^{
        close(rfd);
        finish();
    });
    dispatch_resume(rd);
}

// Returns the index of the button clicked; the first is the default.
static NSInteger ask(NSString *title, NSString *info, NSArray<NSString *> *buttons) {
    [NSApp activateIgnoringOtherApps:YES];
    NSAlert *a = [NSAlert new];
    a.messageText = title;
    a.informativeText = info;
    for (NSString *b in buttons) [a addButtonWithTitle:b];
    return [a runModal] - NSAlertFirstButtonReturn;
}

static void open_releases(void) {
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@JD_RELEASES_URL]];
}

static void give_up(NSString *title, NSString *reason) {
    busy = false;
    if (ask(title, reason, @[ @"Open Releases Page", @"OK" ]) == 0) open_releases();
}

static void update_failed(NSString *reason) {
    give_up(@"Could not update just-desktops", reason);
}

static void remove_dir(NSString *dir) {
    NSError *err = nil;
    if (![NSFileManager.defaultManager removeItemAtPath:dir error:&err])
        fprintf(stderr, "just-desktops: cannot remove %s: %s\n", dir.fileSystemRepresentation, err.localizedDescription.UTF8String);
}

static NSString *verify_failure(int code) {
    switch (code) {
    case UPDATE_EXIT_UNPACK: return @"The download could not be unpacked.";
    case UPDATE_EXIT_SIGNATURE: return @"The download is not signed by the just-desktops developer.";
    case UPDATE_EXIT_NOTARIZATION: return @"The download is not notarized by Apple.";
    case UPDATE_EXIT_VERSION: return @"The download is not the expected version.";
    default: return @"The update could not be prepared.";
    }
}

// Checks the downloaded app with the bundled script, then hands over to its swap step and exits.
static void verify_and_swap(NSString *dir, NSString *script, NSString *version) {
    NSArray *args = @[ @"/bin/sh", script, @"verify", [dir stringByAppendingPathComponent:@"update.zip"], version, @JD_VERSION, @JD_TEAM_ID, dir ];
    run_child(args, false, ^(int code, NSData *out) {
        (void)out;
        if (code == 0 && jd_update(script.fileSystemRepresentation, [dir stringByAppendingPathComponent:@"new/just-desktops.app"].fileSystemRepresentation)) return;
        remove_dir(dir);
        update_failed(code == 0 ? @"The update could not be started." : verify_failure(code));
    });
}

// Refuses where the swap could not work, then downloads into a private directory and verifies.
static void start_update(NSString *version) {
    char app[PATH_MAX], tmp[PATH_MAX];
    if (!jd_app_path(app, sizeof app)) return update_failed(@"The location of just-desktops is unknown.");
    NSString *bundle = @(app);
    if ([bundle containsString:@"/AppTranslocation/"])
        return update_failed(@"just-desktops was opened from a download. Move it to the Applications folder and open it again.");
    if (access(bundle.stringByDeletingLastPathComponent.fileSystemRepresentation, W_OK) != 0 || access(app, W_OK) != 0)
        return update_failed(@"The folder just-desktops is in cannot be changed.");
    if (!jd_temp_path("update.XXXXXX", tmp, sizeof tmp) || !mkdtemp(tmp)) // mode 0700
        return update_failed(@"A folder for the download could not be made.");

    NSString *dir = @(tmp);
    NSString *url = [NSString stringWithFormat:@JD_DOWNLOAD_URL, version.UTF8String, version.UTF8String];
    NSArray *args = @[ @"/usr/bin/curl", @"-q", @"-fsSL", @"--max-filesize", @DOWNLOAD_MAX_BYTES, @"--proto", @"=https", @"--proto-redir", @"=https", @"--max-time", @DOWNLOAD_CURL_TIMEOUT,
                       @"-o", [dir stringByAppendingPathComponent:@"update.zip"], url ];
    run_child(args, false, ^(int code, NSData *out) {
        (void)out;
        if (code != 0) {
            remove_dir(dir);
            return update_failed(@"The download failed.");
        }
        verify_and_swap(dir, [bundle stringByAppendingString:@UPDATE_SCRIPT], version);
    });
}

static void answer_check(int code, NSData *out) {
    version_t latest, mine;
    if (code != 0) return give_up(@"Could not check for updates", @"The request to GitHub failed.");
    NSString *headers = [[NSString alloc] initWithData:out encoding:NSISOLatin1StringEncoding];
    if (!version_from_headers(headers.UTF8String, &latest)) return give_up(@"Could not check for updates", @"GitHub did not name a latest release.");
    if (!version_parse(JD_VERSION, &mine)) return give_up(@"Could not check for updates", @"The running version is not X.Y.Z.");

    NSString *l = [NSString stringWithFormat:@"%d.%d.%d", latest.major, latest.minor, latest.patch];
    if (version_compare(latest, mine) <= 0) {
        busy = false;
        ask(@"just-desktops is up to date", [NSString stringWithFormat:@"%s is the latest version.", JD_VERSION], @[ @"OK" ]);
        return;
    }
    NSString *info = [NSString stringWithFormat:@"You have %s. Updating restarts just-desktops.", JD_VERSION];
    if (ask([NSString stringWithFormat:@"just-desktops %@ is available", l], info, @[ @"Update", @"Not Now" ]) != 0) {
        busy = false;
        return;
    }
    start_update(l);
}

void app_check_update(void) {
    if (busy) return;
    busy = true;
    NSArray *args = @[ @"/usr/bin/curl", @"-q", @"-sI", @"--proto", @"=https", @"--max-time", @CHECK_CURL_TIMEOUT, @JD_RELEASES_URL ];
    run_child(args, true, ^(int code, NSData *out) { answer_check(code, out); });
}
