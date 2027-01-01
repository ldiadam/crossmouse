#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#include <stdio.h>
#include <string.h>
#include "updater.h"

bool cm_updater_check(bool service_mode, cm_update_info_t *out) {
    (void)service_mode;
    if (!out) return false;
    memset(out, 0, sizeof(*out));

    @autoreleasepool {
        NSURL *url = [NSURL URLWithString:@"https://api.github.com/repos/ldiadam/crossmouse/releases/latest"];
        NSMutableURLRequest *req = [NSMutableURLRequest requestWithURL:url
                                                           cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                       timeoutInterval:8.0];
        [req setValue:@"CrossMouse-Updater/1.0" forHTTPHeaderField:@"User-Agent"];
        [req setValue:@"application/vnd.github+json" forHTTPHeaderField:@"Accept"];

        dispatch_semaphore_t sem = dispatch_semaphore_create(0);
        __block NSData *respData = nil;
        __block NSInteger statusCode = 0;

        NSURLSessionDataTask *task = [[NSURLSession sharedSession]
            dataTaskWithRequest:req
              completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
                  if (!error && [response isKindOfClass:[NSHTTPURLResponse class]]) {
                      statusCode = ((NSHTTPURLResponse *)response).statusCode;
                      respData = data;
                  }
                  dispatch_semaphore_signal(sem);
              }];
        [task resume];
        dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(9 * NSEC_PER_SEC)));

        if (statusCode != 200 || !respData) {
            return false;
        }

        id obj = [NSJSONSerialization JSONObjectWithData:respData options:0 error:nil];
        if (![obj isKindOfClass:[NSDictionary class]]) {
            return false;
        }
        NSDictionary *dict = (NSDictionary *)obj;
        NSString *tag = dict[@"tag_name"];
        if (![tag isKindOfClass:[NSString class]] || tag.length == 0) {
            return false;
        }

        snprintf(out->tag_name, sizeof(out->tag_name), "%s", tag.UTF8String);
        const char *ver = (out->tag_name[0] == 'v' || out->tag_name[0] == 'V')
            ? out->tag_name + 1 : out->tag_name;
        snprintf(out->latest_version, sizeof(out->latest_version), "%s", ver);

        NSString *htmlUrl = dict[@"html_url"];
        if ([htmlUrl isKindOfClass:[NSString class]] && htmlUrl.length > 0) {
            snprintf(out->html_url, sizeof(out->html_url), "%s", htmlUrl.UTF8String);
        } else {
            snprintf(out->html_url, sizeof(out->html_url),
                     "https://github.com/%s/releases/latest", CM_GITHUB_REPO);
        }

        NSString *body = dict[@"body"];
        if ([body isKindOfClass:[NSString class]] && body.length > 0) {
            snprintf(out->changelog, sizeof(out->changelog), "%s", body.UTF8String);
        } else {
            snprintf(out->changelog, sizeof(out->changelog), "New version available on GitHub.");
        }

        NSArray *assets = dict[@"assets"];
        if ([assets isKindOfClass:[NSArray class]]) {
            for (id item in assets) {
                if (![item isKindOfClass:[NSDictionary class]]) continue;
                NSString *dl = item[@"browser_download_url"];
                if ([dl isKindOfClass:[NSString class]] && [dl containsString:@"CrossMouse-macOS.dmg"]) {
                    snprintf(out->download_url, sizeof(out->download_url), "%s", dl.UTF8String);
                    break;
                }
            }
        }

        out->has_update = (cm_version_compare(out->latest_version, CM_VERSION) > 0);
        return true;
    }
}

bool cm_updater_apply(const cm_update_info_t *info, bool service_mode) {
    (void)service_mode;
    if (!info) return false;

    @autoreleasepool {
        if (info->download_url[0]) {
            NSURL *dlUrl = [NSURL URLWithString:[NSString stringWithUTF8String:info->download_url]];
            if (dlUrl) {
                dispatch_semaphore_t sem = dispatch_semaphore_create(0);
                __block NSURL *savedUrl = nil;

                NSURLSessionDownloadTask *task = [[NSURLSession sharedSession]
                    downloadTaskWithURL:dlUrl
                      completionHandler:^(NSURL *location, NSURLResponse *response, NSError *error) {
                          (void)response;
                          if (!error && location) {
                              NSString *dlDir = [NSHomeDirectory() stringByAppendingPathComponent:@"Downloads"];
                              NSString *name = [NSString stringWithFormat:@"CrossMouse-%s.dmg",
                                                info->tag_name[0] ? info->tag_name : "latest"];
                              NSString *dstPath = [dlDir stringByAppendingPathComponent:name];
                              NSFileManager *fm = [NSFileManager defaultManager];
                              [fm removeItemAtPath:dstPath error:nil];
                              if ([fm moveItemAtPath:location.path toPath:dstPath error:nil]) {
                                  savedUrl = [NSURL fileURLWithPath:dstPath];
                              }
                          }
                          dispatch_semaphore_signal(sem);
                      }];
                [task resume];
                dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(30 * NSEC_PER_SEC)));

                if (savedUrl) {
                    [[NSWorkspace sharedWorkspace] openURL:savedUrl];
                    return true;
                }
            }
        }

        /* Fallback: open release page in browser */
        NSURL *page = [NSURL URLWithString:[NSString stringWithUTF8String:info->html_url]];
        if (page) {
            [[NSWorkspace sharedWorkspace] openURL:page];
        }
        return false;
    }
}

#endif /* __APPLE__ */
