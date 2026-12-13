/* SaverHarness: loads a .saver bundle and runs its ScreenSaverView in ordinary
 * titled windows, so a saver can be exercised without starting the system
 * screen saver. Signed with legacy-host.entitlements it runs inside an App
 * Sandbox close to the one the system host (legacyScreenSaver.appex) uses.
 *
 * usage: SaverHarness --saver PATH [--seconds N] [--preview] [--views N]
 *                     [--size WxH] [--cycles N] [--occlude] [--snapshot DIR]
 *                     [--probe-home] [--linger N] [--no-stop] [--term-helper]
 *                     [--exec-probe PROGRAM [ARG ...]]
 * --host-order start-first|window-first|never-start mimics the system host: every view is
 * created with no window first, windows are made at level -2147483625 (below the
 * normal range, as the real host's), and startAnimation comes either before the
 * view is in a window or after it is ordered in. --linger N keeps the host process (and its views) alive N seconds after the last
 * cycle. --no-stop imitates a host that forgets stopAnimation: the windows are
 * ordered out and the views kept, never stopped. --term-helper sends SIGTERM to
 * the first view's helper half way through and reports the restart count.
 *        SaverHarness --window-scan OWNER[,OWNER...] [--seconds N]
 * --exec-probe must be last: the rest of the line is the child command.
 * --window-scan opens nothing: it lists, once a second, the windows of the
 * named processes and every window at level 500 or above.
 * Everything is reported on stderr as "[harness] key=value" lines.
 */
#import <Cocoa/Cocoa.h>
#import <ScreenSaver/ScreenSaver.h>
#import <mach/mach.h>
#import <pwd.h>
#import <signal.h>

static void say(NSString *fmt, ...) NS_FORMAT_FUNCTION(1, 2);
static void say(NSString *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    NSString *s = [[NSString alloc] initWithFormat:fmt arguments:ap];
    va_end(ap);
    fprintf(stderr, "[harness] %s\n", s.UTF8String);
}

/* A view's nczDebugStats dictionary on one line, keys sorted. */
static NSString *stats_line(id view)
{
    if (![view respondsToSelector:@selector(nczDebugStats)]) return @"(no stats)";
    NSDictionary *d = [view performSelector:@selector(nczDebugStats)];
    NSMutableArray *parts = [NSMutableArray array];
    for (NSString *k in [d.allKeys sortedArrayUsingSelector:@selector(compare:)]) [parts addObject:[NSString stringWithFormat:@"%@=%@", k, d[k]]];
    return [parts componentsJoinedByString:@" "];
}

static double footprint_mb(void)
{
    task_vm_info_data_t info;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &count) != KERN_SUCCESS) return -1;
    return info.phys_footprint / 1048576.0;
}

static void spin(double seconds)
{
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
}

/* Window server records for a process: number of windows, their level and size.
 * Level and bounds need no screen recording permission. */
static void report_windows(pid_t pid, NSString *label)
{
    CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionAll, kCGNullWindowID);
    int n = 0;
    for (NSDictionary *w in (__bridge NSArray *)list) {
        if ([w[(id)kCGWindowOwnerPID] intValue] != pid) continue;
        NSDictionary *b = w[(id)kCGWindowBounds];
        say(@"window owner=%@ pid=%d layer=%@ onscreen=%@ alpha=%@ bounds=%@x%@+%@+%@", label, pid, w[(id)kCGWindowLayer],
            w[(id)kCGWindowIsOnscreen] ?: @0, w[(id)kCGWindowAlpha], b[@"Width"], b[@"Height"], b[@"X"], b[@"Y"]);
        n++;
    }
    if (list) CFRelease(list);
    say(@"windows owner=%@ pid=%d count=%d", label, pid, n);
}

/* Once a second for `seconds`: every window that belongs to one of the named
 * processes or sits at or above the given window level. Used during a real
 * saver activation to see which process owns the visible saver window and
 * where a helper's window is stacked. Owner name, level and bounds need no
 * screen recording permission. The list is front to back. */
