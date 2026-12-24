/* Runs Resources/uninstall.applescript. A script applet made by osacompile only
 * starts on the macOS version of the machine that built it. */
#import <AppKit/AppKit.h>

int main(void)
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        [NSApp activateIgnoringOtherApps:YES];
        NSURL *u = [NSBundle.mainBundle URLForResource:@"uninstall" withExtension:@"applescript"];
        NSDictionary *err = nil;
        /* From source, not from the file: "path to me" is then this app, as in an applet. */
        NSString *src = u ? [NSString stringWithContentsOfURL:u encoding:NSUTF8StringEncoding error:nil] : nil;
        NSAppleScript *s = src ? [[NSAppleScript alloc] initWithSource:src] : nil;
        if (!s || ![s executeAndReturnError:&err]) {
            if ([err[NSAppleScriptErrorNumber] intValue] == userCanceledErr) return 0;
            fprintf(stderr, "uninstall: %s\n", err.description.UTF8String ?: "script not found");
            return 1;
        }
        return 0;
    }
}
