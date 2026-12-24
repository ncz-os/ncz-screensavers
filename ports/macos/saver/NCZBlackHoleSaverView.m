#import <ScreenSaver/ScreenSaver.h>
#import <IOSurface/IOSurface.h>
#import <QuartzCore/QuartzCore.h>
#import <os/log.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <signal.h>
#include <dirent.h>
#include <time.h>
#include "../../../src/ncz_saver_relay.h"

/* Frame relay saver view.
 *
 * The system saver host stacks the engine's own windows below the windows it
 * draws the saver in, so a helper window can never be seen. Instead a helper
 * engine process renders off screen and publishes each frame into a shared
 * memory file in this process's sandbox container (see ncz_saver_relay.h).
 *
 * Exactly ONE scene helper in the whole host process, sized to the primary
 * screen (NSScreen.mainScreen): it polls the relay, copies the newest frame
 * into an IOSurface and hands it to EVERY attached view. The primary screen
 * shows the scene; every other view (other screens, or duplicate views of the
 * primary one) MIRRORS the same frames aspect-fit, so no screen is ever black
 * and the GPU renders one scene. With two or more screens the other screens show
 * the live data panel instead (role "data"; NCZ_BH_SECOND_SCREEN=mirror restores the
 * mirror; data is the default, as in the SDL launcher): ONE more helper process
 * renders the panel (--screen-role=data, a cheap 2D sheet) through its own relay
 * file, and the scene helper runs with --fact-layout=dual so its screen keeps only
 * the object caption. The two helpers share the panel state through the session id
 * (--session) in a directory both can write. If the data helper cannot run, those
 * views fall back to mirroring the scene. Each helper lives while any attached
 * view is live and visible. A view that has no frame yet, or whose
 * frames stall (shader bake), shows a "Compiling shaders" screen instead of
 * black, and an error text if the helper cannot run. */

static os_log_t relay_log(void)
{
    static os_log_t log;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ log = os_log_create("com.ncz-os.blackhole.saver", "relay"); });
    return log;
}

static uint64_t mono_ns(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW); }

@class NCZRelayHelper;

@interface NCZBlackHoleSaverView : ScreenSaverView
- (void)endSession:(NSString *)why;
- (BOOL)relayVisibleAt:(uint64_t)ns;
- (BOOL)confirmedHiddenAt:(uint64_t)ns;
- (uint32_t)screenKey;
- (void)presentSurface:(IOSurfaceRef)surf;
- (void)updateOverlayHaveFrame:(BOOL)have stalledSeconds:(double)stalled sinceStart:(double)since dead:(BOOL)dead;
- (void)setHelper:(NCZRelayHelper *)h;
- (void)demoteToMirror;
@end

enum { kRing = 3, kMaxRestarts = 6 };

/* Remove relay files left by host processes that no longer exist. */
static void sweep_stale_relay_files(void)
{
    NSString *dir = NSTemporaryDirectory();
    DIR *d = opendir(dir.fileSystemRepresentation);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        int pid = 0;
        unsigned serial = 0;
        if (sscanf(e->d_name, "ncz-bh-relay-%d-%u.shm", &pid, &serial) != 2 || pid <= 0) continue;
        if (pid != getpid() && kill(pid, 0) != 0 && errno == ESRCH) {
            unlink([dir stringByAppendingPathComponent:@(e->d_name)].fileSystemRepresentation);
            os_log(relay_log(), "removed stale relay file %{public}s", e->d_name);
        }
    }
    closedir(d);
}

static NCZRelayHelper *g_helper;      /* the one scene helper of this host process */
static NCZRelayHelper *g_data_helper; /* the one data panel helper, when a second screen shows data */

/* The primary screen: NSScreen.mainScreen, which is nil in a host with no key window
 * (the system saver host), then the first of NSScreen.screens (the one with the menu bar). */
static NSScreen *primary_screen(void)
{
    NSScreen *s = getenv("NCZ_RELAY_TEST_NO_MAINSCREEN") ? nil : [NSScreen mainScreen];
    return s ?: [NSScreen screens].firstObject;
}

static uint32_t screen_key(NSScreen *s)
{
    return [[s deviceDescription][@"NSScreenNumber"] unsignedIntValue];
}

static uint32_t primary_screen_key(void) { return screen_key(primary_screen()); }

typedef NS_ENUM(int, NCZRole) { NCZRoleScene = 0, NCZRoleMirror = 1, NCZRoleData = 2 };

/* Env only: reading another preference domain from the sandboxed saver host is not worth the risk. */
static BOOL second_screen_is_data(void)
{
    const char *e = getenv("NCZ_BH_SECOND_SCREEN");
    return !(e && !strcmp(e, "mirror"));
}

/* The panel state is shared by session id between the scene helper and the data helper:
 * both get the same id and the same directory (inside this host's sandbox container). */
static NSString *panel_session(void)
{
    static NSString *id_;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ id_ = [NSString stringWithFormat:@"mac%d", getpid()]; });
    return id_;
}

static NSString *panel_session_dir(void) { return [NSTemporaryDirectory() stringByAppendingPathComponent:@"ncz-saver"]; }

