/* SPDX-License-Identifier: Apache-2.0
 *
 * Store build screen saver mode. A Mac App Store app may not install a system
 * screen saver, so the store bundle carries a launch agent
 * (Contents/Library/LaunchAgents, registered from Settings with SMAppService)
 * that runs this binary with --idle-watch. The watcher has an icon in the menu
 * bar and no window: it polls the system idle time and, after the minutes set in
 * Settings, starts the view with --saver (full screen, closes on any input, lets
 * the display sleep). It re-arms only after the user has been active again, so a
 * view that exits while the user is still away is not restarted in a loop.
 *
 * With the icon the helper counts as a running copy of the app, so macOS sends it
 * the request when the user opens NCZ Black Hole. It passes that on to a new copy.
 *
 * The registration can go stale. macOS stores a launch constraint with it that
 * names the kind of signature the app had (TestFlight, App Store, Developer ID).
 * When a copy signed another way replaces the app, launchd refuses to start the
 * helper (exit 78, "Could not find and/or execute program"), SMAppService still
 * reports it as enabled, and registering again changes nothing: only removing and
 * adding it does, and that keeps the old constraint too until launchd has tried
 * and failed to start the helper. So the app remembers which build it registered,
 * the helper holds a lock while it runs, which shows whether it really started,
 * and the repair is repeated a few times. */
#import <Cocoa/Cocoa.h>
#import <Security/Security.h>
#import <ServiceManagement/ServiceManagement.h>
#include "bh_settings_mac.h"
#include "bh_idle_mac.h"
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <os/log.h>
#include <signal.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

#define POLL_SECONDS 5
#define ACTIVE_SECONDS 3.0 /* idle below this counts as the user being back */

static double idle_seconds(void)
{
    return CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateHIDSystemState, kCGAnyInputEventType);
}

static BOOL screen_locked_or_asleep(void)
{
    BOOL locked = NO;
    CFDictionaryRef s = CGSessionCopyCurrentDictionary();
    if (s) {
        /* Documented session keys only. A locked screen covers any app window, so
         * starting the view there only costs a little GPU until the user is back. */
        CFBooleanRef on = CFDictionaryGetValue(s, kCGSessionOnConsoleKey);
        if (on && CFGetTypeID(on) == CFBooleanGetTypeID() && !CFBooleanGetValue(on)) locked = YES; /* fast user switch away */
        CFRelease(s);
    } else locked = YES; /* no GUI session */
    return locked || CGDisplayIsAsleep(CGMainDisplayID());
}

/* The view (or the settings window) already open counts as in use. */
static BOOL app_running(void)
{
    NSString *bid = NSBundle.mainBundle.bundleIdentifier;
    if (!bid.length) return NO;
    for (NSRunningApplication *a in [NSRunningApplication runningApplicationsWithBundleIdentifier:bid])
        if (a.processIdentifier != getpid() && !a.terminated) return YES;
    return NO;
}

/* Run this binary with one argument, in a process group of its own: launchd ends
 * the helper's group together with the helper. done runs on the main queue. */
static pid_t run_self(const char *arg, void (^done)(void))
{
    char exe[4096];
    uint32_t sz = sizeof exe;
    if (_NSGetExecutablePath(exe, &sz) != 0) return -1;
    char *argv[] = { exe, (char *)arg, NULL };
    pid_t pid = -1;
    posix_spawnattr_t at;
    if (posix_spawnattr_init(&at) != 0) return -1;
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);
    int rc = posix_spawn(&pid, exe, NULL, &at, argv, environ);
    posix_spawnattr_destroy(&at);
    if (rc != 0) return -1;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        int status;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
        if (done) dispatch_async(dispatch_get_main_queue(), done);
    });
    return pid;
}

/* ---- registration ---- */

#define IDLE_IDENTITY @"IdleAgentIdentity" /* build the helper was registered for */
/* Repairs of a helper that did not start. They are limited, as macOS notifies the user at each one. */
#define IDLE_REPAIRED @"IdleAgentRepaired" /* time of the last one */
#define IDLE_REPAIRS @"IdleAgentRepairs"   /* how many in a row */
#define MAX_REPAIRS 3
#define REPAIR_PAUSE (24 * 3600.0)         /* before starting over */
#define START_SECONDS 20 /* launchd waits up to 10 s between two starts */
#define REGISTER_TRIES 8

