#import <Foundation/Foundation.h>
#include "soh/ModApi/ModStore/StoreHttp.h"

StoreHttpResult RomHackAppleDownload(const std::string& address, size_t limit) {
    @autoreleasepool {
        StoreHttpResult result;
        auto* url = [NSURL URLWithString:[NSString stringWithUTF8String:address.c_str()]];
        auto* request = [NSURLRequest requestWithURL:url cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                     timeoutInterval:60];
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        StoreHttpResult* out = &result;
        auto* task = [[NSURLSession sharedSession] downloadTaskWithRequest:request
            completionHandler:^(NSURL* file, NSURLResponse* response, NSError* error) {
                NSNumber* size = nil;
                [file getResourceValue:&size forKey:NSURLFileSizeKey error:nil];
                if (error || !file || ![response isKindOfClass:NSHTTPURLResponse.class] ||
                    [(NSHTTPURLResponse*)response statusCode] != 200 || !size || size.unsignedLongLongValue > limit) {
                    out->error = "Could not download the game patch.";
                } else {
                    NSData* data = [NSData dataWithContentsOfURL:file];
                    if (!data.length || data.length > limit) out->error = "Could not read the game patch.";
                    else {
                        auto bytes = static_cast<const char*>(data.bytes);
                        out->body.assign(bytes, bytes + data.length);
                    }
                }
                dispatch_semaphore_signal(done);
            }];
        [task resume];
        dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
        return result;
    }
}