@interface NCZRelayHelper : NSObject
@property (readonly) uint32_t key;
@property (readonly) BOOL hasProcess;
- (instancetype)initWithKey:(uint32_t)key data:(BOOL)data screen:(NSScreen *)screen;
@property (readonly) BOOL isData;
@property (readonly) BOOL dead;
- (void)attach:(NCZBlackHoleSaverView *)v;
- (void)detach:(NCZBlackHoleSaverView *)v;
- (NSDictionary *)stats;
@end

@implementation NCZRelayHelper {
    NSMutableArray<NCZBlackHoleSaverView *> *_views; /* weak-ish: views detach in endSession and dealloc */
    NSTask *_task;
    NSString *_path;
    ncz_relay_hdr *_hdr;
    size_t _mapBytes;
    dispatch_source_t _timer;
    IOSurfaceRef _ring[kRing];
    int _ringNext, _pxW, _pxH, _restarts;
    uint64_t _lastFrames, _shown, _dropped, _statFrames;
    uint64_t _startedNs, _lastFrameNs, _lastRestartNs, _allInvisibleSince, _statNs;
    BOOL _noProcWarned, _crashed, _suspended, _dead, _firstLogged, _haveReal; /* _haveReal: a frame that is not just black has arrived */
    uint64_t _firstFrameNs;
    BOOL _isData;
    NSScreen *_sizeScreen; /* the screen the relay frame is sized from (the data screen for a data helper) */
    BOOL _demoted;
}

@synthesize isData = _isData;
- (BOOL)dead { return _dead; }
- (instancetype)initWithKey:(uint32_t)key data:(BOOL)data screen:(NSScreen *)screen
{
    if ((self = [super init])) { _key = key; _isData = data; _sizeScreen = screen; _views = [NSMutableArray array]; }
    return self;
}

- (BOOL)hasProcess { return _task && [_task isRunning]; }

static int running_helper_count(void) { return (g_helper.hasProcess ? 1 : 0) + (g_data_helper.hasProcess ? 1 : 0); }

- (void)logCount
{
    os_log(relay_log(), "helper count %d displays %lu", running_helper_count(), (unsigned long)[NSScreen screens].count);
}

- (void)attach:(NCZBlackHoleSaverView *)v
{
    if ([_views containsObject:v]) return;
    [_views addObject:v];
    [v setHelper:self];
    os_log(relay_log(), "view attached to the %{public}s helper (screen %u, %lu views)", _isData ? "data" : "scene", _key, (unsigned long)_views.count);
    if (!_timer) {
        _startedNs = _lastFrameNs = mono_ns();
        [self launch];
        _timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
        dispatch_source_set_timer(_timer, DISPATCH_TIME_NOW, NSEC_PER_SEC / 120, NSEC_PER_SEC / 1000);
        __weak NCZRelayHelper *weak = self;
        dispatch_source_set_event_handler(_timer, ^{ [weak tick]; });
        dispatch_resume(_timer);
    }
}

- (void)detach:(NCZBlackHoleSaverView *)v
{
    if (![_views containsObject:v]) return;
    [_views removeObject:v];
    [v setHelper:nil];
    os_log(relay_log(), "view detached (%lu left)", (unsigned long)_views.count);
    if (!_views.count) [self shutdown];
}

/* Last view gone: end the process and forget this helper. */
- (void)shutdown
{
    if (_timer) { dispatch_source_cancel(_timer); _timer = nil; }
    [self stopProcess];
    if (g_helper == self) g_helper = nil;
    if (g_data_helper == self) g_data_helper = nil;
    [self logCount];
}

- (void)unmap { if (_hdr) { munmap(_hdr, _mapBytes); _hdr = NULL; } }

- (BOOL)map
{
    if (_hdr) return YES;
    int fd = open(_path.fileSystemRepresentation, O_RDWR);
    if (fd < 0) return NO;
    struct stat st;
    BOOL ok = NO;
    if (fstat(fd, &st) == 0 && (size_t)st.st_size >= NCZ_RELAY_HDR_BYTES) {
        void *m = mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (m != MAP_FAILED) {
            ncz_relay_hdr *hd = m;
            if (atomic_load(&hd->ready) == 1 && hd->magic == NCZ_RELAY_MAGIC && hd->version == NCZ_RELAY_VERSION &&
                (size_t)st.st_size >= ncz_relay_file_bytes(hd->width, hd->height)) {
                _hdr = hd;
                _mapBytes = (size_t)st.st_size;
                ok = YES;
            } else munmap(m, (size_t)st.st_size);
        }
    }
    close(fd);
    return ok;
}

- (void)freeRing { for (int i = 0; i < kRing; i++) if (_ring[i]) { CFRelease(_ring[i]); _ring[i] = NULL; } }

- (BOOL)makeRingW:(int)w h:(int)h
{
    [self freeRing];
    for (int i = 0; i < kRing; i++) {
        NSDictionary *props = @{ (id)kIOSurfaceWidth : @(w), (id)kIOSurfaceHeight : @(h), (id)kIOSurfaceBytesPerElement : @4,
                                 (id)kIOSurfacePixelFormat : @(0x42475241u) };
        _ring[i] = IOSurfaceCreate((__bridge CFDictionaryRef)props);
        if (!_ring[i]) { [self freeRing]; return NO; }
    }
    return YES;
}