static _Atomic int g_not_starting;

bh_idle_action bh_idle_mac_plan(BOOL want, SMAppServiceStatus status, BOOL same_build)
{
    BOOL absent = status == SMAppServiceStatusNotRegistered || status == SMAppServiceStatusNotFound;
    if (!want) return absent ? BH_IDLE_NONE : BH_IDLE_REMOVE;
    if (absent) return BH_IDLE_ADD;
    if (status == SMAppServiceStatusRequiresApproval) return BH_IDLE_NONE; /* turned off in System Settings: the user's choice */
    return same_build ? BH_IDLE_VERIFY : BH_IDLE_READD;
}

BOOL bh_idle_mac_available(void)
{
    NSString *p = [NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"Contents/Library/LaunchAgents/" BH_IDLE_AGENT];
    return [NSFileManager.defaultManager fileExistsAtPath:p];
}

SMAppService *bh_idle_mac_service(void)
{
    return [SMAppService agentServiceWithPlistName:BH_IDLE_AGENT];
}

/* Bundle version and code directory hash, which differs for each build and signature. */
static NSString *build_identity(void)
{
    NSString *hash = @"unsigned";
    SecCodeRef code = NULL;
    CFDictionaryRef info = NULL;
    if (SecCodeCopySelf(kSecCSDefaultFlags, &code) == errSecSuccess &&
        SecCodeCopySigningInformation((SecStaticCodeRef)code, kSecCSDefaultFlags, &info) == errSecSuccess) {
        NSData *d = ((__bridge NSDictionary *)info)[(__bridge NSString *)kSecCodeInfoUnique];
        if ([d isKindOfClass:NSData.class] && d.length) {
            NSMutableString *s = [NSMutableString string];
            for (NSUInteger i = 0; i < d.length; i++) [s appendFormat:@"%02x", ((const unsigned char *)d.bytes)[i]];
            hash = s;
        }
    }
    if (info) CFRelease(info);
    if (code) CFRelease(code);
    return [NSString stringWithFormat:@"%@ %@", [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"] ?: @"0", hash];
}

static int open_lock(NSString *name)
{
    NSString *dir = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES).firstObject;
    if (!dir) return -1;
    dir = [dir stringByAppendingPathComponent:@"NCZ Black Hole"];
    [NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
    return open([dir stringByAppendingPathComponent:name].fileSystemRepresentation, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
}

static BOOL take_lock(int fd, int how)
{
    int r;
    while ((r = flock(fd, how)) != 0 && errno == EINTR) {}
    return r == 0;
}

/* Whether a helper holds its lock. When that cannot be told, say yes, so nothing is repaired on a guess. */
static BOOL helper_running(void)
{
    int fd = open_lock(@"idle-watch.lock");
    if (fd < 0) return YES;
    BOOL got = take_lock(fd, LOCK_SH | LOCK_NB);
    BOOL running = !got && errno == EWOULDBLOCK;
    if (!got && !running) running = YES;
    close(fd);
    return running;
}

/* One process at a time changes the registration: each display has its own process. */
static void with_registration(void (^body)(void))
{
    int fd = open_lock(@"idle-agent.lock");
    if (fd >= 0) take_lock(fd, LOCK_EX);
    body();
    if (fd >= 0) close(fd);
}

static BOOL same_build(void)
{
    return [[NSUserDefaults.standardUserDefaults stringForKey:IDLE_IDENTITY] isEqualToString:build_identity()];
}

/* NSLog text is hidden in the system log. */
static void note(NSString *s)
{
    os_log(OS_LOG_DEFAULT, "idle helper: %{public}s", s.UTF8String);
}

static void forget_repairs(void)
{
    [NSUserDefaults.standardUserDefaults removeObjectForKey:IDLE_REPAIRED];
    [NSUserDefaults.standardUserDefaults removeObjectForKey:IDLE_REPAIRS];
}

static NSError *perform(bh_idle_action a)
{
    SMAppService *svc = bh_idle_mac_service();
    NSUserDefaults *d = NSUserDefaults.standardUserDefaults;
    NSError *e = nil;
    if (a == BH_IDLE_REMOVE || a == BH_IDLE_READD) {
        BOOL ok = [svc unregisterAndReturnError:&e];
        if (a == BH_IDLE_REMOVE) {
            note([@"removed: " stringByAppendingString:ok ? @"ok" : e.localizedDescription ?: @"failed"]);
            if (ok) [d removeObjectForKey:IDLE_IDENTITY];
            return ok ? nil : e;
        }
        /* A failed removal shows up as a failure to add or start it below. */
    }
    if (a == BH_IDLE_ADD || a == BH_IDLE_READD) {
        BOOL ok = NO;
        for (int i = 0; i < REGISTER_TRIES && !ok; i++) {
            if (i) usleep(250000); /* macOS may still be removing the old entry */
            e = nil;
            ok = [svc registerAndReturnError:&e];
            /* Registering an entry that waits for approval reports an error, but it is in place. */
            if (!ok && svc.status == SMAppServiceStatusRequiresApproval) ok = YES;
        }
        note([a == BH_IDLE_ADD ? @"registered: " : @"registered again: " stringByAppendingString:ok ? @"ok" : e.localizedDescription ?: @"failed"]);
        if (!ok) return e ?: [NSError errorWithDomain:NSPOSIXErrorDomain code:EIO userInfo:nil];
        [d setObject:build_identity() forKey:IDLE_IDENTITY];
        CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication); /* the caller may replace this process */
    }
    return nil;
}

NSError *bh_idle_mac_commit(BOOL want)
{
    __block NSError *e = nil;
    with_registration(^{
        [NSUserDefaults.standardUserDefaults removeObjectForKey:BH_IDLE_QUIT];
        bh_idle_action a = bh_idle_mac_plan(want, bh_idle_mac_service().status, same_build());
        if (a == BH_IDLE_VERIFY) a = helper_running() ? BH_IDLE_NONE : BH_IDLE_READD;
        e = perform(a);
        forget_repairs();
        if (!e) g_not_starting = 0;
    });
    return e;
}

BOOL bh_idle_mac_not_starting(void)
{
    return g_not_starting != 0;
}

/* Look again once launchd had time to start the helper, and repair the registration if it did not. */
static void verify_later(void)
{
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, START_SECONDS * (int64_t)NSEC_PER_SEC),
                   dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        __block BOOL again = NO;
        with_registration(^{
            NSUserDefaults *d = NSUserDefaults.standardUserDefaults;
            BOOL want = [d boolForKey:BH_IDLE_ENABLED];
            if ([d boolForKey:BH_IDLE_QUIT] || bh_idle_mac_plan(want, bh_idle_mac_service().status, same_build()) != BH_IDLE_VERIFY || helper_running()) {
                g_not_starting = 0;
                forget_repairs();
                return;
            }
            NSDate *last = [d objectForKey:IDLE_REPAIRED];
            double ago = [last isKindOfClass:NSDate.class] ? -last.timeIntervalSinceNow : REPAIR_PAUSE;
            NSInteger done = ago >= 0 && ago < REPAIR_PAUSE ? [d integerForKey:IDLE_REPAIRS] : 0;
            g_not_starting = 1;
            if (done >= MAX_REPAIRS) {
                note(@"registered but not running");
                return;
            }
            [d setInteger:done + 1 forKey:IDLE_REPAIRS];
            [d setObject:NSDate.date forKey:IDLE_REPAIRED];
            again = perform(BH_IDLE_READD) == nil;
        });
        if (again) verify_later();
    });
}

