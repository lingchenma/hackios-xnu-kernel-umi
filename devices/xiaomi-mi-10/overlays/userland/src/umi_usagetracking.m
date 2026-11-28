#import <Foundation/Foundation.h>
#import <objc/message.h>
#import <objc/runtime.h>

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*domains_imp_t)(id, SEL, NSArray *, void (^)(NSDictionary *, NSError *));
typedef void (*class_domains_imp_t)(id, SEL, NSArray *, void (^)(NSError *, NSDictionary *));
typedef void *(*alloc_msg_t)(Class, SEL);
typedef void *(*init_cat_msg_t)(void *, SEL, NSString *, NSArray *, NSString *);

static domains_imp_t orig_categories_for_domain_names;
static domains_imp_t orig_categories_for_domain_urls;
static class_domains_imp_t orig_category_for_domain_names;
static class_domains_imp_t orig_category_for_domain_urls;

static BOOL is_contextkit_unavailable(NSError *error)
{
    for (NSError *cur = error; cur != nil; cur = cur.userInfo[NSUnderlyingErrorKey]) {
        if ([cur.domain isEqualToString:@"com.apple.siri.context"]) {
            return YES;
        }
        if ([cur.domain isEqualToString:NSCocoaErrorDomain] && cur.code == 4099) {
            return YES;
        }
    }
    return NO;
}

static NSString *other_category_identifier(void)
{
    NSString *const *sym = (NSString *const *)dlsym(RTLD_DEFAULT, "CTCategoryIdentifierOther");
    return (sym != NULL && *sym != nil) ? *sym : @"DH1009";
}

static NSDictionary *build_other_categories(NSArray *items, BOOL isURL)
{
    Class ctCategory = objc_getClass("CTCategory");
    SEL allocSel = sel_registerName("alloc");
    SEL initSel = sel_registerName("initWithIdentifier:webDomains:bundleIdentifier:");
    if (ctCategory == Nil || ![ctCategory instancesRespondToSelector:initSel]) {
        return @{};
    }

    NSString *otherId = other_category_identifier();
    NSMutableDictionary *result = [NSMutableDictionary dictionaryWithCapacity:items.count];
    alloc_msg_t alloc_msg = (alloc_msg_t)objc_msgSend;
    init_cat_msg_t init_msg = (init_cat_msg_t)objc_msgSend;

    for (id item in items) {
        NSString *domain = nil;
        if (isURL && [item isKindOfClass:[NSURL class]]) {
            domain = [(NSURL *)item host] ?: [(NSURL *)item absoluteString];
        } else if ([item isKindOfClass:[NSString class]]) {
            domain = (NSString *)item;
        }
        if (domain.length == 0) {
            continue;
        }
        void *obj = alloc_msg(ctCategory, allocSel);
        id category = obj ? CFBridgingRelease(init_msg(obj, initSel, otherId, @[domain], nil)) : nil;
        if (category != nil) {
            result[item] = category;
        }
    }
    return result;
}

static NSDictionary *fallback_if_needed(NSArray *items, BOOL isURL, NSDictionary *categories, NSError *error, NSError **outError)
{
    if (error == nil || !is_contextkit_unavailable(error)) {
        *outError = error;
        return categories;
    }

    static BOOL logged = NO;
    if (!logged) {
        logged = YES;
        fprintf(stderr, "UMI UsageTracking: ContextKit unavailable (%s code=%ld); falling back to Other for %lu domains\n",
                error.domain.UTF8String ?: "", (long)error.code, (unsigned long)items.count);
    }
    *outError = nil;
    return build_other_categories(items, isURL);
}

static void hook_domains_instance(id self, SEL _cmd, NSArray *items, void (^handler)(NSDictionary *, NSError *),
                                  domains_imp_t orig, BOOL isURL)
{
    if (!orig) {
        if (handler) handler(@{}, nil);
        return;
    }
    NSArray *itemsCopy = [items copy];
    void (^handlerCopy)(NSDictionary *, NSError *) = [handler copy];
    orig(self, _cmd, items, ^(NSDictionary *categories, NSError *error) {
        NSError *finalError = nil;
        NSDictionary *finalCategories = fallback_if_needed(itemsCopy, isURL, categories, error, &finalError);
        if (handlerCopy) {
            handlerCopy(finalCategories, finalError);
        }
    });
}