/* Relay frame size: the primary screen's pixel size scaled down to at most
 * NCZ_RELAY_PIXELS (default 1920x1080) pixels, same aspect. */
- (void)sizeFromPrimaryScreen
{
    NSScreen *sc = _sizeScreen ?: primary_screen();
    double sf = sc ? sc.backingScaleFactor : 1.0;
    double pw = MAX(64.0, (sc ? sc.frame.size.width : 1920) * sf), ph = MAX(64.0, (sc ? sc.frame.size.height : 1080) * sf), limit = 1920.0 * 1080.0;
    const char *env = getenv("NCZ_RELAY_PIXELS");
    if (env && atof(env) >= 65536.0) limit = atof(env);
    if (pw * ph > limit) { double k = sqrt(limit / (pw * ph)); pw *= k; ph *= k; }
    _pxW = MAX(64, ((int)pw) & ~1);
    _pxH = MAX(64, ((int)ph) & ~1);
}

- (void)launch
{
    NSBundle *bundle = [NSBundle bundleForClass:[NCZBlackHoleSaverView class]];
    NSString *app = [bundle pathForResource:@"NCZ Black Hole" ofType:@"app"];
    if (!app) { _dead = YES; os_log_error(relay_log(), "engine app missing in the saver bundle"); return; }
    if (!_pxW) [self sizeFromPrimaryScreen];
    static unsigned serial;
    sweep_stale_relay_files();
    _path = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"ncz-bh-relay-%d-%u.shm", getpid(), ++serial]];
    [self unmap];
    unlink(_path.fileSystemRepresentation);
    NSTask *task = [[NSTask alloc] init];
    task.executableURL = [NSURL fileURLWithPath:[app stringByAppendingPathComponent:@"Contents/MacOS/NCZ-BlackHole"]];
    NSMutableArray *args = [@[ @"--watch-parent", [@"--saver-relay=" stringByAppendingString:_path], [NSString stringWithFormat:@"--relay-size=%dx%d", _pxW, _pxH] ] mutableCopy];
    if (_isData) {
        [args addObjectsFromArray:@[ @"--screen-role=data", [@"--session=" stringByAppendingString:panel_session()], @"--data-fps=15" ]];
    } else if (second_screen_is_data() && [NSScreen screens].count > 1) {
        /* a data screen exists: the facts live there, this screen keeps the object caption */
        [args addObjectsFromArray:@[ @"--fact-layout=dual", [@"--session=" stringByAppendingString:panel_session()] ]];
    }
    task.arguments = args;
    NSMutableDictionary *env = [[[NSProcessInfo processInfo] environment] mutableCopy];
    env[@"NCZ_SESSION_DIR"] = panel_session_dir();
    task.environment = env;
    __weak NCZRelayHelper *weak = self;
    task.terminationHandler = ^(NSTask *t) {
        os_log(relay_log(), "helper pid=%d exited status=%d reason=%ld%{public}s", t.processIdentifier, t.terminationStatus, (long)t.terminationReason,
               t.terminationStatus == NCZ_RELAY_EXIT_STALE ? " (heartbeat stale exit)" : "");
        BOOL stale = (t.terminationStatus == NCZ_RELAY_EXIT_STALE);
        dispatch_async(dispatch_get_main_queue(), ^{ /* main queue: _restarts is only mutated in tick */
            NCZRelayHelper *me = weak;
            if (me && me->_task == t) {
                if (stale) os_log(relay_log(), "heartbeat stale exit: %{public}d restarts remaining", kMaxRestarts - me->_restarts);
                me->_crashed = YES; /* a requested stop clears _task first */
            }
        });
    };
    NSError *error = nil;
    if ([task launchAndReturnError:&error]) {
        _task = task;
        _crashed = NO;
        _lastFrames = 0;
        _startedNs = _lastFrameNs = mono_ns();
        os_log(relay_log(), "%{public}s engine started pid=%d screen=%u relay=%dx%d path=%{public}@", _isData ? "data" : "scene", task.processIdentifier, _key, _pxW, _pxH, _path);
        [self logCount];
    } else {
        _dead = YES;
        os_log_error(relay_log(), "engine start failed: %{public}@", error);
    }
}

- (void)stopProcess
{
    NSTask *t = _task;
    _task = nil; /* before terminate: the exit handler then knows it was requested */
    if (t && [t isRunning]) [t terminate];
    [self unmap];
    if (_path) { unlink(_path.fileSystemRepresentation); _path = nil; }
    [self freeRing];
}

