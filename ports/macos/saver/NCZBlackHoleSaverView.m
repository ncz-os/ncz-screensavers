#import <ScreenSaver/ScreenSaver.h>

@interface NCZBlackHoleSaverView : ScreenSaverView
@end

@implementation NCZBlackHoleSaverView {
    NSTask *_engine; /* one engine process per view, so one per display */
}

- (instancetype)initWithFrame:(NSRect)frame isPreview:(BOOL)isPreview
{
    self = [super initWithFrame:frame isPreview:isPreview];
    if (self) [self setAnimationTimeInterval:1.0];
    return self;
}

- (NSString *)enginePath
{
    NSBundle *bundle = [NSBundle bundleForClass:[self class]];
    return [bundle pathForResource:@"NCZ Black Hole" ofType:@"app"];
}

/* Global top-left-origin display rectangle for the screen this view is on,
 * in the same coordinate space the engine's SDL display bounds use. */
- (NSString *)displayRectArgument
{
    NSScreen *screen = [[self window] screen] ?: [NSScreen mainScreen];
    NSNumber *num = [[screen deviceDescription] objectForKey:@"NSScreenNumber"];
    if (!num) return nil;
    CGRect b = CGDisplayBounds((CGDirectDisplayID)[num unsignedIntValue]);
    return [NSString stringWithFormat:@"--display-rect=%d,%d,%d,%d", (int)b.origin.x, (int)b.origin.y, (int)b.size.width, (int)b.size.height];
}

- (void)startAnimation
{
    [super startAnimation];
    if ([self isPreview]) return; /* preview shows a static frame, see drawRect: */
    if (_engine && [_engine isRunning]) return;
    NSString *app = [self enginePath];
    if (!app) return;
    NSMutableArray *args = [NSMutableArray arrayWithObjects:@"--saver", @"--watch-parent", nil];
    NSString *rect = [self displayRectArgument];
    if (rect) [args addObject:rect];
    NSTask *task = [[NSTask alloc] init];
    task.executableURL = [NSURL fileURLWithPath:[app stringByAppendingPathComponent:@"Contents/MacOS/NCZ-BlackHole"]];
    task.arguments = args;
    NSError *error = nil;
    if ([task launchAndReturnError:&error]) _engine = task;
    else NSLog(@"NCZ Black Hole: could not start engine: %@", error);
}

- (void)stopEngine
{
    if (_engine && [_engine isRunning]) [_engine terminate];
    _engine = nil;
}

- (void)stopAnimation
{
    [super stopAnimation];
    [self stopEngine];
}

- (void)viewDidMoveToWindow
{
    [super viewDidMoveToWindow];
    [[NSNotificationCenter defaultCenter] removeObserver:self name:NSWindowWillCloseNotification object:nil];
    if ([self window])
        [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(windowClosing:) name:NSWindowWillCloseNotification object:[self window]];
}

- (void)windowClosing:(NSNotification *)note { [self stopEngine]; }

- (void)dealloc
{
    [[NSNotificationCenter defaultCenter] removeObserver:self];
    [self stopEngine];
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

- (void)openSettings:(id)sender
{
    NSArray *candidates = @[ @"/Applications/NCZ Black Hole Settings.app",
                             [NSHomeDirectory() stringByAppendingPathComponent:@"Applications/NCZ Black Hole Settings.app"] ];
    for (NSString *path in candidates) {
        if ([[NSFileManager defaultManager] fileExistsAtPath:path]) {
            [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:path]];
            break;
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
    NSTextField *label = [NSTextField labelWithString:@"Colours, scenes, camera and quality are set in the\nNCZ Black Hole Settings app (in Applications)."];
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
