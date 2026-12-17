#import <AVKit/AVKit.h>
#import <AVFoundation/AVFoundation.h>
#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

@interface PlayerDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property(strong) NSWindow *window;
@property(strong) AVPlayerView *view;
@end

@implementation PlayerDelegate
- (void)applicationWillFinishLaunching:(NSNotification *)notification {
    NSMenu *menu = [NSMenu new];
    for (NSString *title in @[@"Iris Player", @"文件", @"窗口"]) {
        NSMenuItem *item = [menu addItemWithTitle:title action:nil keyEquivalent:@""];
        item.submenu = [[NSMenu alloc] initWithTitle:title];
    }
    [[menu itemAtIndex:0].submenu addItemWithTitle:@"退出 Iris Player" action:@selector(terminate:) keyEquivalent:@"q"];
    [[menu itemAtIndex:1].submenu addItemWithTitle:@"打开视频…" action:@selector(choose:) keyEquivalent:@"o"].target = self;
    [[menu itemAtIndex:2].submenu addItemWithTitle:@"关闭" action:@selector(performClose:) keyEquivalent:@"w"];
    NSApp.mainMenu = menu;
    NSRect frame = NSMakeRect(0, 0, 960, 540);
    self.window = [[NSWindow alloc] initWithContentRect:frame styleMask:
        NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable |
        NSWindowStyleMaskMiniaturizable backing:NSBackingStoreBuffered defer:NO];
    self.window.releasedWhenClosed = NO;
    self.window.delegate = self;
    self.window.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
    self.view = [[AVPlayerView alloc] initWithFrame:frame];
    self.view.controlsStyle = AVPlayerViewControlsStyleFloating;
    self.view.showsFullScreenToggleButton = YES;
    self.window.contentView = self.view;
    [self.window center];
}
- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    if (!self.view.player) [self choose:nil];
}
- (void)choose:(id)sender {
    NSOpenPanel *panel = NSOpenPanel.openPanel;
    panel.allowedContentTypes = @[UTTypeMovie];
    if ([panel runModal] == NSModalResponseOK) [self play:panel.URL];
    else if (!self.view.player) [NSApp terminate:nil];
}
- (void)play:(NSURL *)url {
    if (!url.isFileURL) return;
    [self.view.player pause];
    self.window.title = url.lastPathComponent;
    self.view.player = [AVPlayer playerWithURL:url];
    [self.window makeKeyAndOrderFront:nil];
    [self.view.player play];
}
- (void)application:(NSApplication *)app openURLs:(NSArray<NSURL *> *)urls {
    if (urls.firstObject) [self play:urls.firstObject];
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender { return YES; }
@end

int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        __attribute__((objc_precise_lifetime)) PlayerDelegate *delegate = [PlayerDelegate new];
        NSApp.delegate = delegate;
        [NSApp run];
    }
    return 0;
}