- (void)tick
{
    uint64_t now = mono_ns();
    BOOL anyVisible = NO;
    for (NCZBlackHoleSaverView *v in [_views copy]) {
        if ([v relayVisibleAt:now]) anyVisible = YES;
    }
    if (!_timer) return; /* the last view left during the loop */
    if (!anyVisible) {
        if (!_allInvisibleSince) _allInvisibleSince = now;
        if (!_suspended && now - _allInvisibleSince > 2000000000ull) {
            _suspended = YES;
            os_log(relay_log(), "no view visible for 2 s: stopping the helper");
            [self stopProcess];
            [self logCount];
        }
        return; /* no heartbeat while nothing is visible */
    }
    _allInvisibleSince = 0;
    if (_suspended) { _suspended = NO; _restarts = 0; _dead = NO; os_log(relay_log(), "a view is visible again"); [self launch]; }
    if (_hdr) atomic_store(&_hdr->heartbeat_ns, now);

    if (!self.hasProcess) {
        if (_crashed && !_dead && _restarts < kMaxRestarts && now - _lastRestartNs > 2000000000ull) {
            _restarts++;
            _lastRestartNs = now;
            os_log(relay_log(), "helper not running, restart %d", _restarts);
            [self launch];
        } else if (_crashed && _restarts >= kMaxRestarts) _dead = YES;
        else if (!_crashed && !_dead && !_noProcWarned && now - _startedNs > 10000000000ull) {
            _noProcWarned = YES;
            _dead = YES;
            os_log_error(relay_log(), "watchdog: no helper process %.0f s after attach (never launched or exited without notice)", (double)(now - _startedNs) * 1e-9);
        }
    } else if ([self map]) {
        uint64_t frames = atomic_load(&_hdr->frames);
        if (frames != _lastFrames) [self deliver:frames now:now];
    }
    double since = (double)(now - _startedNs) * 1e-9, stalled = (double)(now - _lastFrameNs) * 1e-9;
    if (_isData && _dead && !_demoted) {
        _demoted = YES;
        os_log_error(relay_log(), "data helper cannot run: its screens mirror the scene instead");
        for (NCZBlackHoleSaverView *v in [_views copy]) [v demoteToMirror];
        return;
    }
    for (NCZBlackHoleSaverView *v in _views) [v updateOverlayHaveFrame:_haveReal stalledSeconds:stalled sinceStart:since dead:_dead];
}

- (void)deliver:(uint64_t)frames now:(uint64_t)now
{
    uint32_t slot = ncz_relay_claim(_hdr);
    if (slot == NCZ_RELAY_NO_SLOT) return;
    int w = (int)_hdr->width, h = (int)_hdr->height;
    if (!_ring[0] || IOSurfaceGetWidth(_ring[0]) != (size_t)w || IOSurfaceGetHeight(_ring[0]) != (size_t)h)
        if (![self makeRingW:w h:h]) { ncz_relay_release(_hdr); return; }
    IOSurfaceRef surf = NULL;
    for (int i = 0; i < kRing && !surf; i++) {
        IOSurfaceRef c = _ring[(_ringNext + i) % kRing];
        if (!IOSurfaceIsInUse(c)) { surf = c; _ringNext = (_ringNext + i + 1) % kRing; }
    }
    if (!surf) { _dropped++; ncz_relay_release(_hdr); return; }
    IOSurfaceLock(surf, 0, NULL);
    uint8_t *dst = IOSurfaceGetBaseAddress(surf);
    size_t drow = IOSurfaceGetBytesPerRow(surf), srow = _hdr->stride;
    const uint8_t *src = ncz_relay_slot(_hdr, slot);
    if (drow == srow) memcpy(dst, src, srow * (size_t)h);
    else for (int y = 0; y < h; y++) memcpy(dst + y * drow, src + y * srow, srow);
    if (!_haveReal) {
        /* The engine's first frames can be black while it starts: keep the compile screen
         * up until a frame has some light in it (or 3 s of frames have gone by). */
        if (!_firstFrameNs) _firstFrameNs = now;
        double sum = 0, n = 0;
        for (int y = 0; y < h; y += 8)
            for (int x = 0; x < w; x += 8) { const uint8_t *q = dst + (size_t)y * drow + (size_t)x * 4; sum += q[0] + q[1] + q[2]; n++; }
        if (sum / (3 * n) > 0.5 || now - _firstFrameNs > 3000000000ull) _haveReal = YES;
    }
    IOSurfaceUnlock(surf, 0, NULL);
    ncz_relay_release(_hdr);
    _lastFrames = frames;
    _lastFrameNs = now;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    for (NCZBlackHoleSaverView *v in _views) [v presentSurface:surf];
    [CATransaction commit];
    _shown++;
    _statFrames++;
    if (!_firstLogged) {
        _firstLogged = YES;
        os_log(relay_log(), "first frame after %.2f s size=%dx%d state=%u", (double)(now - _startedNs) * 1e-9, w, h, atomic_load(&_hdr->state));
        _statNs = now;
    }
    if (now - _statNs >= 5000000000ull) {
        os_log(relay_log(), "frames=%llu fps=%.1f dropped=%llu views=%lu", _shown, _statFrames / ((double)(now - _statNs) * 1e-9), _dropped, (unsigned long)_views.count);
        _statNs = now;
        _statFrames = 0;
    }
}

- (NSDictionary *)stats
{
    return @{ @"shown" : @(_shown), @"dropped" : @(_dropped), @"restarts" : @(_restarts), @"engine_pid" : @(_task.processIdentifier),
              @"relay" : @(_hdr != NULL), @"published" : @(_hdr ? atomic_load(&_hdr->frames) : 0), @"primary" : @(_key), @"views" : @(_views.count), @"data" : @(_isData) };
}