void bh_idle_mac_check(void)
{
    if (!bh_idle_mac_available()) return;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        __block BOOL verify = NO;
        with_registration(^{
            bh_idle_action a = bh_idle_mac_plan([NSUserDefaults.standardUserDefaults boolForKey:BH_IDLE_ENABLED],
                                                bh_idle_mac_service().status, same_build());
            NSError *e = nil;
            if (a == BH_IDLE_ADD || a == BH_IDLE_READD) forget_repairs(); /* another build: start over */
            if (a != BH_IDLE_VERIFY) e = perform(a);
            verify = !e && (a == BH_IDLE_VERIFY || a == BH_IDLE_ADD || a == BH_IDLE_READD);
            if (e && a != BH_IDLE_REMOVE) g_not_starting = 1;
        });
        if (verify) verify_later();
    });
}

/* ---- the view it starts ---- */

void bh_mac_activate(void)
{
    [NSApp activateIgnoringOtherApps:YES];
    [NSRunningApplication.currentApplication activateWithOptions:NSApplicationActivateAllWindows];
}

void bh_idle_mac_cover(void *nswindow, int main_display)
{
    NSWindow *w = (__bridge NSWindow *)nswindow;
    if (!w) return;
    static BOOL started;
    if (!started) {
        started = YES;
        w.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary |
                               NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle;
        NSApp.presentationOptions = NSApplicationPresentationHideDock | NSApplicationPresentationHideMenuBar;
        if (main_display) {
            bh_mac_activate();
            [w makeKeyAndOrderFront:nil];
            CGDisplayHideCursor(kCGNullDirectDisplay);
        }
    } else if (w.level == NSScreenSaverWindowLevel) return;
    w.level = NSScreenSaverWindowLevel;
    [w orderFrontRegardless];
}

