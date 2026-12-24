/* NCZ Black Hole Settings.app of the website installer.
 *
 * The settings window belongs to NCZ Black Hole.app. This opens it: a running
 * app (or a settings window that is already open) is asked to bring its own
 * window to the front, as the menu bar helper does; without an answer the app
 * is started with --settings. */
#import <AppKit/AppKit.h>
#import "bh_idle_mac.h"

#define APP_ID @"com.ncz-os.blackhole.store"
#define ANSWER_SECONDS 1.5

static int fail(NSString *why)
{
    NSAlert *a = [NSAlert new];
    a.messageText = @"Black Hole settings could not be opened";
    a.informativeText = why;
    [NSApp activateIgnoringOtherApps:YES];
    [a runModal];
    return 1;
}

int main(void)
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        __block BOOL shown = NO;
        NSDistributedNotificationCenter *c = NSDistributedNotificationCenter.defaultCenter;
        [c addObserverForName:BH_SETTINGS_SHOWN object:APP_ID queue:nil usingBlock:^(NSNotification *n) { (void)n; shown = YES; }];
        [c postNotificationName:BH_SETTINGS_SHOW object:APP_ID userInfo:nil deliverImmediately:YES];
        NSDate *end = [NSDate dateWithTimeIntervalSinceNow:ANSWER_SECONDS];
        while (!shown && end.timeIntervalSinceNow > 0)
            [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
        if (shown) return 0;

        /* The app next to this one, else wherever macOS knows it. */
        NSURL *app = [[NSBundle.mainBundle.bundleURL URLByDeletingLastPathComponent] URLByAppendingPathComponent:@"NCZ Black Hole.app"];
        if (![NSFileManager.defaultManager fileExistsAtPath:app.path])
            app = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:APP_ID];
        if (!app) return fail(@"NCZ Black Hole is not in the Applications folder. Please install it again.");
        NSWorkspaceOpenConfiguration *cfg = [NSWorkspaceOpenConfiguration configuration];
        cfg.arguments = @[ @"--settings" ];
        cfg.createsNewApplicationInstance = YES;
        cfg.activates = YES;
        __block BOOL done = NO;
        __block NSString *why = nil;
        [NSWorkspace.sharedWorkspace openApplicationAtURL:app configuration:cfg completionHandler:^(NSRunningApplication *ran, NSError *e) {
            if (!ran) why = e.localizedDescription ?: @"Unknown error.";
            dispatch_async(dispatch_get_main_queue(), ^{ done = YES; });
        }];
        end = [NSDate dateWithTimeIntervalSinceNow:30];
        while (!done && end.timeIntervalSinceNow > 0)
            [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
        if (why || !done) return fail(why ?: @"macOS did not answer.");
        return 0;
    }
}