/* Join (or start) the one scene helper. */
+ (void)attachView:(NCZBlackHoleSaverView *)v role:(NCZRole)role screen:(NSScreen *)screen
{
    if (role == NCZRoleData) {
        if (!g_data_helper) g_data_helper = [[NCZRelayHelper alloc] initWithKey:screen_key(screen) data:YES screen:screen];
        [g_data_helper attach:v];
        return;
    }
    if (!g_helper) g_helper = [[NCZRelayHelper alloc] initWithKey:primary_screen_key() data:NO screen:nil];
    [g_helper attach:v];
}

@end

static NSString *kCompileText = @"Compiling shaders for this display...";

@implementation NCZBlackHoleSaverView {
    __weak NCZRelayHelper *_helper;
    BOOL _active, _occlusionLogged;
    NCZRole _role;
    BOOL _startFailed, _watchdogsSet;
    uint64_t _invisibleSince, _shownHere;
    id _distObservers[2];
    CALayer *_veil, *_barTrack, *_bar;
    CATextLayer *_text, *_info;
    BOOL _veilShown;
    NSString *_veilText;
}

- (instancetype)initWithFrame:(NSRect)frame isPreview:(BOOL)isPreview
{
    self = [super initWithFrame:frame isPreview:isPreview];
    if (self) {
        [self setAnimationTimeInterval:1.0];
        [self setWantsLayer:YES];
        self.layer.backgroundColor = CGColorGetConstantColor(kCGColorBlack);
        self.layer.opaque = YES;
        self.layer.contentsGravity = kCAGravityResizeAspect; /* mirrors on other aspect ratios letterbox */
        self.layer.magnificationFilter = kCAFilterLinear;
        if (!isPreview) [self buildVeil];
        os_log(relay_log(), "init view preview=%d frame=%.0fx%.0f", isPreview, frame.size.width, frame.size.height);
    }
    return self;
}

- (BOOL)wantsUpdateLayer { return ![self isPreview]; }
- (void)updateLayer {}
- (void)setHelper:(NCZRelayHelper *)h { _helper = h; }

/* ---- compile screen ---- */

static CGColorRef orange(CGFloat a) { return CGColorCreateGenericRGB(1.0, 0.62, 0.1, a); }

- (CATextLayer *)textLayerSize:(CGFloat)pt alpha:(CGFloat)a
{
    CATextLayer *t = [CATextLayer layer];
    t.font = (__bridge CFTypeRef)[NSFont monospacedSystemFontOfSize:pt weight:NSFontWeightMedium];
    t.fontSize = pt;
    t.alignmentMode = kCAAlignmentCenter;
    t.contentsScale = 2.0;
    CGColorRef c = orange(a);
    t.foregroundColor = c;
    CGColorRelease(c);
    return t;
}

- (void)buildVeil
{
    _veil = [CALayer layer];
    _veil.backgroundColor = CGColorGetConstantColor(kCGColorBlack);
    _veil.zPosition = 10;
    _text = [self textLayerSize:22 alpha:1.0];
    _info = [self textLayerSize:12 alpha:0.6];
    _barTrack = [CALayer layer];
    CGColorRef tr = orange(0.18);
    _barTrack.backgroundColor = tr;
    CGColorRelease(tr);
    _bar = [CALayer layer];
    CGColorRef br = orange(1.0);
    _bar.backgroundColor = br;
    CGColorRelease(br);
    [_barTrack addSublayer:_bar];
    [_veil addSublayer:_text];
    [_veil addSublayer:_info];
    [_veil addSublayer:_barTrack];
    [self.layer addSublayer:_veil];
    _veilShown = YES;
    _veilText = kCompileText;
    [self layoutVeil];
}

- (void)layoutVeil
{
    if (!_veil) return;
    NSRect b = self.layer.bounds;
    CGFloat unit = MAX(0.6, MIN(NSWidth(b) / 1920.0, 1.6)) ;
    CGFloat w = MIN(NSWidth(b) * 0.7, 900 * unit);
    _veil.frame = b;
    _text.fontSize = 22 * unit;
    _info.fontSize = 12 * unit;
    _text.frame = NSMakeRect((NSWidth(b) - w) / 2, NSMidY(b) + 10 * unit, w, 34 * unit);
    _barTrack.frame = NSMakeRect((NSWidth(b) - w * 0.5) / 2, NSMidY(b) - 6 * unit, w * 0.5, 3 * unit);
    _bar.frame = NSMakeRect(0, 0, w * 0.5 * 0.25, 3 * unit);
    _info.frame = NSMakeRect((NSWidth(b) - w) / 2, NSMidY(b) - 40 * unit, w, 20 * unit);
    if (!_bar.animationKeys.count) {
        CABasicAnimation *a = [CABasicAnimation animationWithKeyPath:@"position.x"];
        a.fromValue = @(-_bar.bounds.size.width / 2);
        a.toValue = @(_barTrack.bounds.size.width + _bar.bounds.size.width / 2);
        a.duration = 2.4;
        a.repeatCount = HUGE_VALF;
        a.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut];
        _barTrack.masksToBounds = YES;
        [_bar addAnimation:a forKey:@"slide"];
    }
}

- (void)setFrameSize:(NSSize)size { [super setFrameSize:size]; [CATransaction begin]; [CATransaction setDisableActions:YES]; [self layoutVeil]; [CATransaction commit]; }

