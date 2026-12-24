/* Settings Launcher.app, bundled inside NCZ Black Hole.saver.
 *
 * The saver's Options button runs inside the system's sandboxed screen saver
 * host. LaunchServices drops launch arguments from a sandboxed caller, so the
 * saver cannot open NCZ Black Hole.app with --settings directly: the app would
 * start the visualization instead. The saver opens this launcher with no
 * arguments; the launcher, started fresh by LaunchServices outside the
 * sandbox, opens the bundled app through LaunchServices with --settings
 * (arguments survive from an unsandboxed caller), activated in front, and
 * exits once the launch has completed. */
#import <AppKit/AppKit.h>

int main(void)
{
    @autoreleasepool {
        NSString *resources = [[[NSBundle mainBundle] bundlePath] stringByDeletingLastPathComponent];
        NSString *app = [resources stringByAppendingPathComponent:@"NCZ Black Hole.app"];
        if (![[NSFileManager defaultManager] fileExistsAtPath:app]) {
            fprintf(stderr, "settings launcher: NCZ Black Hole.app not found in %s\n", resources.fileSystemRepresentation);
            return 1;
        }
        NSWorkspaceOpenConfiguration *cfg = [NSWorkspaceOpenConfiguration configuration];
        cfg.arguments = @[ @"--settings" ];
        cfg.createsNewApplicationInstance = YES;
        cfg.activates = YES;
        __block int rc = 1;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        [[NSWorkspace sharedWorkspace] openApplicationAtURL:[NSURL fileURLWithPath:app]
                                              configuration:cfg
                                          completionHandler:^(NSRunningApplication *ran, NSError *err) {
            if (ran) rc = 0;
            else fprintf(stderr, "settings launcher: cannot open %s: %s\n", app.fileSystemRepresentation,
                         err.localizedDescription.UTF8String ?: "unknown error");
            dispatch_semaphore_signal(done);
        }];
        if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 30 * NSEC_PER_SEC)) != 0) {
            fprintf(stderr, "settings launcher: no answer from LaunchServices after 30 s\n");
            return 1;
        }
        return rc;
    }
}