/* ---- the helper ---- */

/* Disarmed, the helper waits for input made after `since` (its own start, or the
 * launch of the view): the input that dismissed the view counts, however long the
 * user stays away afterwards. */
BOOL bh_idle_mac_step(bh_idle_state *s, bh_idle_input in)
{
    if (!in.on || in.paused) return NO;
    NSInteger mins = in.minutes < 1 ? 5 : in.minutes > 120 ? 120 : in.minutes;
    if (!s->armed) {
        if (in.idle < ACTIVE_SECONDS || in.idle < in.now - s->since) s->armed = YES;
        return NO;
    }
    if (in.idle < mins * 60.0 || in.busy) return NO;
    s->since = in.now;
    s->armed = NO;
    return YES;
}

/* The hole with its ring and the disk across it. A template image: macOS draws
 * it dark or light to suit the menu bar. */
static NSImage *menu_bar_icon(void)
{
    NSImage *i = [NSImage imageWithSize:NSMakeSize(18, 18) flipped:NO drawingHandler:^BOOL(NSRect r) {
        (void)r;
        [NSColor.blackColor set];
        NSBezierPath *ring = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(3.9, 3.9, 10.2, 10.2)];
        ring.lineWidth = 2.0;
        [ring stroke];
        NSBezierPath *disk = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(0.4, 7.3, 17.2, 3.0)];
        NSGraphicsContext *g = NSGraphicsContext.currentContext;
        g.compositingOperation = NSCompositingOperationClear; /* a gap, so the disk passes in front */
        disk.lineWidth = 1.8;
        [disk stroke];
        g.compositingOperation = NSCompositingOperationSourceOver;
        [disk fill];
        return YES;
    }];
    i.template = YES;
    i.accessibilityDescription = @"NCZ Black Hole";
    return i;
}

@interface BHIdleHelper : NSObject <NSApplicationDelegate, NSMenuDelegate>
@property NSStatusItem *item;
@property NSMenuItem *pauseItem;
@property NSTimer *timer;
@property id activity;
@property bh_idle_state state;
@property BOOL viewing, configuring, shown;
@end

@implementation BHIdleHelper
- (NSMenu *)menu
{
    NSMenu *m = [NSMenu new];
    m.delegate = self;
    m.autoenablesItems = NO;
    [m addItemWithTitle:@"Start Now" action:@selector(startNow:) keyEquivalent:@""];
    [m addItemWithTitle:@"Settings\u2026" action:@selector(settings:) keyEquivalent:@""];
    [m addItem:NSMenuItem.separatorItem];
    self.pauseItem = [m addItemWithTitle:@"Pause Idle Start" action:@selector(pause:) keyEquivalent:@""];
    [m addItem:NSMenuItem.separatorItem];
    [m addItemWithTitle:@"Quit" action:@selector(quit:) keyEquivalent:@""];
    for (NSMenuItem *i in m.itemArray) i.target = self;
    return m;
}

- (void)refresh
{
    BOOL paused = [NSUserDefaults.standardUserDefaults boolForKey:BH_IDLE_PAUSED];
    self.pauseItem.state = paused ? NSControlStateValueOn : NSControlStateValueOff;
    self.item.button.appearsDisabled = paused;
    self.item.button.toolTip = paused ? @"NCZ Black Hole: idle start is paused" : @"NCZ Black Hole";
}

- (void)menuNeedsUpdate:(NSMenu *)m
{
    (void)m;
    [self refresh];
}