- (void)showVeil:(BOOL)show text:(NSString *)text dimmed:(BOOL)dimmed
{
    if (!_veil) return;
    NSString *info = [NSString stringWithFormat:@"NCZ Black Hole %@", [[NSBundle bundleForClass:[self class]] objectForInfoDictionaryKey:@"CFBundleShortVersionString"] ?: @""];
    if (show && (!_veilShown || ![text isEqual:_veilText])) {
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        _text.string = text;
        _info.string = info;
        _bar.hidden = [text hasPrefix:@"NCZ Black Hole could not"];
        [self layoutVeil];
        [CATransaction commit];
        _veilText = text;
    }
    float target = show ? 1.0f : 0.0f;
    _veil.backgroundColor = CGColorCreateGenericGray(0, dimmed ? 0.55 : 1.0);
    if (show != _veilShown) {
        _veilShown = show;
        [CATransaction begin];
        [CATransaction setAnimationDuration:show ? 0.2 : 0.5];
        _veil.opacity = target;
        [CATransaction commit];
    }
}

- (void)updateOverlayHaveFrame:(BOOL)have stalledSeconds:(double)stalled sinceStart:(double)since dead:(BOOL)dead
{
    if (dead) { [self showVeil:YES text:@"NCZ Black Hole could not start its renderer" dimmed:NO]; return; }
    if (!have) { [self showVeil:YES text:(since > 30.0 ? @"Still compiling shaders for this display..." : kCompileText) dimmed:NO]; return; }
    if (stalled > 1.5) { [self showVeil:YES text:(stalled > 30.0 ? @"Still compiling shaders for this scene..." : @"Compiling shaders for this scene...") dimmed:YES]; return; }
    [self showVeil:NO text:nil dimmed:NO];
}

/* The data helper cannot run: show the scene on this screen instead of an error. */
- (void)demoteToMirror
{
    NCZRelayHelper *old = _helper;
    _role = NCZRoleMirror;
    [old detach:self];
    NSScreen *mine = self.window.screen ?: primary_screen();
    [NCZRelayHelper attachView:self role:NCZRoleMirror screen:mine];
}

- (void)presentSurface:(IOSurfaceRef)surf
{
    self.layer.contents = (__bridge id)surf;
    _shownHere++;
}

/* ---- session ---- */

- (uint32_t)screenKey
{
    return screen_key(self.window.screen ?: primary_screen());
}

/* Only "no window" and "window ordered out" count as not visible. The system
 * saver host draws through loginwindow and its windows report as off screen /
 * occluded (measured), so occlusion is logged once and acted on only with
 * NCZ_RELAY_OCCLUSION=1. */
- (NSString *)invisibleReason
{
    NSWindow *w = [self window];
    if (!w) return @"no window";
    if (![w isVisible]) return @"window not visible";
    BOOL occluded = !w.screen || !(w.occlusionState & NSWindowOcclusionStateVisible);
    if (occluded) {
        static BOOL act;
        static dispatch_once_t once;
        dispatch_once(&once, ^{ act = getenv("NCZ_RELAY_OCCLUSION") != NULL; });
        if (!_occlusionLogged) {
            _occlusionLogged = YES;
            os_log(relay_log(), "window reports occluded=%d screen=%d level=%ld (%{public}s)", occluded, w.screen != nil, (long)w.level, act ? "acting on it" : "ignored");
        }
        if (act) return @"window occluded";
    }
    return nil;
}

- (BOOL)relayVisibleAt:(uint64_t)ns
{
    if (!_active) return NO;
    NSString *why = [self invisibleReason];
    if (!why) {
        if (_invisibleSince) os_log(relay_log(), "view visible again");
        _invisibleSince = 0;
        return YES;
    }
    if (!_invisibleSince) { _invisibleSince = ns; os_log(relay_log(), "view not visible: %{public}@", why); }
    if (ns - _invisibleSince > 30000000000ull) [self endSession:@"not visible for 30 s"];
    return NO;
}

- (BOOL)confirmedHiddenAt:(uint64_t)ns { return _invisibleSince && ns - _invisibleSince > 2000000000ull; }

- (void)endSession:(NSString *)why
{
    if (!_active && !_helper) return;
    os_log(relay_log(), "end session (%{public}@): shown=%llu", why, _shownHere);
    _active = NO;
    [self removeSessionObservers];
    [_helper detach:self];
}

- (void)addSessionObservers
{
    if (_distObservers[0]) return;
    NSDistributedNotificationCenter *dc = [NSDistributedNotificationCenter defaultCenter];
    __weak NCZBlackHoleSaverView *weakSelf = self;
    for (int i = 0; i < 2; i++) {
        NSString *name = i == 0 ? @"com.apple.screensaver.willstop" : @"com.apple.screensaver.didstop";
        _distObservers[i] = [dc addObserverForName:name object:nil queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification *n) { [weakSelf endSession:n.name]; }];
    }
}

- (void)removeSessionObservers
{
    for (int i = 0; i < 2; i++)
        if (_distObservers[i]) { [[NSDistributedNotificationCenter defaultCenter] removeObserver:_distObservers[i]]; _distObservers[i] = nil; }
}

- (void)startAnimation
{
    os_log(relay_log(), "startAnimation called preview=%d active=%d window=%d screen=%d", [self isPreview], _active, self.window != nil, self.window.screen != nil);
    [super startAnimation];
    [self beginSession:@"startAnimation"];
}

