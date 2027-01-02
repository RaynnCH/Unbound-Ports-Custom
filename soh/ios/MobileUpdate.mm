#import <UIKit/UIKit.h>
#include "MobileUpdate.h"
#include "../soh/MobileRelease.h"

namespace {
// SDL owns the game window. Give setup dialogs priority and never interrupt a later play session.
void PresentUpdate(NSString* tag, int retries) {
    UIApplication* app = UIApplication.sharedApplication;
    UIViewController* presenter = nil;
    for (UIScene* scene in app.connectedScenes) {
        if (scene.activationState != UISceneActivationStateForegroundActive ||
            ![scene isKindOfClass:UIWindowScene.class]) continue;
        for (UIWindow* window in ((UIWindowScene*)scene).windows) {
            if (window.isKeyWindow) presenter = window.rootViewController;
        }
    }
    // SDL can also run in an application-delegate window with no scene manifest.
    if (!presenter && app.applicationState == UIApplicationStateActive &&
        [app.delegate respondsToSelector:@selector(window)]) {
        presenter = app.delegate.window.rootViewController;
    }
    if (!presenter.viewIfLoaded.window || presenter.presentedViewController || presenter.isBeingDismissed) {
        if (retries > 0) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{
                PresentUpdate(tag, retries - 1);
            });
        }
        return;
    }
#if TARGET_OS_TV
    NSString* instructions = @"On your computer, get the tvOS installer from github.com/linkzenic/Unbound-Ports/releases "
                              "and update Unbound using your usual sideloading tool.";
#else
    NSString* instructions = @"Download the iOS installer from the release page and update Unbound using your usual "
                              "sideloading tool.";
#endif
    UIAlertController* alert = [UIAlertController
        alertControllerWithTitle:@"Unbound update available"
                         message:[NSString stringWithFormat:@"Unbound %@ is available.\n\n%@", tag, instructions]
                  preferredStyle:UIAlertControllerStyleAlert];
#if !TARGET_OS_TV
    [alert addAction:[UIAlertAction actionWithTitle:@"View release" style:UIAlertActionStyleDefault
        handler:^(UIAlertAction* action) {
            NSString* page = [NSString stringWithFormat:@"%s/tag/%@", MobileRelease::Releases, tag];
            [app openURL:[NSURL URLWithString:page] options:@{} completionHandler:nil];
        }]];
#endif
    [alert addAction:[UIAlertAction actionWithTitle:@"Dismiss" style:UIAlertActionStyleCancel handler:nil]];
    [presenter presentViewController:alert animated:YES completion:nil];
}
} // namespace

void UnboundCheckForUpdate() {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSDictionary* info = NSBundle.mainBundle.infoDictionary;
        NSString* version = info[@"CFBundleShortVersionString"];
        NSString* channel = info[@"UnboundChannel"];
        if (!version.length || !channel) return;
        if (channel.length) version = [version stringByAppendingFormat:@"-%@", channel];
        NSURL* source = [NSURL URLWithString:[NSString stringWithUTF8String:MobileRelease::Feed]];
        NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:source];
        request.timeoutInterval = 10;
        [request setValue:@"Unbound-Mobile" forHTTPHeaderField:@"User-Agent"];
        auto task = [NSURLSession.sharedSession downloadTaskWithRequest:request
            completionHandler:^(NSURL* file, NSURLResponse* response, NSError* error) {
                if (error || !file || ![response isKindOfClass:NSHTTPURLResponse.class] ||
                    ((NSHTTPURLResponse*)response).statusCode != 200) return;
                NSNumber* size = nil;
                if (![file getResourceValue:&size forKey:NSURLFileSizeKey error:nil] ||
                    !size || size.unsignedLongLongValue > MobileRelease::MaxMetadata) return;
                NSData* data = [NSData dataWithContentsOfURL:file];
                if (!data.length) return;
#if TARGET_OS_TV
                constexpr auto platform = MobileRelease::Platform::TVOS;
#else
                constexpr auto platform = MobileRelease::Platform::IOS;
#endif
                auto update = MobileRelease::Find({ static_cast<const char*>(data.bytes), data.length },
                                                  version.UTF8String, platform);
                if (update) {
                    NSString* tag = [NSString stringWithUTF8String:update->tag.c_str()];
                    dispatch_async(dispatch_get_main_queue(), ^{ PresentUpdate(tag, 10); });
                }
            }];
        [task resume];
    });
}