- (void)applicationDidFinishLaunching:(NSNotification *)n
{
    (void)n;
    self.item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
    self.item.button.image = menu_bar_icon();
    self.item.menu = [self menu];
    [self refresh];
    [NSDistributedNotificationCenter.defaultCenter addObserver:self selector:@selector(settingsShown:)
        name:BH_SETTINGS_SHOWN object:NSBundle.mainBundle.bundleIdentifier
        suspensionBehavior:NSNotificationSuspensionBehaviorDeliverImmediately];
    self.state = (bh_idle_state){ idle_seconds() < ACTIVE_SECONDS, CFAbsoluteTimeGetCurrent() };
    /* App Nap would stretch the timer to minutes. Sleep stays allowed. */
    self.activity = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                                                                 reason:@"Watching for inactivity"];
    self.timer = [NSTimer scheduledTimerWithTimeInterval:POLL_SECONDS target:self selector:@selector(tick:) userInfo:nil repeats:YES];
    self.timer.tolerance = 1;
}

- (void)tick:(NSTimer *)t
{
    (void)t;
    if (self.viewing) return;
    CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication);
    [self refresh];
    NSUserDefaults *d = NSUserDefaults.standardUserDefaults;
    double idle = idle_seconds();
    bh_idle_state s = self.state;
    BOOL go = bh_idle_mac_step(&s, (bh_idle_input){
        .now = CFAbsoluteTimeGetCurrent(), .idle = idle, .minutes = [d integerForKey:BH_IDLE_MINUTES],
        .on = [d boolForKey:BH_IDLE_ENABLED], .paused = [d boolForKey:BH_IDLE_PAUSED],
        .busy = idle >= 60.0 && (screen_locked_or_asleep() || app_running()) });
    self.state = s;
    if (go) [self view];
}

- (void)view
{
    if (self.viewing) return;
    setenv("NCZ_IDLE_VIEWER", "1", 1); /* the viewer takes the input that ends it */
    self.viewing = run_self("--saver", ^{ self.viewing = NO; }) > 0;
    unsetenv("NCZ_IDLE_VIEWER");
}

- (void)startNow:(id)sender
{
    (void)sender;
    /* The hand is still on the mouse, and movement ends the view. */
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 2), dispatch_get_main_queue(), ^{
        if (self.viewing) return;
        self.state = (bh_idle_state){ NO, CFAbsoluteTimeGetCurrent() };
        [self view];
    });
}

/* A running app shows its own window, open or not. Without one, this binary runs
 * the same window alone, once: it takes seconds to appear, so another click must
 * not start a second one. */
- (void)runSettings
{
    if (self.configuring) return;
    self.configuring = run_self("--settings", ^{ self.configuring = NO; }) > 0;
}

- (void)settings:(id)sender
{
    (void)sender;
    self.shown = NO;
    if (!app_running()) { [self runSettings]; return; }
    [NSDistributedNotificationCenter.defaultCenter postNotificationName:BH_SETTINGS_SHOW
        object:NSBundle.mainBundle.bundleIdentifier userInfo:nil deliverImmediately:YES];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        if (!self.shown) [self runSettings];
    });
}

- (void)settingsShown:(NSNotification *)n
{
    (void)n;
    self.shown = YES;
}

- (void)pause:(id)sender
{
    (void)sender;
    NSUserDefaults *d = NSUserDefaults.standardUserDefaults;
    [d setBool:![d boolForKey:BH_IDLE_PAUSED] forKey:BH_IDLE_PAUSED];
    CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication);
    [self refresh];
}

/* Gone until the next login, or until the settings are applied. launchd starts
 * the helper again only after a failure. */
- (void)quit:(id)sender
{
    (void)sender;
    [NSUserDefaults.standardUserDefaults setBool:YES forKey:BH_IDLE_QUIT];
    CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication);
    [NSApp terminate:nil];
}

- (BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)visible
{
    (void)app; (void)visible;
    NSWorkspaceOpenConfiguration *c = [NSWorkspaceOpenConfiguration configuration];
    c.createsNewApplicationInstance = !app_running();
    if (c.createsNewApplicationInstance)
        [NSWorkspace.sharedWorkspace openApplicationAtURL:NSBundle.mainBundle.bundleURL configuration:c completionHandler:nil];
    else
        for (NSRunningApplication *a in [NSRunningApplication runningApplicationsWithBundleIdentifier:NSBundle.mainBundle.bundleIdentifier])
            if (a.processIdentifier != getpid()) [a activateWithOptions:NSApplicationActivateAllWindows];
    return NO;
}
@end