/* Start the session. Every decision is logged; an exception is logged, not swallowed by the host. */
- (void)beginSession:(NSString *)how
{
    if ([self isPreview]) { os_log(relay_log(), "not starting (%{public}@): preview view", how); return; }
    if (_active) { os_log(relay_log(), "not starting (%{public}@): already active", how); return; }
    @try {
        _active = YES;
        _invisibleSince = 0;
        NSScreen *mine = self.window.screen ?: primary_screen();
        uint32_t key = screen_key(mine), primary = primary_screen_key();
        _role = key == primary ? NCZRoleScene : (second_screen_is_data() ? NCZRoleData : NCZRoleMirror);
        os_log(relay_log(), "start (%{public}@): window=%p window.screen=%{public}@ screen key=%u primary key=%u (mainScreen %{public}s) screens=%lu role=%{public}s",
               how, self.window, self.window.screen.localizedName ?: @"nil", key, primary, [NSScreen mainScreen] ? "set" : "nil", (unsigned long)[NSScreen screens].count,
               _role == NCZRoleScene ? "scene" : (_role == NCZRoleMirror ? "mirror" : "data"));
        [self addSessionObservers];
        [self updateOverlayHaveFrame:NO stalledSeconds:0 sinceStart:0 dead:NO];
        [NCZRelayHelper attachView:self role:_role screen:mine];
        os_log(relay_log(), "didstart window=%p screen=%{public}@ key=%u role=%{public}s", self.window, self.window.screen.localizedName ?: @"?", key, _role == NCZRoleScene ? "scene" : (_role == NCZRoleMirror ? "mirror" : "data"));
    } @catch (NSException *e) {
        os_log_error(relay_log(), "start FAILED (%{public}@): %{public}@ %{public}@", how, e.name, e.reason);
        _active = NO;
        _startFailed = YES;
        [self showVeil:YES text:@"NCZ Black Hole could not start its renderer" dimmed:NO];
    }
}

/* If the host never starts this view (or starts it and nothing comes of it), say so and act. */
- (void)scheduleWatchdogs
{
    __weak NCZBlackHoleSaverView *weak = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        NCZBlackHoleSaverView *me = weak;
        if (!me || [me isPreview]) return;
        os_log(relay_log(), "watchdog 3 s: active=%d helper=%d window=%d visible=%d window.screen=%d startFailed=%d", me->_active, me->_helper != nil, me.window != nil, me.window.isVisible, me.window.screen != nil, me->_startFailed);
        if (!me->_active && me.window) { /* visible or not: the visibility rules stop the helper again if the view is really hidden */
            os_log(relay_log(), "watchdog: startAnimation was not called for a view in a window; starting by myself");
            [me beginSession:@"self-start"];
        }
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        NCZBlackHoleSaverView *me = weak;
        if (!me || [me isPreview] || !me.window) return;
        if (!me->_helper || !me->_helper.hasProcess) {
            os_log_error(relay_log(), "watchdog 10 s: no helper process (active=%d helper=%d startFailed=%d): showing the error text", me->_active, me->_helper != nil, me->_startFailed);
            [me showVeil:YES text:@"NCZ Black Hole could not start its renderer" dimmed:NO];
        }
    });
}

- (void)stopAnimation
{
    [super stopAnimation];
    os_log(relay_log(), "stopAnimation shown=%llu", _shownHere);
    NCZRelayHelper *h = _helper;
    [self endSession:@"stopAnimation"];
    [h logCount];
}

/* Counters for the test harness. */
- (NSDictionary *)nczDebugStats
{
    NSMutableDictionary *d = [(_helper ? [_helper stats] : @{ @"shown" : @0, @"engine_pid" : @0, @"restarts" : @0, @"relay" : @0, @"published" : @0 }) mutableCopy];
    d[@"view_shown"] = @(_shownHere);
    d[@"role"] = @(_role);
    d[@"luma"] = @([self meanLuma]);
    d[@"veil"] = @(_veilShown && _veil.opacity > 0.5);
    return d;
}

/* Mean luminance 0..255 of the frame on screen (every 8th row and column), -1 if none. */
- (double)meanLuma
{
    id contents = self.layer.contents;
    if (!contents) return -1;
    IOSurfaceRef surf = (__bridge IOSurfaceRef)contents;
    IOSurfaceLock(surf, kIOSurfaceLockReadOnly, NULL);
    const uint8_t *p = IOSurfaceGetBaseAddress(surf);
    size_t w = IOSurfaceGetWidth(surf), h = IOSurfaceGetHeight(surf), rb = IOSurfaceGetBytesPerRow(surf);
    double sum = 0, n = 0;
    for (size_t y = 0; y < h; y += 8)
        for (size_t x = 0; x < w; x += 8) { const uint8_t *q = p + y * rb + x * 4; sum += 0.114 * q[0] + 0.587 * q[1] + 0.299 * q[2]; n++; }
    IOSurfaceUnlock(surf, kIOSurfaceLockReadOnly, NULL);
    return n ? sum / n : -1;
}