static void window_scan(NSArray<NSString *> *owners, int minLayer, double seconds)
{
    for (int sample = 0; sample < (int)seconds; sample++) {
        CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionAll, kCGNullWindowID);
        int order = 0;
        for (NSDictionary *w in (__bridge NSArray *)list) {
            order++;
            NSString *owner = w[(id)kCGWindowOwnerName] ?: @"?";
            int layer = [w[(id)kCGWindowLayer] intValue];
            if (![owners containsObject:owner] && layer < minLayer) continue;
            NSDictionary *b = w[(id)kCGWindowBounds];
            if ([b[@"Width"] intValue] < 200 || [b[@"Height"] intValue] < 200) continue; /* skip menu extras and the like */
            say(@"scan t=%d z=%d owner=%@ pid=%@ layer=%d onscreen=%@ alpha=%@ bounds=%@x%@+%@+%@", sample, order, owner, w[(id)kCGWindowOwnerPID], layer,
                w[(id)kCGWindowIsOnscreen] ?: @0, w[(id)kCGWindowAlpha], b[@"Width"], b[@"Height"], b[@"X"], b[@"Y"]);
        }
        if (list) CFRelease(list);
        spin(1.0);
    }
}

static void probe_home(void)
{
    struct passwd *pw = getpwuid(getuid());
    NSString *real = pw && pw->pw_dir ? @(pw->pw_dir) : @"";
    say(@"home env=%s NSHomeDirectory=%@ passwd=%@ container=%s", getenv("HOME") ?: "", NSHomeDirectory(), real,
        getenv("APP_SANDBOX_CONTAINER_ID") ?: "(not sandboxed)");
    NSString *dir = [real stringByAppendingPathComponent:@".config/ncz-screensavers"];
    NSError *e = nil;
    NSArray *names = [[NSFileManager defaultManager] contentsOfDirectoryAtPath:dir error:&e];
    say(@"real-home config dir list: %@", names ? [NSString stringWithFormat:@"ok (%lu entries)", (unsigned long)names.count] : e.localizedDescription);
    NSString *probe = [real stringByAppendingPathComponent:@".ncz-harness-write-probe"];
    BOOL wrote = [@"x" writeToFile:probe atomically:NO encoding:NSUTF8StringEncoding error:&e];
    say(@"real-home write: %@", wrote ? @"allowed" : e.localizedDescription);
    if (wrote) [[NSFileManager defaultManager] removeItemAtPath:probe error:NULL];
    probe = [NSHomeDirectory() stringByAppendingPathComponent:@".ncz-harness-write-probe"];
    wrote = [@"x" writeToFile:probe atomically:NO encoding:NSUTF8StringEncoding error:&e];
    say(@"NSHomeDirectory write: %@", wrote ? @"allowed" : e.localizedDescription);
    if (wrote) [[NSFileManager defaultManager] removeItemAtPath:probe error:NULL];
}

static int exec_probe(NSArray<NSString *> *cmd, double seconds)
{
    NSTask *task = [[NSTask alloc] init];
    task.executableURL = [NSURL fileURLWithPath:cmd[0]];
    task.arguments = [cmd subarrayWithRange:NSMakeRange(1, cmd.count - 1)];
    NSError *e = nil;
    if (![task launchAndReturnError:&e]) {
        say(@"exec-probe launch=FAILED error=%@", e);
        return 1;
    }
    pid_t pid = task.processIdentifier;
    say(@"exec-probe launch=ok pid=%d", pid);
    double step = 1.0;
    for (double t = 0; t < seconds && task.isRunning; t += step) {
        spin(step);
        if (task.isRunning) report_windows(pid, @"child");
    }
    if (task.isRunning) {
        say(@"exec-probe child still running after %.0f s; terminating pid %d", seconds, pid);
        [task terminate];
        [task waitUntilExit];
        say(@"exec-probe result=alive-until-terminated");
    } else {
        say(@"exec-probe result=exited status=%d reason=%ld", task.terminationStatus, (long)task.terminationReason);
    }
    return 0;
}