static void hook_domains_class(id self, SEL _cmd, NSArray *items, void (^handler)(NSError *, NSDictionary *),
                               class_domains_imp_t orig, BOOL isURL)
{
    if (!orig) {
        if (handler) handler(nil, @{});
        return;
    }
    NSArray *itemsCopy = [items copy];
    void (^handlerCopy)(NSError *, NSDictionary *) = [handler copy];
    orig(self, _cmd, items, ^(NSError *error, NSDictionary *categories) {
        NSError *finalError = nil;
        NSDictionary *finalCategories = fallback_if_needed(itemsCopy, isURL, categories, error, &finalError);
        if (handlerCopy) {
            handlerCopy(finalError, finalCategories);
        }
    });
}

static void umi_categories_for_domain_names(id self, SEL _cmd, NSArray *domains, void (^handler)(NSDictionary *, NSError *))
{
    hook_domains_instance(self, _cmd, domains, handler, orig_categories_for_domain_names, NO);
}

static void umi_categories_for_domain_urls(id self, SEL _cmd, NSArray *urls, void (^handler)(NSDictionary *, NSError *))
{
    hook_domains_instance(self, _cmd, urls, handler, orig_categories_for_domain_urls, YES);
}

static void umi_category_for_domain_names(id self, SEL _cmd, NSArray *domains, void (^handler)(NSError *, NSDictionary *))
{
    hook_domains_class(self, _cmd, domains, handler, orig_category_for_domain_names, NO);
}

static void umi_category_for_domain_urls(id self, SEL _cmd, NSArray *urls, void (^handler)(NSError *, NSDictionary *))
{
    hook_domains_class(self, _cmd, urls, handler, orig_category_for_domain_urls, YES);
}

static BOOL install_hook(Class cls, const char *selName, IMP replacement, IMP *outOrig)
{
    if (cls == Nil) return NO;
    Method m = class_getInstanceMethod(cls, sel_registerName(selName));
    if (m == NULL) return NO;
    const char *enc = method_getTypeEncoding(m);
    if (enc == NULL || enc[0] != 'v' || method_getNumberOfArguments(m) != 4) return NO;
    *outOrig = method_getImplementation(m);
    method_setImplementation(m, replacement);
    return YES;
}

__attribute__((constructor))
static void install_usagetracking_fallback(void)
{
    if (strcmp(getprogname(), "UsageTrackingAgent") != 0) {
        return;
    }

    dlopen("/System/Library/PrivateFrameworks/Categories.framework/Categories", RTLD_LAZY);

    Class ctCategories = objc_getClass("CTCategories");
    Class ctCategory = objc_getClass("CTCategory");
    Class ctCategoryMeta = ctCategory ? object_getClass(ctCategory) : Nil;

    int installed = 0;
    installed += install_hook(ctCategories, "categoriesForDomainNames:completionHandler:",
                              (IMP)umi_categories_for_domain_names, (IMP *)&orig_categories_for_domain_names);
    installed += install_hook(ctCategories, "categoriesForDomainURLs:completionHandler:",
                              (IMP)umi_categories_for_domain_urls, (IMP *)&orig_categories_for_domain_urls);
    installed += install_hook(ctCategoryMeta, "categoryForDomainNames:withCompletionHandler:",
                              (IMP)umi_category_for_domain_names, (IMP *)&orig_category_for_domain_names);
    installed += install_hook(ctCategoryMeta, "categoryForDomainURLs:withCompletionHandler:",
                              (IMP)umi_category_for_domain_urls, (IMP *)&orig_category_for_domain_urls);

    fprintf(stderr, "UMI UsageTracking: installed %d ContextKit fallback hooks\n", installed);
}