/* The frame on screen as PNG data, for the test harness. */
- (NSData *)nczDebugSnapshotPNG
{
    id contents = self.layer.contents;
    if (!contents) return nil;
    IOSurfaceRef surf = (__bridge IOSurfaceRef)contents;
    IOSurfaceLock(surf, kIOSurfaceLockReadOnly, NULL);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef cg = CGBitmapContextCreate(IOSurfaceGetBaseAddress(surf), IOSurfaceGetWidth(surf), IOSurfaceGetHeight(surf), 8,
                                            IOSurfaceGetBytesPerRow(surf), cs, kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little);
    CGImageRef img = cg ? CGBitmapContextCreateImage(cg) : NULL;
    NSData *png = nil;
    if (img) {
        NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:img];
        png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        CGImageRelease(img);
    }
    if (cg) CGContextRelease(cg);
    CGColorSpaceRelease(cs);
    IOSurfaceUnlock(surf, kIOSurfaceLockReadOnly, NULL);
    return png;
}

- (void)viewDidMoveToWindow
{
    [super viewDidMoveToWindow];
    os_log(relay_log(), "viewDidMoveToWindow window=%d screen=%d active=%d", [self window] != nil, [self window].screen != nil, _active);
    if (![self window]) [self endSession:@"removed from window"];
    else if (!_watchdogsSet && ![self isPreview]) { _watchdogsSet = YES; [self scheduleWatchdogs]; }
    [[NSNotificationCenter defaultCenter] removeObserver:self name:NSWindowWillCloseNotification object:nil];
    if ([self window])
        [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(windowClosing:) name:NSWindowWillCloseNotification object:[self window]];
}

- (void)windowClosing:(NSNotification *)note { [self endSession:@"window closing"]; }

- (void)dealloc
{
    [[NSNotificationCenter defaultCenter] removeObserver:self];
    _active = NO;
    [self removeSessionObservers];
    [_helper detach:self];
}

- (void)drawRect:(NSRect)rect
{
    [[NSColor blackColor] set];
    NSRectFill(rect);
    if (![self isPreview]) return;
    NSDictionary *attrs = @{ NSForegroundColorAttributeName : [NSColor colorWithCalibratedRed:1.0 green:0.62 blue:0.1 alpha:1.0],
                             NSFontAttributeName : [NSFont monospacedSystemFontOfSize:MAX(8.0, NSHeight([self bounds]) / 9.0) weight:NSFontWeightMedium] };
    NSString *text = @"NCZ BLACK HOLE";
    NSSize size = [text sizeWithAttributes:attrs];
    [text drawAtPoint:NSMakePoint((NSWidth([self bounds]) - size.width) / 2.0, (NSHeight([self bounds]) - size.height) / 2.0) withAttributes:attrs];
}

- (void)animateOneFrame {}
- (BOOL)hasConfigureSheet { return YES; }

/* Opens the same native Settings window as the app (NCZ Black Hole.app --settings)
 * through Settings Launcher.app, bundled in this saver: the saver runs in the
 * system's sandboxed host, where LaunchServices drops launch arguments, so the
 * app cannot be opened with --settings from here. Falls back to the older
 * separate Settings app. */
- (void)openSettings:(id)sender
{
    NSBundle *bundle = [NSBundle bundleForClass:[NCZBlackHoleSaverView class]];
    NSString *launcher = [bundle pathForResource:@"Settings Launcher" ofType:@"app"];
    if (launcher) {
        NSWorkspaceOpenConfiguration *cfg = [NSWorkspaceOpenConfiguration configuration];
        cfg.createsNewApplicationInstance = YES;
        [[NSWorkspace sharedWorkspace] openApplicationAtURL:[NSURL fileURLWithPath:launcher] configuration:cfg completionHandler:nil];
    } else {
        NSArray *candidates = @[ @"/Applications/NCZ Black Hole Settings.app",
                                 [NSHomeDirectory() stringByAppendingPathComponent:@"Applications/NCZ Black Hole Settings.app"] ];
        for (NSString *path in candidates) {
            if ([[NSFileManager defaultManager] fileExistsAtPath:path]) {
                [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:path]];
                break;
            }
        }
    }
    NSWindow *sheet = [(NSButton *)sender window];
    [[sheet sheetParent] endSheet:sheet];
}

- (void)closeSheet:(id)sender
{
    NSWindow *sheet = [(NSButton *)sender window];
    [[sheet sheetParent] endSheet:sheet];
}

/* The options live in the separate NCZ Black Hole Settings app. */
- (NSWindow *)configureSheet
{
    NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 420, 130) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    NSTextField *label = [NSTextField labelWithString:@"Scenes, colors, camera and quality are set in the\nNCZ Black Hole Settings window."];
    label.frame = NSMakeRect(20, 60, 380, 50);
    NSButton *open = [NSButton buttonWithTitle:@"Open Settings" target:self action:@selector(openSettings:)];
    open.frame = NSMakeRect(190, 14, 120, 32);
    open.keyEquivalent = @"\r";
    NSButton *done = [NSButton buttonWithTitle:@"Done" target:self action:@selector(closeSheet:)];
    done.frame = NSMakeRect(320, 14, 80, 32);
    [[w contentView] addSubview:label];
    [[w contentView] addSubview:open];
    [[w contentView] addSubview:done];
    return w;
}

@end