int main(int argc, const char **argv)
{
    @autoreleasepool {
        NSString *saverPath = nil, *snapshotDir = nil;
        double seconds = 5;
        BOOL preview = NO, occlude = NO, probeHome = NO, noStop = NO, termHelper = NO;
        const char *hostOrder = NULL; /* "start-first" or "window-first": mimic the order the system host uses */
        double linger = 0;
        NSMutableArray *kept = [NSMutableArray array];
        int views = 1, cycles = 1;
        NSSize size = NSMakeSize(640, 360);
        NSMutableArray<NSString *> *probe = nil;
        NSArray<NSString *> *scanOwners = nil;
        for (int i = 1; i < argc; i++) {
            NSString *a = @(argv[i]);
            if ([a isEqual:@"--saver"] && i + 1 < argc) saverPath = @(argv[++i]);
            else if ([a isEqual:@"--seconds"] && i + 1 < argc) seconds = atof(argv[++i]);
            else if ([a isEqual:@"--views"] && i + 1 < argc) views = atoi(argv[++i]);
            else if ([a isEqual:@"--cycles"] && i + 1 < argc) cycles = atoi(argv[++i]);
            else if ([a isEqual:@"--snapshot"] && i + 1 < argc) snapshotDir = @(argv[++i]);
            else if ([a isEqual:@"--size"] && i + 1 < argc) {
                int w = 0, h = 0;
                if (sscanf(argv[++i], "%dx%d", &w, &h) == 2 && w > 0 && h > 0) size = NSMakeSize(w, h);
            } else if ([a isEqual:@"--preview"]) preview = YES;
            else if ([a isEqual:@"--occlude"]) occlude = YES;
            else if ([a isEqual:@"--no-stop"]) noStop = YES;
            else if ([a isEqual:@"--host-order"] && i + 1 < argc) hostOrder = argv[++i];
            else if ([a isEqual:@"--term-helper"]) termHelper = YES;
            else if ([a isEqual:@"--linger"] && i + 1 < argc) linger = atof(argv[++i]);
            else if ([a isEqual:@"--probe-home"]) probeHome = YES;
            else if ([a isEqual:@"--window-scan"] && i + 1 < argc) scanOwners = [@(argv[++i]) componentsSeparatedByString:@","];
            else if ([a isEqual:@"--exec-probe"]) {
                probe = [NSMutableArray array];
                while (++i < argc) [probe addObject:@(argv[i])];
            } else {
                fprintf(stderr, "SaverHarness: unknown argument %s\n", argv[i]);
                return 2;
            }
        }
        if (views < 1 || views > 8 || cycles < 1 || seconds <= 0) return 2;

        NSApplication *app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyAccessory]; /* no Dock icon, no focus steal */
        say(@"pid=%d sandbox=%s macos=%@", getpid(), getenv("APP_SANDBOX_CONTAINER_ID") ?: "none",
            [[NSProcessInfo processInfo] operatingSystemVersionString]);
        if (scanOwners) { window_scan(scanOwners, 500, seconds); return 0; }
        if (probeHome) probe_home();
        if (probe.count) exec_probe(probe, seconds);
        if (!saverPath) return 0;

        NSBundle *bundle = [NSBundle bundleWithPath:saverPath];
        NSError *e = nil;
        if (!bundle || ![bundle loadAndReturnError:&e]) {
            say(@"bundle load=FAILED path=%@ error=%@", saverPath, e);
            return 1;
        }
        Class cls = [bundle principalClass];
        say(@"bundle load=ok principal=%@ isScreenSaverView=%d", NSStringFromClass(cls), [cls isSubclassOfClass:[ScreenSaverView class]]);
        if (![cls isSubclassOfClass:[ScreenSaverView class]]) return 1;

        double base = footprint_mb();
        say(@"footprint start=%.1f MB", base);
        NSArray<NSScreen *> *screens = [NSScreen screens];
        for (int cycle = 0; cycle < cycles; cycle++) {
            __weak ScreenSaverView *weakViews[8] = { nil };
            @autoreleasepool {
                NSMutableArray<NSWindow *> *windows = [NSMutableArray array];
                NSMutableArray<ScreenSaverView *> *live = [NSMutableArray array];
                BOOL mimic = hostOrder != NULL;
                BOOL startFirst = mimic && !strcmp(hostOrder, "start-first");
                BOOL neverStart = mimic && !strcmp(hostOrder, "never-start"); /* the host never calls startAnimation */
                NSMutableArray<ScreenSaverView *> *fresh = [NSMutableArray array];
                if (mimic) /* the host builds all views before any window exists */
                    for (int v = 0; v < views; v++) {
                        ScreenSaverView *view = [[cls alloc] initWithFrame:NSMakeRect(0, 0, size.width, size.height) isPreview:preview];
                        if (!view) { say(@"view %d init=FAILED", v); return 1; }
                        [fresh addObject:view];
                    }
                for (int v = 0; v < views; v++) {
                    /* One window per view, spread over the screens the way the host makes one view per screen. */
                    NSScreen *screen = screens[v % screens.count];
                    NSRect vis = screen.visibleFrame;
                    /* With the screen: argument the rectangle is relative to that screen's origin. */
                    NSRect frame = NSMakeRect(NSMinX(vis) - NSMinX(screen.frame) + 60 + 40 * (v / screens.count),
                                              NSMaxY(vis) - NSMinY(screen.frame) - size.height - 80 - 40 * (v / screens.count), size.width, size.height);
                    NSWindow *w = [[NSWindow alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO screen:screen];
                    w.releasedWhenClosed = NO;
                    w.title = [NSString stringWithFormat:@"SaverHarness %d%@", v, preview ? @" (preview)" : @""];
                    ScreenSaverView *view = mimic ? fresh[v] : [[cls alloc] initWithFrame:NSMakeRect(0, 0, size.width, size.height) isPreview:preview];
                    if (!view) { say(@"view %d init=FAILED", v); return 1; }
                    if (mimic) w.level = -2147483625;
                    if (startFirst) [view startAnimation];
                    w.contentView = view;
                    [w orderFrontRegardless]; /* visible, but never key: the user's focus stays where it is */
                    if (!startFirst && !neverStart) [view startAnimation];
                    [windows addObject:w];
                    [live addObject:view];
                    weakViews[v] = view;
                    say(@"cycle=%d view=%d started asked-screen=%@ window-screen=%@ screen-frame=%@ scale=%.1f animating=%d", cycle, v, screen.localizedName,
                        w.screen.localizedName, NSStringFromRect(screen.frame), w.backingScaleFactor, view.isAnimating);
                }
                spin(0.4);
                for (int v = 0; v < views; v++) say(@"cycle=%d view=%d early %@", cycle, v, stats_line(live[v]));
                double run = seconds;
                if (occlude) {
                    spin(seconds / 3);
                    for (int v = 0; v < views; v++)
                        say(@"cycle=%d view=%d before-occlude %@", cycle, v, stats_line(live[v]));
                    for (NSWindow *w in windows) [w orderOut:nil];
                    say(@"cycle=%d windows ordered out (occluded)", cycle);
                    spin(seconds / 3);
                    for (int v = 0; v < views; v++)
                        say(@"cycle=%d view=%d while-occluded %@", cycle, v, stats_line(live[v]));
                    for (NSWindow *w in windows) [w orderFrontRegardless];
                    run = seconds / 3;
                }
                if (termHelper) {
                    spin(run / 2);
                    int pid = [[live[0] performSelector:@selector(nczDebugStats)][@"engine_pid"] intValue];
                    say(@"cycle=%d term-helper pid=%d", cycle, pid);
                    if (pid > 0) kill(pid, SIGTERM);
                    spin(4);
                    say(@"cycle=%d view=0 after-term %@", cycle, stats_line(live[0]));
                    run = MAX(1.0, run / 2 - 4);
                }
                spin(run);
                report_windows(getpid(), @"harness");
                for (int v = 0; v < views; v++) {
                    ScreenSaverView *view = live[v];
                    say(@"cycle=%d view=%d stats %@", cycle, v, stats_line(view));
                    if (snapshotDir && [view respondsToSelector:@selector(nczDebugSnapshotPNG)]) {
                        NSData *png = [view performSelector:@selector(nczDebugSnapshotPNG)];
                        NSString *out = [snapshotDir stringByAppendingPathComponent:[NSString stringWithFormat:@"snapshot-c%d-v%d%@.png", cycle, v, preview ? @"-preview" : @""]];
                        say(@"cycle=%d view=%d snapshot=%@ bytes=%lu", cycle, v, [png writeToFile:out atomically:YES] ? out : @"WRITE-FAILED", (unsigned long)png.length);
                    }
                    if (noStop) { [kept addObject:view]; [kept addObject:windows[v]]; }
                    else [view stopAnimation];
                }
                if (noStop) {
                    for (NSWindow *w in windows) [w orderOut:nil];
                    say(@"cycle=%d windows ordered out, views NOT stopped", cycle);
                }
                spin(0.3);
                for (int v = 0; v < views; v++)
                    say(@"cycle=%d view=%d after-stop %@", cycle, v, stats_line(live[v]));
                if (!noStop) for (NSWindow *w in windows) { w.contentView = nil; [w close]; }
                [windows removeAllObjects];
                [live removeAllObjects];
            }
            spin(0.5); /* let deferred releases run */
            int alive = 0;
            for (int v = 0; v < views; v++) if (weakViews[v]) alive++;
            say(@"cycle=%d views-still-alive=%d footprint=%.1f MB (start %.1f)", cycle, alive, footprint_mb(), base);
        }
        if (linger > 0) {
            say(@"lingering %.0f s with the host alive", linger);
            spin(linger);
            for (ScreenSaverView *v in kept) if ([v isKindOfClass:[ScreenSaverView class]]) say(@"kept view after-linger %@", stats_line(v));
        }
        say(@"done");
    }
    return 0;
}
