/* SPDX-License-Identifier: Apache-2.0
 *
 * Native macOS settings window for the Black Hole viewer. Built with ARC.
 * The window lists every option of the engine's table (bh_settings_mac.h),
 * grouped in tabs by the table's group, with a preset menu and a search
 * field. Values that differ from the default are written to blackhole.conf
 * ([blackhole] section); other sections and unknown keys in that file are
 * kept. The renderer reads the file at start, so Apply restarts it. */
#import <Cocoa/Cocoa.h>
#import <ServiceManagement/ServiceManagement.h>
#include "bh_settings_mac.h"
#include "bh_idle_mac.h"
#include <string.h>

static const ncz_opt_def *g_defs;
static size_t g_n;
static NSString *g_group;
static int g_applied;
static BOOL g_standalone; /* --settings: window only, Save quits */
static int g_fs_toggle;
static __weak NSWindow *g_host;
static NSMenuItem *g_fs_item;

#define BH_SUPPORT_URL "https://www.ncz-os.com/black-hole/#support"
#define BH_PRIVACY_URL "https://www.ncz-os.com/privacy/"

static void ensure_edit_menu(void);

static NSString *S(const char *s) { return s ? [NSString stringWithUTF8String:s] : @""; }

static NSString *conf_path(void)
{
    NSDictionary *env = NSProcessInfo.processInfo.environment;
    NSString *key = [NSString stringWithFormat:@"NCZ_%@_CONFIG", g_group.uppercaseString];
    NSString *ov = env[key];
    if (ov.length) return ov;
    NSString *x = env[@"XDG_CONFIG_HOME"];
    NSString *file = [g_group stringByAppendingString:@".conf"];
    if (x.length) return [[x stringByAppendingPathComponent:@"ncz-screensavers"] stringByAppendingPathComponent:file];
    return [[NSHomeDirectory() stringByAppendingPathComponent:@".config/ncz-screensavers"] stringByAppendingPathComponent:file];
}

/* ---- model: current values, file round trip ---------------------------- */

@interface BHConf : NSObject
@property NSMutableDictionary<NSString *, NSString *> *values; /* option -> value (only set ones) */
@property NSMutableArray<NSString *> *before, *after;           /* lines outside our section */
@property NSMutableArray<NSString *> *unknown;                  /* unknown keys inside it */
@property NSString *presetRead;                                 /* the preset presetSets was read for */
@property NSDictionary<NSString *, NSString *> *presetSets;
@end

static NSDictionary<NSString *, NSString *> *preset_options(NSString *ident);

static BOOL number_in(const char *v, double lo, double hi)
{
    char *end = NULL;
    double x = strtod(v, &end);
    return end != v && !*end && isfinite(x) && x >= lo && x <= hi;
}

/* Mirrors gles3_blackhole.c (nebula and mass parsing). */
static NSString *semantic_error(const char *name, const char *v)
{
    BOOL word = !strcmp(v, "auto") || !strcmp(v, "off");
    if (!strcmp(name, "nebula") && !word && !number_in(v, 0, 2))
        return @"use auto, off, or a number from 0 to 2.";
    if (!strcmp(name, "mass") && !word && !number_in(v, 5, 1e11))
        return @"use auto, off, or a mass in suns from 5 to 100 billion (100000000000).";
    return nil;
}

@implementation BHConf
- (instancetype)init
{
    if ((self = [super init])) {
        _values = [NSMutableDictionary dictionary];
        _before = [NSMutableArray array];
        _after = [NSMutableArray array];
        _unknown = [NSMutableArray array];
    }
    return self;
}

- (const ncz_opt_def *)def:(NSString *)name
{
    for (size_t i = 0; i < g_n; i++)
        if ([name isEqualToString:S(g_defs[i].name)]) return &g_defs[i];
    return NULL;
}

