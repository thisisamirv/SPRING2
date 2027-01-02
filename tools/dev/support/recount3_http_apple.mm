#ifdef __APPLE__

#include "recount3_http_apple.h"
#include "apple_http_result.h"

#import <Foundation/Foundation.h>

#include <cstddef>
#include <exception>
#include <stdexcept>
#include <string>
#include <utility>

@interface SpringRecount3Delegate : NSObject <NSURLSessionDataDelegate> {
@public
  spring::apple_http_result result;
  dispatch_semaphore_t done;
}
@end

@implementation SpringRecount3Delegate
- (void)URLSession:(NSURLSession *)session
                          task:(NSURLSessionTask *)task
    willPerformHTTPRedirection:(NSHTTPURLResponse *)response
                    newRequest:(NSURLRequest *)request
             completionHandler:
                 (void (^)(NSURLRequest *_Nullable))completionHandler {
  (void)session;
  (void)task;
  (void)response;
  (void)request;
  completionHandler(nil);
}
- (void)URLSession:(NSURLSession *)session
              dataTask:(NSURLSessionDataTask *)task
    didReceiveResponse:(NSURLResponse *)response
     completionHandler:
         (void (^)(NSURLSessionResponseDisposition))completionHandler {
  (void)session;
  (void)task;
  if (![response isKindOfClass:[NSHTTPURLResponse class]]) {
    try {
      result.error = "NSURLSession returned a non-HTTP response";
    } catch (...) {
      result.exception = std::current_exception();
    }
    completionHandler(NSURLSessionResponseCancel);
    return;
  }
  auto *http = (NSHTTPURLResponse *)response;
  result.status = static_cast<int>(http.statusCode);
  for (id key in http.allHeaderFields) {
    if ([key isKindOfClass:[NSString class]] &&
        [(NSString *)key caseInsensitiveCompare:@"Content-Encoding"] ==
            NSOrderedSame) {
      id value = http.allHeaderFields[key];
      if ([value isKindOfClass:[NSString class]] &&
          [(NSString *)value length] != 0 &&
          [(NSString *)value caseInsensitiveCompare:@"identity"] !=
              NSOrderedSame) {
        try {
          result.error = "Unsupported Snaptron Content-Encoding";
        } catch (...) {
          result.exception = std::current_exception();
        }
        completionHandler(NSURLSessionResponseCancel);
        return;
      }
    }
  }
  completionHandler(NSURLSessionResponseAllow);
}
- (void)URLSession:(NSURLSession *)session
          dataTask:(NSURLSessionDataTask *)task
    didReceiveData:(NSData *)data {
  (void)session;
  constexpr std::size_t limit = std::size_t{1024} * 1024U;
  if (data.length > limit - result.body.size()) {
    result.oversized = true;
    [task cancel];
    return;
  }
  try {
    result.body.append(static_cast<const char *>(data.bytes), data.length);
  } catch (...) {
    result.exception = std::current_exception();
    [task cancel];
  }
}
- (void)URLSession:(NSURLSession *)session
                    task:(NSURLSessionTask *)task
    didCompleteWithError:(NSError *_Nullable)taskError {
  (void)session;
  (void)task;
  try {
    if (taskError != nil && result.error.empty()) {
      const char *description = taskError.localizedDescription.UTF8String;
      result.error =
          description != nullptr ? description : "NSURLSession request failed";
    }
  } catch (...) {
    result.exception = std::current_exception();
  }
  dispatch_semaphore_signal(done);
}
@end

namespace recount3_http {
auto apple_request(const std::string &text) -> spring::apple_http_result {
  @autoreleasepool {
    NSString *const url_text = [NSString stringWithUTF8String:text.c_str()];
    NSURL *const url = url_text != nil ? [NSURL URLWithString:url_text] : nil;
    if (url == nil) {
      throw std::runtime_error("Cannot construct Snaptron URL");
    }
    SpringRecount3Delegate *const delegate =
        [[SpringRecount3Delegate alloc] init];
    if (delegate == nil) {
      throw std::runtime_error("Cannot create Snaptron request delegate");
    }
    delegate->done = dispatch_semaphore_create(0);
    if (delegate->done == nil) {
      throw std::runtime_error("Cannot create Snaptron request semaphore");
    }
    NSURLSessionConfiguration *const configuration =
        [NSURLSessionConfiguration ephemeralSessionConfiguration];
    if (configuration == nil) {
      throw std::runtime_error("Cannot create NSURLSession configuration");
    }
    constexpr int kRequestTimeoutSeconds = 30;
    configuration.timeoutIntervalForRequest = kRequestTimeoutSeconds;
    configuration.connectionProxyDictionary =
        @{@"HTTPEnable" : @0,
          @"HTTPSEnable" : @0};
    NSOperationQueue *const queue = [[NSOperationQueue alloc] init];
    if (queue == nil) {
      throw std::runtime_error("Cannot create NSURLSession delegate queue");
    }
    queue.maxConcurrentOperationCount = 1;
    NSURLSession *const session =
        [NSURLSession sessionWithConfiguration:configuration
                                      delegate:delegate
                                 delegateQueue:queue];
    if (session == nil) {
      throw std::runtime_error("Cannot create NSURLSession");
    }
    NSMutableURLRequest *const request =
        [NSMutableURLRequest requestWithURL:url];
    if (request == nil) {
      [session invalidateAndCancel];
      throw std::runtime_error("Cannot create Snaptron request");
    }
    [request setValue:@"identity" forHTTPHeaderField:@"Accept-Encoding"];
    NSURLSessionDataTask *const task = [session dataTaskWithRequest:request];
    if (task == nil) {
      [session invalidateAndCancel];
      throw std::runtime_error("Cannot create NSURLSession task");
    }
    [task resume];
    dispatch_semaphore_wait(delegate->done, DISPATCH_TIME_FOREVER);
    [session finishTasksAndInvalidate];
    return std::move(delegate->result);
  }
}
} // namespace recount3_http

#endif