static int helper_selftest(void)
{
    int bad = 0;
#define WANT(c) do { if (!(c)) { fprintf(stderr, "selftest: idle helper: %s\n", #c); bad = 1; } } while (0)
    bh_idle_state s = { YES, 0 };
    bh_idle_input in = { .now = 1000, .idle = 299, .minutes = 5, .on = YES };
    WANT(!bh_idle_mac_step(&s, in));
    in.idle = 301; in.paused = YES;
    WANT(!bh_idle_mac_step(&s, in));
    in.paused = NO; in.busy = YES;
    WANT(!bh_idle_mac_step(&s, in));
    in.busy = NO; in.on = NO;
    WANT(!bh_idle_mac_step(&s, in));
    in.on = YES;
    WANT(bh_idle_mac_step(&s, in) && !s.armed && s.since == 1000);
    in.now = 1400; in.idle = 701;                   /* still away: no loop */
    WANT(!bh_idle_mac_step(&s, in) && !s.armed);
    in.now = 1800; in.idle = 350;                   /* back at 1450, away again */
    WANT(!bh_idle_mac_step(&s, in) && s.armed);
    in.now = 1805; in.idle = 355;
    WANT(bh_idle_mac_step(&s, in));

    BHIdleHelper *h = [BHIdleHelper new];
    NSMenu *m = [h menu];
    NSMutableArray *t = [NSMutableArray array];
    for (NSMenuItem *i in m.itemArray) {
        if (i.separatorItem) continue;
        [t addObject:i.title];
        WANT(i.enabled && i.target == h && [h respondsToSelector:i.action]);
    }
    WANT([t isEqualToArray:(@[ @"Start Now", @"Settings\u2026", @"Pause Idle Start", @"Quit" ])]);
    NSImage *icon = menu_bar_icon();
    WANT(icon.template && NSEqualSizes(icon.size, NSMakeSize(18, 18)));
    NSBitmapImageRep *px = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:36 pixelsHigh:36 bitsPerSample:8
        samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:px];
    [icon drawInRect:NSMakeRect(0, 0, 36, 36)];
    [NSGraphicsContext restoreGraphicsState];
    WANT([px colorAtX:18 y:18].alphaComponent > .9);  /* the disk */
    WANT([px colorAtX:18 y:12].alphaComponent < .1);  /* the hole */
    WANT([px colorAtX:18 y:7].alphaComponent > .9);   /* the ring */
    WANT([px colorAtX:1 y:1].alphaComponent < .1);
#undef WANT
    return bad;
}

int bh_idle_mac_selftest(void)
{
    static const struct { BOOL want; SMAppServiceStatus st; BOOL same; bh_idle_action a; } t[] = {
        { NO, SMAppServiceStatusNotRegistered, NO, BH_IDLE_NONE },
        { NO, SMAppServiceStatusNotFound, NO, BH_IDLE_NONE },
        { NO, SMAppServiceStatusEnabled, YES, BH_IDLE_REMOVE },
        { YES, SMAppServiceStatusNotRegistered, YES, BH_IDLE_ADD },
        { YES, SMAppServiceStatusNotFound, NO, BH_IDLE_ADD },
        { YES, SMAppServiceStatusRequiresApproval, NO, BH_IDLE_NONE },
        { YES, SMAppServiceStatusEnabled, NO, BH_IDLE_READD },
        { YES, SMAppServiceStatusEnabled, YES, BH_IDLE_VERIFY },
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        if (bh_idle_mac_plan(t[i].want, t[i].st, t[i].same) != t[i].a) {
            fprintf(stderr, "selftest: idle helper case %zu\n", i);
            return 1;
        }
    return helper_selftest();
}

int bh_idle_mac_watch(void)
{
    @autoreleasepool {
        /* Held until this process ends, and taken before the icon appears: a second
         * helper waits here unseen. See also helper_running. */
        int lock = open_lock(@"idle-watch.lock");
        if (lock >= 0) take_lock(lock, LOCK_EX);
        signal(SIGCHLD, SIG_DFL);
        [NSUserDefaults.standardUserDefaults removeObjectForKey:BH_IDLE_QUIT];
        [NSApplication sharedApplication];
        NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
        static BHIdleHelper *helper; /* NSApp keeps no reference to its delegate */
        helper = [BHIdleHelper new];
        NSApp.delegate = helper;
        [NSApp run];
    }
    return 0;
}