- (void)load:(NSString *)path
{
    NSString *text = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
    NSString *head = [NSString stringWithFormat:@"[%@]", g_group];
    int state = 0; /* 0 before our section, 1 inside, 2 after */
    for (NSString *raw in [text componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet]) {
        NSString *line = [raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        if ([line hasPrefix:@"["]) {
            if ([line isEqualToString:head]) { state = 1; continue; }
            if (state == 1) state = 2;
        }
        if (state != 1) {
            if (raw.length || state == 2) [state == 0 ? _before : _after addObject:raw];
            continue;
        }
        if (!line.length) continue; /* kept lines would add one more with every save */
        if ([line hasPrefix:@"#"] || [line hasPrefix:@";"]) { [_unknown addObject:raw]; continue; }
        NSRange eq = [line rangeOfString:@"="];
        if (eq.location == NSNotFound) { [_unknown addObject:raw]; continue; }
        NSString *k = [[line substringToIndex:eq.location] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        NSString *v = [[line substringFromIndex:eq.location + 1] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        if ([self def:k]) _values[k] = v;
        else [_unknown addObject:raw];
    }
    [self settleScene];
}

- (NSString *)value:(const ncz_opt_def *)d
{
    NSString *v = _values[S(d->name)];
    return v ?: S(d->def);
}

/* What the chosen preset sets, by option name; empty without a preset. */
- (NSDictionary<NSString *, NSString *> *)presetValues
{
    NSString *ident = _values[@"preset"] ?: @"";
    if (![ident isEqualToString:_presetRead]) {
        _presetRead = ident;
        _presetSets = ident.length ? preset_options(ident) : @{};
    }
    return _presetSets;
}

/* What the renderer will use: a preset overrides the saved settings. */
- (NSString *)effective:(const ncz_opt_def *)d
{
    return self.presetValues[S(d->name)] ?: [self value:d];
}

/* The scene is the one thing a preset does not override: a saved scene that differs
 * switches the preset off (preset_hides_scene in ncz_harness_cfg.c). Do the same
 * here, so the window shows what runs and the saved file never holds both. */
- (void)settleScene
{
    NSString *mine = _values[@"scene"], *theirs = self.presetValues[@"scene"];
    if (mine && theirs && ![mine isEqualToString:theirs]) [_values removeObjectForKey:@"preset"];
}

/* A preset picked after the scene brings its own scene. */
- (void)choosePreset:(NSString *)ident
{
    if (!ident.length) { [_values removeObjectForKey:@"preset"]; return; }
    _values[@"preset"] = ident;
    if (self.presetValues[@"scene"]) [_values removeObjectForKey:@"scene"];
}

/* A value the user picks is kept even when it equals the table default: the engine
 * treats a set option differently from an unset one (style=enhanced and other
 * options only fill in what is not set). Reset to Defaults clears everything. */
- (void)set:(const ncz_opt_def *)d to:(NSString *)v
{
    if (!v) [_values removeObjectForKey:S(d->name)];
    else _values[S(d->name)] = v;
    [self settleScene];
}

/* Validate every set value with the engine's own rules; on failure return the
 * message to show and leave the file alone. */
- (NSString *)validate
{
    for (size_t i = 0; i < g_n; i++) {
        NSString *v = _values[S(g_defs[i].name)];
        if (!v) continue;
        char out[NCZ_OPT_VALMAX], why[160] = "";
        if (ncz_opt_validate(&g_defs[i], v.UTF8String, out, sizeof out, why, sizeof why) != 0)
            return [NSString stringWithFormat:@"%@: \"%@\" is not valid (%s).", S(g_defs[i].label ?: g_defs[i].name), v, why];
        _values[S(g_defs[i].name)] = S(out);
        /* Free-text options the renderer checks itself and refuses to start on: the
         * same rules here, so a saved file can never stop the next launch. */
        NSString *why2 = semantic_error(g_defs[i].name, out);
        if (why2) return [NSString stringWithFormat:@"%@: %@", S(g_defs[i].label ?: g_defs[i].name), why2];
    }
    return nil;
}

- (BOOL)save:(NSString *)path error:(NSString **)err
{
    NSMutableArray *lines = [NSMutableArray arrayWithArray:_before];
    [lines addObject:[NSString stringWithFormat:@"[%@]", g_group]];
    for (size_t i = 0; i < g_n; i++) {
        NSString *v = _values[S(g_defs[i].name)];
        if (v.length) [lines addObject:[NSString stringWithFormat:@"%s=%@", g_defs[i].name, v]];
    }
    [lines addObjectsFromArray:_unknown];
    [lines addObjectsFromArray:_after];
    NSString *text = [[lines componentsJoinedByString:@"\n"] stringByAppendingString:@"\n"];
    NSError *e = nil;
    [NSFileManager.defaultManager createDirectoryAtPath:path.stringByDeletingLastPathComponent
                            withIntermediateDirectories:YES attributes:nil error:nil];
    if (![text writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:&e]) {
        if (err) *err = e.localizedDescription;
        return NO;
    }
    /* Direct-download build: the system screen saver host is sandboxed with its
     * own home, so the saver reads its copy from there. Keep it in step. A store
     * build is sandboxed itself and cannot (and need not) reach that folder. */
    NSDictionary *env = NSProcessInfo.processInfo.environment;
    if (!env[@"APP_SANDBOX_CONTAINER_ID"] && !env[[NSString stringWithFormat:@"NCZ_%@_CONFIG", g_group.uppercaseString]]) {
        NSString *box = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Containers/com.apple.ScreenSaver.Engine.legacyScreenSaver/Data"];
        BOOL dir = NO;
        if ([NSFileManager.defaultManager fileExistsAtPath:box isDirectory:&dir] && dir) {
            NSString *dst = [[box stringByAppendingPathComponent:@".config/ncz-screensavers"] stringByAppendingPathComponent:path.lastPathComponent];
            [NSFileManager.defaultManager createDirectoryAtPath:dst.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
            [text writeToFile:dst atomically:YES encoding:NSUTF8StringEncoding error:nil];
        }
    }
    return YES;
}
@end

/* ---- presets ----------------------------------------------------------- */

static NSArray<NSString *> *preset_dirs(void)
{
    NSMutableArray *dirs = [NSMutableArray array];
    NSString *env = NSProcessInfo.processInfo.environment[@"NCZ_PRESET_DIR"];
    if (env.length) [dirs addObject:[env stringByAppendingPathComponent:g_group]];
    [dirs addObject:[[NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"presets"] stringByAppendingPathComponent:g_group]];
    [dirs addObject:[[NSBundle.mainBundle.executablePath.stringByDeletingLastPathComponent stringByAppendingPathComponent:@"presets"] stringByAppendingPathComponent:g_group]];
    return dirs;
}

static NSDictionary<NSString *, NSString *> *preset_options(NSString *ident)
{
    NSString *head = [NSString stringWithFormat:@"[%@]", g_group];
    for (NSString *dir in preset_dirs()) {
        NSString *file = [[dir stringByAppendingPathComponent:ident] stringByAppendingPathExtension:@"conf"];
        NSString *text = [NSString stringWithContentsOfFile:file encoding:NSUTF8StringEncoding error:nil];
        if (!text) continue;
        NSMutableDictionary *out = [NSMutableDictionary dictionary];
        BOOL in = NO;
        for (NSString *raw in [text componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet]) {
            NSString *line = [raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
            if ([line hasPrefix:@"["]) { in = [line isEqualToString:head]; continue; }
            NSRange eq = [line rangeOfString:@"="];
            if (!in || eq.location == NSNotFound || [line hasPrefix:@"#"] || [line hasPrefix:@";"]) continue;
            NSString *k = [[line substringToIndex:eq.location] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
            out[k] = [[line substringFromIndex:eq.location + 1] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        }
        return out;
    }
    return @{};
}

static NSArray<NSArray<NSString *> *> *list_presets(void)
{
    for (NSString *dir in preset_dirs()) {
        NSArray *files = [NSFileManager.defaultManager contentsOfDirectoryAtPath:dir error:nil];
        if (!files.count) continue;
        NSMutableArray *out = [NSMutableArray array];
        for (NSString *f in [files sortedArrayUsingSelector:@selector(compare:)]) {
            if (![f.pathExtension isEqualToString:@"conf"]) continue;
            NSString *ident = f.stringByDeletingPathExtension, *name = ident;
            NSString *text = [NSString stringWithContentsOfFile:[dir stringByAppendingPathComponent:f] encoding:NSUTF8StringEncoding error:nil];
            for (NSString *l in [text componentsSeparatedByString:@"\n"])
                if ([l hasPrefix:@"name="]) { name = [l substringFromIndex:5]; break; }
            [out addObject:@[ ident, name ]];
        }
        [out sortUsingComparator:^NSComparisonResult(NSArray *a, NSArray *b) { return [a[1] localizedCaseInsensitiveCompare:b[1]]; }];
        return out;
    }
    return @[];
}

/* ---- window ------------------------------------------------------------ */

@interface BHFlipped : NSView
@end
@implementation BHFlipped
- (BOOL)isFlipped { return YES; }
@end

@interface BHRow : NSObject
@property const ncz_opt_def *def;
@property NSView *view;
@property NSTextField *label;
@property NSControl *control;
@property NSTextField *field;  /* number box beside a slider */
@property NSStepper *stepper;
@end
@implementation BHRow
@end

@interface BHSettings : NSObject <NSWindowDelegate, NSSearchFieldDelegate, NSTextFieldDelegate>
@property NSWindow *window;
@property BHConf *conf;
@property NSMutableArray<BHRow *> *rows;
@property NSPopUpButton *presetMenu;
@property NSTextField *presetNote;
@property NSTabView *tabs;
@property NSArray *presets;
@property NSButton *idleCheck, *idleApprove;
@property NSTextField *idleMinutes, *idleStatus;
@property NSStepper *idleStepper;
@end

static BHSettings *g_ui;

/* Capture mode renders frames to files and exits, and the screen role and
 * session options are set by the launcher per screen, and lensing and
 * plan-jitter exist for tests: none of them belong in
 * a saved configuration, so the window does not offer them. A value already in
 * the file is kept untouched on save. */
static BOOL hidden_option(const ncz_opt_def *d)
{
    static const char *const names[] = { "screen-role", "session", "fact-layout", "data-fps", "lensing", "plan-jitter",
        /* Declared for a planned sky and debris pass that the renderer does not
         * read yet: a control that changes nothing does not belong in Settings. */
        "background-detail", "galaxies", "nebulae", "nebula-kinds", "debris", "debris-infall-rate" };
    if (d->group && !strcmp(d->group, "Capture")) return YES;
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if (!strcmp(d->name, names[i])) return YES;
    return NO;
}

/* Two-way on/off choices read better as a switch than as a menu. */
static BOOL on_off_enum(const ncz_opt_def *d)
{
    return d->type == NCZ_OPT_ENUM && d->choices &&
        (!strcmp(d->choices, "on,off") || !strcmp(d->choices, "off,on"));
}

static NSString *fmt_float(double v)
{
    NSString *s = [NSString stringWithFormat:@"%.4f", v];
    while ([s hasSuffix:@"0"]) s = [s substringToIndex:s.length - 1];
    if ([s hasSuffix:@"."]) s = [s substringToIndex:s.length - 1];
    return [s isEqualToString:@"-0"] ? @"0" : s;
}

@implementation BHSettings

- (NSTextField *)label:(NSString *)t small:(BOOL)small
{
    NSTextField *f = small ? [NSTextField wrappingLabelWithString:t] : [NSTextField labelWithString:t];
    if (small) {
        f.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
        f.textColor = NSColor.secondaryLabelColor;
        f.preferredMaxLayoutWidth = 560;
        f.selectable = NO;
    }
    return f;
}

- (BHRow *)rowFor:(const ncz_opt_def *)d
{
    BHRow *r = [BHRow new];
    r.def = d;
    r.label = [self label:S(d->label && *d->label ? d->label : d->name) small:NO];
    r.label.toolTip = S(d->name);
    [r.label.widthAnchor constraintEqualToConstant:200].active = YES;
    r.label.alignment = NSTextAlignmentRight;
    r.label.lineBreakMode = NSLineBreakByTruncatingTail;

    NSMutableArray *parts = [NSMutableArray arrayWithObject:r.label];
    switch (d->type) {
    case NCZ_OPT_BOOL: {
        NSSwitch *sw = [NSSwitch new];
        sw.target = self; sw.action = @selector(changed:);
        r.control = sw;
        [parts addObject:sw];
        break;
    }
    case NCZ_OPT_ENUM: {
        if (on_off_enum(d)) {
            NSSwitch *sw = [NSSwitch new];
            sw.target = self; sw.action = @selector(changed:);
            r.control = sw;
            [parts addObject:sw];
            break;
        }
        NSPopUpButton *p = [NSPopUpButton new];
        for (NSString *c in [S(d->choices) componentsSeparatedByString:@","]) if (c.length) [p addItemWithTitle:c];
        p.target = self; p.action = @selector(changed:);
        r.control = p;
        [parts addObject:p];
        break;
    }
    case NCZ_OPT_FLOAT:
    case NCZ_OPT_INT: {
        BOOL ranged = d->max > d->min;
        NSTextField *box = [NSTextField textFieldWithString:@""];
        box.delegate = self;
        box.target = self; box.action = @selector(changed:);
        [box.widthAnchor constraintEqualToConstant:80].active = YES;
        r.field = box;
        if (ranged && d->type == NCZ_OPT_FLOAT) {
            NSSlider *s = [NSSlider sliderWithValue:d->min minValue:d->min maxValue:d->max target:self action:@selector(changed:)];
            s.continuous = YES;
            [s setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
            [s.widthAnchor constraintGreaterThanOrEqualToConstant:220].active = YES;
            r.control = s;
            [parts addObjectsFromArray:@[ s, box ]];
        } else {
            r.control = box;
            [parts addObject:box];
            if (ranged) {
                NSStepper *st = [NSStepper new];
                st.minValue = d->min; st.maxValue = d->max; st.increment = 1; st.valueWraps = NO;
                st.target = self; st.action = @selector(changed:);
                r.stepper = st;
                [parts addObject:st];
            }
        }
        if (ranged) {
            NSTextField *range = [self label:[NSString stringWithFormat:@"%@ to %@", fmt_float(d->min), fmt_float(d->max)] small:YES];
            [range.widthAnchor constraintEqualToConstant:90].active = YES;
            [parts addObject:range];
        }
        break;
    }
    case NCZ_OPT_STRING:
    case NCZ_OPT_LIST: {
        NSTextField *t = [NSTextField textFieldWithString:@""];
        t.placeholderString = *d->def ? [@"Default: " stringByAppendingString:S(d->def)] : @"None";
        t.delegate = self;
        t.target = self; t.action = @selector(changed:);
        [t.widthAnchor constraintGreaterThanOrEqualToConstant:260].active = YES;
        if (d->type == NCZ_OPT_LIST || (d->choices && *d->choices))
            t.toolTip = [@"Comma-separated, from: " stringByAppendingString:[S(d->choices) stringByReplacingOccurrencesOfString:@"," withString:@", "]];
        r.control = t;
        [parts addObject:t];
        break;
    }
    }
    NSStackView *line = [NSStackView stackViewWithViews:parts];
    line.alignment = NSLayoutAttributeCenterY;
    line.spacing = 10;
    NSStackView *v;
    if (d->desc && *d->desc) {
        NSTextField *desc = [self label:S(d->desc) small:YES];
        NSStackView *indent = [NSStackView stackViewWithViews:@[ [NSView new], desc ]];
        [indent.views[0].widthAnchor constraintEqualToConstant:200].active = YES;
        indent.spacing = 10;
        indent.alignment = NSLayoutAttributeTop;
        v = [NSStackView stackViewWithViews:@[ line, indent ]];
    } else v = [NSStackView stackViewWithViews:@[ line ]];
    v.orientation = NSUserInterfaceLayoutOrientationVertical;
    v.alignment = NSLayoutAttributeLeading;
    v.spacing = 3;
    r.view = v;
    return r;
}

- (void)show:(BHRow *)r
{
    const ncz_opt_def *d = r.def;
    NSString *v = [self.conf effective:d];
    switch (d->type) {
    case NCZ_OPT_BOOL: ((NSSwitch *)r.control).state = [v isEqualToString:@"true"] ? NSControlStateValueOn : NSControlStateValueOff; break;
    case NCZ_OPT_ENUM: {
        if ([r.control isKindOfClass:NSSwitch.class]) {
            ((NSSwitch *)r.control).state = [v isEqualToString:@"on"] ? NSControlStateValueOn : NSControlStateValueOff;
            break;
        }
        NSPopUpButton *p = (NSPopUpButton *)r.control;
        if (![p itemWithTitle:v]) [p addItemWithTitle:v];
        [p selectItemWithTitle:v];
        break;
    }
    case NCZ_OPT_FLOAT:
    case NCZ_OPT_INT:
        r.field.stringValue = v;
        if ([r.control isKindOfClass:NSSlider.class]) r.control.doubleValue = v.doubleValue;
        if (r.stepper) r.stepper.doubleValue = v.doubleValue;
        break;
    default:
        ((NSTextField *)r.control).stringValue = [v isEqualToString:S(d->def)] ? @"" : v;
        break;
    }
    /* A setting the preset decides is shown as it will look, but cannot be changed
     * here: the preset would win. The scene stays open; picking one ends the preset. */
    BOOL fixed = self.conf.presetValues[S(d->name)] != nil && strcmp(d->name, "scene");
    r.control.enabled = r.field.enabled = r.stepper.enabled = !fixed;
    r.label.textColor = fixed ? NSColor.secondaryLabelColor : NSColor.labelColor;
    BOOL custom = self.conf.values[S(d->name)] != nil && !fixed;
    r.label.font = custom ? [NSFont boldSystemFontOfSize:NSFont.systemFontSize] : [NSFont systemFontOfSize:NSFont.systemFontSize];
}

- (void)showAll
{
    for (BHRow *r in self.rows) [self show:r];
    NSString *p = self.conf.values[@"preset"] ?: @"";
    [self.presetMenu selectItemAtIndex:0];
    for (NSMenuItem *it in self.presetMenu.itemArray)
        if ([it.representedObject isEqualToString:p]) [self.presetMenu selectItem:it];
    NSDictionary *sets = self.conf.presetValues;
    NSString *scene = sets[@"scene"];
    self.presetNote.stringValue = scene
        ? [NSString stringWithFormat:@"This preset shows the %@ scene. The settings it decides are gray. Pick another scene to turn the preset off.", scene]
        : sets.count ? @"The settings this preset decides are gray. Choose None to change them." : @"";
    self.presetNote.hidden = !sets.count;
}

- (BHRow *)rowOf:(id)sender
{
    for (BHRow *r in self.rows)
        if (r.control == sender || r.field == sender || r.stepper == sender) return r;
    return nil;
}

- (void)changed:(id)sender
{
    BHRow *r = [self rowOf:sender];
    if (!r) return;
    const ncz_opt_def *d = r.def;
    NSString *v;
    if (d->type == NCZ_OPT_BOOL) v = ((NSSwitch *)sender).state == NSControlStateValueOn ? @"true" : @"false";
    else if (d->type == NCZ_OPT_ENUM && [sender isKindOfClass:NSSwitch.class])
        v = ((NSSwitch *)sender).state == NSControlStateValueOn ? @"on" : @"off";
    else if (d->type == NCZ_OPT_ENUM) v = ((NSPopUpButton *)sender).titleOfSelectedItem;
    else if (d->type == NCZ_OPT_FLOAT || d->type == NCZ_OPT_INT) {
        double x = (sender == r.field) ? r.field.doubleValue : [sender doubleValue];
        if (d->max > d->min) x = x < d->min ? d->min : x > d->max ? d->max : x;
        v = d->type == NCZ_OPT_INT ? [NSString stringWithFormat:@"%ld", (long)llround(x)] : fmt_float(x);
        if (sender == r.field && !r.field.stringValue.length) v = S(d->def);
    } else {
        v = [((NSTextField *)sender).stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        if (!v.length) v = S(d->def);
    }
    NSString *before = self.conf.values[@"preset"];
    [self.conf set:d to:v];
    if (before && !self.conf.values[@"preset"]) [self showAll]; /* the scene switched the preset off */
    else [self show:r];
}

- (void)controlTextDidEndEditing:(NSNotification *)n
{
    if ([n.object isKindOfClass:NSSearchField.class]) return;
    [self changed:n.object];
}

- (void)controlTextDidChange:(NSNotification *)n
{
    if (![n.object isKindOfClass:NSSearchField.class]) return;
    NSString *q = ((NSSearchField *)n.object).stringValue;
    NSTabViewItem *firstHit = nil;
    for (BHRow *r in self.rows) {
        BOOL hit = !q.length || [S(r.def->name) localizedCaseInsensitiveContainsString:q] ||
            [S(r.def->label) localizedCaseInsensitiveContainsString:q] || [S(r.def->desc) localizedCaseInsensitiveContainsString:q];
        r.view.hidden = !hit;
        if (hit && q.length && !firstHit)
            for (NSTabViewItem *it in self.tabs.tabViewItems)
                if ([r.view isDescendantOf:it.view]) firstHit = it;
    }
    if (firstHit && ![self visibleRowsIn:self.tabs.selectedTabViewItem]) [self.tabs selectTabViewItem:firstHit];
}

- (BOOL)visibleRowsIn:(NSTabViewItem *)it
{
    for (BHRow *r in self.rows) if (!r.view.hidden && [r.view isDescendantOf:it.view]) return YES;
    return NO;
}

- (void)presetChosen:(NSPopUpButton *)p
{
    [self.conf choosePreset:p.selectedItem.representedObject];
    [self showAll];
}

- (void)restoreDefaults:(id)sender
{
    NSAlert *a = [NSAlert new];
    a.messageText = @"Reset all settings to their defaults?";
    a.informativeText = g_standalone ? @"Every setting, including the preset, goes back to its default. Nothing is saved until you click Save."
                                     : @"Every setting, including the preset, goes back to its default. Nothing changes until you click Apply and Restart.";
    [a addButtonWithTitle:@"Reset"];
    [a addButtonWithTitle:@"Cancel"];
    a.buttons[0].hasDestructiveAction = YES;
    [a beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse r) {
        if (r != NSAlertFirstButtonReturn) return;
        [self.conf.values removeAllObjects];
        [self idleReset];
        [self showAll];
    }];
}

- (void)cancel:(id)sender
{
    [self.window close];
}

- (void)apply:(id)sender
{
    [self.window makeFirstResponder:nil]; /* commit a field still being edited */
    NSString *why = [self.conf validate], *err = nil;
    if (!why && ![self.conf save:conf_path() error:&err]) why = [@"The settings could not be saved: " stringByAppendingString:err ?: @"unknown error"];
    if (!why) why = [self idleCommit];
    if (why) {
        NSAlert *a = [NSAlert new];
        a.messageText = @"Settings not applied";
        a.informativeText = why;
        [a beginSheetModalForWindow:self.window completionHandler:nil];
        return;
    }
    if (g_standalone) { [NSApp terminate:nil]; return; }
    g_applied = 1;
    [self.window close];
}

- (NSScrollView *)pageFor:(NSArray<BHRow *> *)rows
{
    NSStackView *stack = [NSStackView stackViewWithViews:[rows valueForKey:@"view"]];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.spacing = 14;
    stack.edgeInsets = NSEdgeInsetsMake(16, 12, 16, 16);
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    BHFlipped *doc = [BHFlipped new];
    doc.translatesAutoresizingMaskIntoConstraints = NO;
    [doc addSubview:stack];
    /* Every row spans the page, so sliders, value boxes and ranges line up
     * in columns whatever the length of the row's description. */
    for (BHRow *r in rows) {
        NSEdgeInsets in = stack.edgeInsets;
        [r.view.widthAnchor constraintEqualToAnchor:stack.widthAnchor constant:-(in.left + in.right)].active = YES;
        NSView *line = ((NSStackView *)r.view).views.firstObject;
        [line.widthAnchor constraintEqualToAnchor:r.view.widthAnchor].active = YES;
    }
    NSScrollView *sv = [NSScrollView new];
    sv.hasVerticalScroller = YES;
    sv.drawsBackground = NO;
    sv.documentView = doc;
    [NSLayoutConstraint activateConstraints:@[
        [stack.topAnchor constraintEqualToAnchor:doc.topAnchor],
        [stack.leadingAnchor constraintEqualToAnchor:doc.leadingAnchor],
        [stack.trailingAnchor constraintEqualToAnchor:doc.trailingAnchor],
        [stack.bottomAnchor constraintEqualToAnchor:doc.bottomAnchor],
        [doc.topAnchor constraintEqualToAnchor:sv.contentView.topAnchor],
        [doc.leadingAnchor constraintEqualToAnchor:sv.contentView.leadingAnchor],
        [doc.widthAnchor constraintEqualToAnchor:sv.contentView.widthAnchor],
    ]];
    return sv;
}

/* Store build only: the bundle carries a launch agent that starts the view as a
 * screen saver after the idle time set here (bh_idle_mac.m). The direct-download
 * build installs a real system screen saver instead and has no agent. */
- (NSView *)idleRow
{
    if (!bh_idle_mac_available()) return nil;
    if (@available(macOS 13.0, *)) {
        NSUserDefaults *d = NSUserDefaults.standardUserDefaults;
        [d registerDefaults:@{ BH_IDLE_MINUTES : @5 }];
        SMAppService *svc = bh_idle_mac_service();
        BOOL on = [d boolForKey:BH_IDLE_ENABLED] && svc.status != SMAppServiceStatusNotRegistered;
        NSButton *check = [NSButton checkboxWithTitle:@"Start as a screen saver after" target:self action:@selector(idleChanged:)];
        check.state = on ? NSControlStateValueOn : NSControlStateValueOff;
        NSTextField *mins = [NSTextField textFieldWithString:[NSString stringWithFormat:@"%ld", (long)[d integerForKey:BH_IDLE_MINUTES]]];
        [mins.widthAnchor constraintEqualToConstant:44].active = YES;
        mins.target = self; mins.action = @selector(idleChanged:);
        NSStepper *st = [NSStepper new];
        st.minValue = 1; st.maxValue = 120; st.increment = 1;
        st.integerValue = [d integerForKey:BH_IDLE_MINUTES];
        st.target = self; st.action = @selector(idleChanged:);
        NSTextField *status = [self label:@"" small:YES];
        NSButton *approve = [NSButton buttonWithTitle:@"Open Login Items" target:self action:@selector(openLoginItems:)];
        self.idleCheck = check; self.idleMinutes = mins; self.idleStepper = st; self.idleStatus = status; self.idleApprove = approve;
        NSStackView *row = [NSStackView stackViewWithViews:@[ check, mins, st, [NSTextField labelWithString:@"minutes of inactivity"], [NSView new], approve ]];
        row.spacing = 6;
        row.alignment = NSLayoutAttributeCenterY;
        NSTextField *help = [self label:@"Runs full screen and closes on any key, click or mouse movement. The display still sleeps on its usual schedule. "
                                           "When on, NCZ Black Hole adds a small background helper to Login Items: it starts when you log in, shows an icon "
                                           "in the menu bar, and keeps running after you quit the app, to watch for inactivity. Turn this off to remove "
                                           "it. Takes effect when you apply."
                                  small:YES];
        NSStackView *box = [NSStackView stackViewWithViews:@[ row, help, status ]];
        box.orientation = NSUserInterfaceLayoutOrientationVertical;
        box.alignment = NSLayoutAttributeLeading;
        box.spacing = 4;
        [self idleRefresh];
        [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidBecomeKeyNotification object:nil queue:nil
                                                    usingBlock:^(NSNotification *n) { if (n.object == self.window) [self idleRefresh]; }];
        return box;
    }
    return nil;
}

- (void)idleRefresh API_AVAILABLE(macos(13.0))
{
    SMAppService *svc = bh_idle_mac_service();
    BOOL want = self.idleCheck.state == NSControlStateValueOn;
    BOOL approval = want && svc.status == SMAppServiceStatusRequiresApproval;
    self.idleApprove.hidden = !approval;
    BOOL failing = want && !approval && bh_idle_mac_not_starting();
    BOOL paused = want && [NSUserDefaults.standardUserDefaults boolForKey:BH_IDLE_PAUSED];
    self.idleStatus.stringValue = approval ? @"macOS needs your approval: turn on NCZ Black Hole in System Settings, Login Items."
                                : failing  ? @"The background helper did not start. Apply again to retry, or restart the Mac."
                                : paused   ? @"Paused in the menu bar icon's menu." : @"";
    self.idleStatus.hidden = !self.idleStatus.stringValue.length;
}

/* The checkbox and minutes only change this window; Apply makes them take effect
 * (idleCommit), Cancel drops them, Reset puts them back to off and 5 minutes. */
- (void)idleChanged:(id)sender
{
    if (@available(macOS 13.0, *)) {
        NSInteger m = sender == self.idleStepper ? self.idleStepper.integerValue : self.idleMinutes.integerValue;
        if (m < 1) m = 1;
        if (m > 120) m = 120;
        self.idleMinutes.stringValue = [NSString stringWithFormat:@"%ld", (long)m];
        self.idleStepper.integerValue = m;
        [self idleRefresh];
    }
}

/* Show what is in effect now (on reopening the window). */
- (void)idleLoad
{
    if (!self.idleCheck) return;
    if (@available(macOS 13.0, *)) {
        NSUserDefaults *d = NSUserDefaults.standardUserDefaults;
        SMAppService *svc = bh_idle_mac_service();
        BOOL on = [d boolForKey:BH_IDLE_ENABLED] && svc.status != SMAppServiceStatusNotRegistered;
        self.idleCheck.state = on ? NSControlStateValueOn : NSControlStateValueOff;
        self.idleMinutes.stringValue = [NSString stringWithFormat:@"%ld", (long)[d integerForKey:BH_IDLE_MINUTES]];
        self.idleStepper.integerValue = [d integerForKey:BH_IDLE_MINUTES];
        [self idleRefresh];
    }
}

- (void)idleReset
{
    if (!self.idleCheck) return;
    self.idleCheck.state = NSControlStateValueOff;
    self.idleMinutes.stringValue = @"5";
    self.idleStepper.integerValue = 5;
    if (@available(macOS 13.0, *)) [self idleRefresh];
}

/* Apply: store the choice and register or remove the login item. Returns an error
 * message to show, or nil. */
- (NSString *)idleCommit
{
    if (!self.idleCheck) return nil;
    if (@available(macOS 13.0, *)) {
        NSUserDefaults *d = NSUserDefaults.standardUserDefaults;
        BOOL on = self.idleCheck.state == NSControlStateValueOn;
        [d setInteger:self.idleStepper.integerValue forKey:BH_IDLE_MINUTES];
        [d setBool:on forKey:BH_IDLE_ENABLED];
        NSError *e = bh_idle_mac_commit(on);
        [self idleRefresh];
        if (e) {
            [d setBool:NO forKey:BH_IDLE_ENABLED];
            return [NSString stringWithFormat:@"Screen saver mode could not be turned %@: %@", on ? @"on" : @"off", e.localizedDescription];
        }
    }
    return nil;
}

- (void)openSupport:(id)sender
{
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@BH_SUPPORT_URL]];
}

- (void)openPrivacy:(id)sender
{
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@BH_PRIVACY_URL]];
}

- (void)openLoginItems:(id)sender
{
    if (@available(macOS 13.0, *)) [SMAppService openSystemSettingsLoginItems];
}

- (void)build
{
    self.conf = [BHConf new];
    [self.conf load:conf_path()];
    self.rows = [NSMutableArray array];

    NSArray *order = @[ @"Scene", @"Camera", @"Look", @"Jets", @"Sky", @"Image", @"Physics", @"Geometry", @"Overlay", @"System" ];
    NSMutableArray *groups = [order mutableCopy];
    NSMutableDictionary<NSString *, NSMutableArray *> *byGroup = [NSMutableDictionary dictionary];
    for (size_t i = 0; i < g_n; i++) {
        if (!strcmp(g_defs[i].name, "preset")) continue; /* has its own menu */
        if (hidden_option(&g_defs[i])) continue;
        NSString *gname = S(g_defs[i].group).length ? S(g_defs[i].group) : @"Other";
        if (![groups containsObject:gname]) [groups addObject:gname];
        BHRow *r = [self rowFor:&g_defs[i]];
        [self.rows addObject:r];
        if (!byGroup[gname]) byGroup[gname] = [NSMutableArray array];
        [byGroup[gname] addObject:r];
    }

    self.tabs = [NSTabView new];
    for (NSString *gname in groups) {
        if (!byGroup[gname].count) continue;
        NSTabViewItem *it = [[NSTabViewItem alloc] initWithIdentifier:gname];
        it.label = gname;
        it.view = [self pageFor:byGroup[gname]];
        [self.tabs addTabViewItem:it];
    }

    self.presetMenu = [NSPopUpButton new];
    [self.presetMenu addItemWithTitle:@"None"];
    self.presetMenu.lastItem.representedObject = @"";
    self.presets = list_presets();
    if (self.presets.count) [self.presetMenu.menu addItem:NSMenuItem.separatorItem];
    for (NSArray *p in self.presets) {
        [self.presetMenu addItemWithTitle:p[1]];
        self.presetMenu.lastItem.representedObject = p[0];
    }
    self.presetMenu.target = self;
    self.presetMenu.action = @selector(presetChosen:);
    self.presetMenu.toolTip = @"A preset sets the scene and look of a named object or style. Settings it does not decide stay as you set them.";

    NSSearchField *search = [NSSearchField new];
    search.placeholderString = @"Search settings";
    search.delegate = self;
    [search.widthAnchor constraintEqualToConstant:220].active = YES;

    /* Reset sits in the top bar, next to the preset, so it is easy to find. */
    NSButton *defaults = [NSButton buttonWithTitle:@"Reset to Defaults" target:self action:@selector(restoreDefaults:)];
    defaults.image = [NSImage imageWithSystemSymbolName:@"arrow.counterclockwise" accessibilityDescription:nil];
    defaults.imagePosition = NSImageLeading;
    defaults.bezelColor = NSColor.systemOrangeColor;
    defaults.toolTip = @"Put every setting back to its default";
    NSStackView *top = [NSStackView stackViewWithViews:@[ [NSTextField labelWithString:@"Preset:"], self.presetMenu, defaults, [NSView new], search ]];
    top.spacing = 8;
    [top setHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];

    NSButton *cancel = [NSButton buttonWithTitle:@"Cancel" target:self action:@selector(cancel:)];
    cancel.keyEquivalent = @"\033";
    NSButton *apply = [NSButton buttonWithTitle:g_standalone ? @"Save" : @"Apply and Restart" target:self action:@selector(apply:)];
    apply.keyEquivalent = @"\r";
    NSTextField *note = [self label:g_standalone ? @"Used the next time NCZ Black Hole starts." : @"The view restarts to use the new settings." small:YES];
    NSStackView *bottom = [NSStackView stackViewWithViews:@[ note, [NSView new], cancel, apply ]];
    bottom.spacing = 8;

    NSView *idle = [self idleRow];
    self.presetNote = [self label:@"" small:YES];
    NSArray *rootViews = idle ? @[ idle, top, self.presetNote, self.tabs, bottom ] : @[ top, self.presetNote, self.tabs, bottom ];
    NSStackView *root = [NSStackView stackViewWithViews:rootViews];
    root.orientation = NSUserInterfaceLayoutOrientationVertical;
    root.alignment = NSLayoutAttributeLeading;
    root.spacing = 12;
    root.edgeInsets = NSEdgeInsetsMake(16, 16, 16, 16);
    root.translatesAutoresizingMaskIntoConstraints = NO;
    for (NSView *v in rootViews)
        [v.widthAnchor constraintEqualToAnchor:root.widthAnchor constant:-32].active = YES;

    self.window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 860, 640)
                                              styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable
                                                backing:NSBackingStoreBuffered defer:NO];
    self.window.title = @"NCZ Black Hole Settings";
    self.window.releasedWhenClosed = NO;
    self.window.delegate = self;
    self.window.minSize = NSMakeSize(860, 420);
    self.window.maxSize = NSMakeSize(860, 4000);
    self.window.level = NSFloatingWindowLevel;
    self.window.collectionBehavior = NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorMoveToActiveSpace;
    self.window.contentView = root;
    [root.heightAnchor constraintGreaterThanOrEqualToConstant:420].active = YES;
    [self showAll];
    [self.window center];
}

- (void)windowWillClose:(NSNotification *)n
{
    [NSCursor unhide];
    if (g_standalone) [NSApp terminate:nil];
}

- (void)toggleFullScreenMode:(id)sender
{
    fprintf(stderr, "[diag] fullscreen toggle from View menu\n");
    g_fs_toggle = 1;
}

- (void)open:(id)sender
{
    if (!self.window) [self build];
    else { [self.conf.values removeAllObjects]; [self.conf.before removeAllObjects]; [self.conf.after removeAllObjects];
           [self.conf.unknown removeAllObjects]; [self.conf load:conf_path()]; [self showAll]; [self idleLoad]; }
    [NSCursor unhide];
    NSWindowLevel lv = NSFloatingWindowLevel;
    if (g_host && g_host.level >= lv) lv = g_host.level + 1;
    if (!g_standalone) self.window.level = lv;
    [NSApp activateIgnoringOtherApps:YES];
    [self.window makeKeyAndOrderFront:nil];
    [self.window makeFirstResponder:nil]; /* no field grabs the keyboard on open */
}

/* Settings in the menu of the idle helper. A window that is already open keeps its
 * edits and only comes to the front. */
- (void)showFromHelper:(NSNotification *)n
{
    (void)n;
    if (self.window.isMiniaturized) [self.window deminiaturize:nil];
    if (self.window.isVisible) {
        [NSApp activateIgnoringOtherApps:YES];
        [self.window makeKeyAndOrderFront:nil];
        [self.window orderFrontRegardless];
    } else [self open:nil];
    [NSDistributedNotificationCenter.defaultCenter postNotificationName:BH_SETTINGS_SHOWN
        object:NSBundle.mainBundle.bundleIdentifier userInfo:nil deliverImmediately:YES];
}

- (void)listen
{
    [NSDistributedNotificationCenter.defaultCenter addObserver:self selector:@selector(showFromHelper:)
        name:BH_SETTINGS_SHOW object:NSBundle.mainBundle.bundleIdentifier
        suspensionBehavior:NSNotificationSuspensionBehaviorDeliverImmediately];
}
@end

void bh_settings_mac_init(const ncz_opt_def *defs, size_t n, const char *group)
{
    if (g_ui || !defs || !n) return;
    g_defs = defs; g_n = n; g_group = S(group && *group ? group : "blackhole");
    g_ui = [BHSettings new];
    [g_ui listen];
    ensure_edit_menu();
    NSMenu *appMenu = NSApp.mainMenu.itemArray.firstObject.submenu;
    if (appMenu) {
        /* SDL's default app menu already has a disabled "Settings..." (Command-comma):
         * take it over instead of adding a second one. */
        NSMenuItem *it = nil;
        for (NSMenuItem *x in appMenu.itemArray)
            if ([x.keyEquivalent isEqualToString:@","] && !(x.keyEquivalentModifierMask & ~NSEventModifierFlagCommand)) { it = x; break; }
        if (!it) {
            it = [[NSMenuItem alloc] initWithTitle:@"Settings\u2026" action:nil keyEquivalent:@","];
            NSInteger at = appMenu.numberOfItems > 0 ? 1 : 0;
            [appMenu insertItem:NSMenuItem.separatorItem atIndex:at];
            [appMenu insertItem:it atIndex:at + 1];
        }
        it.title = @"Settings\u2026";
        it.action = @selector(open:);
        it.target = g_ui;
        it.enabled = YES;
    }
    /* Fullscreen here is a borderless display-sized window (no Spaces), so the
     * system's own Enter Full Screen item does not apply: drive our own. */
    NSMenu *bar = NSApp.mainMenu;
    if (bar && ![bar itemWithTitle:@"View"]) {
        NSMenu *view = [[NSMenu alloc] initWithTitle:@"View"];
        g_fs_item = [[NSMenuItem alloc] initWithTitle:@"Exit Full Screen" action:@selector(toggleFullScreenMode:) keyEquivalent:@"f"];
        g_fs_item.keyEquivalentModifierMask = NSEventModifierFlagControl | NSEventModifierFlagCommand;
        g_fs_item.target = g_ui;
        [view addItem:g_fs_item];
        NSMenuItem *vi = [[NSMenuItem alloc] initWithTitle:@"View" action:nil keyEquivalent:@""];
        vi.submenu = view;
        NSInteger edit = [bar indexOfItemWithTitle:@"Edit"];
        [bar insertItem:vi atIndex:edit >= 0 ? edit + 1 : bar.numberOfItems];
    }
    /* Help: support and the privacy policy, as App Review expects them in the app. */
    if (bar && ![bar itemWithTitle:@"Help"]) {
        NSMenu *help = [[NSMenu alloc] initWithTitle:@"Help"];
        NSMenuItem *sup = [help addItemWithTitle:@"NCZ Black Hole Support" action:@selector(openSupport:) keyEquivalent:@""];
        sup.target = g_ui;
        NSMenuItem *priv = [help addItemWithTitle:@"Privacy Policy" action:@selector(openPrivacy:) keyEquivalent:@""];
        priv.target = g_ui;
        NSMenuItem *hi = [[NSMenuItem alloc] initWithTitle:@"Help" action:nil keyEquivalent:@""];
        hi.submenu = help;
        [bar addItem:hi];
        NSApp.helpMenu = help;
    }
}

void bh_settings_mac_set_host(void *nswindow)
{
    g_host = (__bridge NSWindow *)nswindow;
}

int bh_settings_mac_take_fullscreen_toggle(void)
{
    int t = g_fs_toggle;
    g_fs_toggle = 0;
    return t;
}

void bh_settings_mac_note_fullscreen(int on)
{
    g_fs_item.title = on ? @"Exit Full Screen" : @"Enter Full Screen";
}

/* Text fields only get Cut, Copy, Paste and Select All from an Edit menu. */
static void ensure_edit_menu(void)
{
    NSMenu *bar = NSApp.mainMenu;
    if (!bar) { bar = [NSMenu new]; NSApp.mainMenu = bar; }
    if ([bar itemWithTitle:@"Edit"]) return;
    NSMenu *edit = [[NSMenu alloc] initWithTitle:@"Edit"];
    [edit addItemWithTitle:@"Undo" action:@selector(undo:) keyEquivalent:@"z"];
    [edit addItemWithTitle:@"Redo" action:@selector(redo:) keyEquivalent:@"Z"];
    [edit addItem:NSMenuItem.separatorItem];
    [edit addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
    [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
    [edit addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"];
    [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
    NSMenuItem *it = [[NSMenuItem alloc] initWithTitle:@"Edit" action:nil keyEquivalent:@""];
    it.submenu = edit;
    [bar insertItem:it atIndex:bar.numberOfItems > 0 ? 1 : 0];
}

int bh_settings_mac_run_standalone(const ncz_opt_def *defs, size_t n, const char *group)
{
    @autoreleasepool {
        if (!defs || !n) return 1;
        [NSApplication sharedApplication];
        NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
        NSMenu *bar = [NSMenu new];
        NSMenuItem *appItem = [NSMenuItem new];
        NSMenu *appMenu = [NSMenu new];
        [appMenu addItemWithTitle:@"Quit NCZ Black Hole Settings" action:@selector(terminate:) keyEquivalent:@"q"];
        appItem.submenu = appMenu;
        [bar addItem:appItem];
        NSApp.mainMenu = bar;
        g_standalone = YES;
        g_defs = defs; g_n = n; g_group = S(group && *group ? group : "blackhole");
        ensure_edit_menu();
        g_ui = [BHSettings new];
        [g_ui listen];
        bh_idle_mac_check();
        [g_ui open:nil];
        [g_ui.window orderFrontRegardless]; /* also when macOS keeps another app active */
        g_ui.window.level = NSNormalWindowLevel;
        [NSApp run];
        return 0;
    }
}

void bh_settings_mac_open(void)
{
    [g_ui open:nil];
}

int bh_settings_mac_is_open(void)
{
    return g_ui && g_ui.window && g_ui.window.isVisible;
}

int bh_settings_mac_take_apply(void)
{
    int a = g_applied;
    g_applied = 0;
    return a;
}

/* The last choice between a scene and a preset with another scene wins, and the
 * window shows and saves only that one. */
static int preset_selftest(NSString *p)
{
    BHConf *probe = [BHConf new];
    const ncz_opt_def *sc = [probe def:@"scene"], *ms = [probe def:@"mass"];
    if (!sc || !ms || ![probe def:@"preset"]) return 0; /* another saver's table */
    NSString *root = [p stringByAppendingString:@".presets"], *dir = [root stringByAppendingPathComponent:g_group];
    [NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
    [[NSString stringWithFormat:@"[preset]\nname=T\n[%@]\nscene=quasar\nmass=6e10\n", g_group]
        writeToFile:[dir stringByAppendingPathComponent:@"st-object.conf"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
    [[NSString stringWithFormat:@"[preset]\nname=L\n[%@]\nmass=7\n", g_group]
        writeToFile:[dir stringByAppendingPathComponent:@"st-look.conf"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
    setenv("NCZ_PRESET_DIR", root.fileSystemRepresentation, 1);
    int bad = 0;
#define WANT(c) do { if (!(c)) { fprintf(stderr, "selftest: preset and scene: %s\n", #c); bad = 1; } } while (0)
    BHConf *c = [BHConf new];
    WANT([[c effective:sc] isEqualToString:@"random"] && !c.values[@"preset"]); /* nothing saved */
    [c set:sc to:@"binary"];
    [c choosePreset:@"st-object"];
    WANT(!c.values[@"scene"] && [[c effective:sc] isEqualToString:@"quasar"] && [[c effective:ms] isEqualToString:@"6e10"]);
    [c set:sc to:@"quasar"];
    WANT(c.values[@"preset"]);              /* the scene the preset shows anyway */
    [c set:ms to:@"5"];
    WANT(c.values[@"preset"] && [[c effective:ms] isEqualToString:@"6e10"]);
    [c set:sc to:@"merger"];
    WANT(!c.values[@"preset"] && [[c effective:sc] isEqualToString:@"merger"] && [[c effective:ms] isEqualToString:@"5"]);
    [c choosePreset:@"st-look"];
    WANT([[c effective:sc] isEqualToString:@"merger"] && [[c effective:ms] isEqualToString:@"7"]);
    [c choosePreset:@""];
    WANT(!c.values[@"preset"] && [[c effective:ms] isEqualToString:@"5"]);
    [c choosePreset:@"st-object"];
    [c set:sc to:@"random"];
    WANT(!c.values[@"preset"] && [[c effective:sc] isEqualToString:@"random"]);
    /* A file from an earlier version holds both: the scene is what runs and what is shown. */
    NSString *old = [NSString stringWithFormat:@"[%@]\n\npreset=st-object\nscene=binary\n\n\n", g_group];
    [old writeToFile:p atomically:YES encoding:NSUTF8StringEncoding error:nil];
    BHConf *f = [BHConf new];
    [f load:p];
    WANT(!f.values[@"preset"] && [[f effective:sc] isEqualToString:@"binary"]);
    WANT([f save:p error:nil]);
    WANT([[NSString stringWithContentsOfFile:p encoding:NSUTF8StringEncoding error:nil]
        isEqualToString:([NSString stringWithFormat:@"[%@]\nscene=binary\n", g_group])]);
    /* The same through the controls of the window, which is built but never shown. */
    CFDictionaryRef session = CGSessionCopyCurrentDictionary();
    if (session) {
        CFRelease(session);
        char name[64], *had = NULL;
        snprintf(name, sizeof name, "NCZ_%s_CONFIG", g_group.uppercaseString.UTF8String);
        if (getenv(name)) had = strdup(getenv(name));
        setenv(name, p.fileSystemRepresentation, 1);
        [NSApplication sharedApplication];
        BHSettings *ui = [BHSettings new];
        [ui build];
        BHRow *scene = nil, *mass = nil;
        for (BHRow *r in ui.rows) {
            if (r.def == sc) scene = r;
            if (r.def == ms) mass = r;
        }
        NSPopUpButton *menu = (NSPopUpButton *)scene.control;
        WANT([menu.titleOfSelectedItem isEqualToString:@"binary"] && ui.presetNote.hidden && mass.control.enabled);
        [ui.presetMenu selectItemAtIndex:[ui.presetMenu indexOfItemWithRepresentedObject:@"st-object"]];
        [ui.presetMenu sendAction:ui.presetMenu.action to:ui.presetMenu.target];
        WANT([menu.titleOfSelectedItem isEqualToString:@"quasar"] && menu.enabled && !ui.presetNote.hidden);
        WANT(!mass.control.enabled && [mass.control.stringValue isEqualToString:@"6e10"]);
        [menu selectItemWithTitle:@"merger"];
        [menu sendAction:menu.action to:menu.target];
        WANT(ui.presetMenu.indexOfSelectedItem == 0 && ui.presetNote.hidden && mass.control.enabled);
        WANT([menu.titleOfSelectedItem isEqualToString:@"merger"] && [ui.conf.values[@"scene"] isEqualToString:@"merger"]);
        if (had) { setenv(name, had, 1); free(had); } else unsetenv(name);
    }
#undef WANT
    unsetenv("NCZ_PRESET_DIR");
    [NSFileManager.defaultManager removeItemAtPath:root error:nil];
    return bad;
}

int bh_settings_mac_selftest(const ncz_opt_def *defs, size_t n, const char *group, const char *path)
{
    @autoreleasepool {
        g_defs = defs; g_n = n; g_group = S(group && *group ? group : "blackhole");
        NSString *p = S(path);
        [@"# kept comment\n[other]\nx=1\n[blackhole]\nunknown-key=7\n" writeToFile:p atomically:YES encoding:NSUTF8StringEncoding error:nil];
        BHConf *c = [BHConf new];
        [c load:p];
        const ncz_opt_def *fl = NULL, *en = NULL, *bo = NULL;
        for (size_t i = 0; i < n; i++) {
            if (!fl && defs[i].type == NCZ_OPT_FLOAT && defs[i].max > defs[i].min) fl = &defs[i];
            if (!en && defs[i].type == NCZ_OPT_ENUM && strchr(defs[i].choices, ',')) en = &defs[i];
            if (!bo && defs[i].type == NCZ_OPT_BOOL) bo = &defs[i];
        }
        if (!fl || !en || !bo) { fprintf(stderr, "selftest: option table lacks float/enum/bool\n"); return 1; }
        NSString *fv = fmt_float(fl->max), *ev = nil, *bv = !strcmp(bo->def, "true") ? @"false" : @"true";
        for (NSString *ch in [S(en->choices) componentsSeparatedByString:@","])
            if (![ch isEqualToString:S(en->def)]) { ev = ch; break; }
        [c set:fl to:fv]; [c set:en to:ev]; [c set:bo to:bv];
        [c set:en to:S(en->def)]; [c set:en to:ev]; /* default removes, value restores */
        NSString *why = [c validate], *err = nil;
        if (why) { fprintf(stderr, "selftest: %s\n", why.UTF8String); return 1; }
        if (![c save:p error:&err]) { fprintf(stderr, "selftest: save: %s\n", err.UTF8String); return 1; }
        BHConf *back = [BHConf new];
        [back load:p];
        NSString *text = [NSString stringWithContentsOfFile:p encoding:NSUTF8StringEncoding error:nil];
        if (back.values.count != 3 || ![[back value:fl] isEqualToString:fv] || ![[back value:en] isEqualToString:ev] ||
            ![[back value:bo] isEqualToString:bv] || ![text containsString:@"# kept comment"] ||
            ![text containsString:@"[other]\nx=1"] || ![text containsString:@"unknown-key=7"]) {
            fprintf(stderr, "selftest: round trip mismatch:\n%s", text.UTF8String);
            return 1;
        }
        /* Values the renderer refuses to start with are refused here too. */
        struct { const char *name, *value; BOOL ok; } cases[] = {
            { "mass", "0", NO }, { "mass", "abc", NO }, { "mass", "auto", YES }, { "mass", "4e9", YES },
            { "nebula", "3", NO }, { "nebula", "off", YES }, { "nebula", "1.5", YES },
        };
        for (size_t k = 0; k < sizeof cases / sizeof cases[0]; k++) {
            BHConf *s = [BHConf new];
            const ncz_opt_def *d = [s def:S(cases[k].name)];
            if (!d) continue; /* another saver's table */
            [s set:d to:S(cases[k].value)];
            BOOL ok = [s validate] == nil;
            if (ok != cases[k].ok) {
                fprintf(stderr, "selftest: %s=%s should be %s\n", cases[k].name, cases[k].value, cases[k].ok ? "accepted" : "refused");
                return 1;
            }
        }
        if (preset_selftest(p)) return 1;
        if (bh_idle_mac_selftest()) return 1;
        printf("settings selftest ok: %s=%s %s=%s %s=%s\n", fl->name, fv.UTF8String, en->name, ev.UTF8String, bo->name, bv.UTF8String);
        return 0;
    }
}
