#if defined(__APPLE__)

#include "lan_kvm/platform.hpp"

#import <AppKit/AppKit.h>

#include <atomic>
#include <array>
#include <thread>

namespace lan_kvm {

class MacClipboardPlatform final : public ClipboardPlatform {
public:
    ~MacClipboardPlatform() override { stop(); }

    bool start(ChangeHandler handler, std::string& error) override {
        handler_ = std::move(handler);
        last_change_ = [[NSPasteboard generalPasteboard] changeCount];
        running_.store(true);
        thread_ = std::thread([this] {
            @autoreleasepool {
                while (running_.load()) {
                    @autoreleasepool {
                        NSPasteboard* board = [NSPasteboard generalPasteboard];
                        NSInteger change = [board changeCount];
                        if (change != last_change_) {
                            last_change_ = change;
                            const std::array<ClipboardKind, 5> kinds = {
                                ClipboardKind::text, ClipboardKind::html, ClipboardKind::rtf,
                                ClipboardKind::png, ClipboardKind::file_list};
                            for (ClipboardKind kind : kinds) {
                                std::vector<uint8_t> data;
                                if (read(kind, data, error_) && handler_) handler_(kind, data);
                            }
                        }
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(80));
                }
            }
        });
        return true;
    }

    void stop() override {
        if (!running_.exchange(false)) return;
        if (thread_.joinable()) thread_.join();
    }

    bool read(ClipboardKind kind, std::vector<uint8_t>& data, std::string& error) override {
        NSPasteboard* board = [NSPasteboard generalPasteboard];
        NSData* raw = nil;
        if (kind == ClipboardKind::text) {
            raw = [[board stringForType:NSPasteboardTypeString] dataUsingEncoding:NSUTF8StringEncoding];
        } else if (kind == ClipboardKind::html) {
            raw = [board dataForType:NSPasteboardTypeHTML];
        } else if (kind == ClipboardKind::rtf) {
            raw = [board dataForType:NSPasteboardTypeRTF];
        } else if (kind == ClipboardKind::png) {
            raw = [board dataForType:NSPasteboardTypePNG];
        } else if (kind == ClipboardKind::file_list) {
            NSArray* urls = [board readObjectsForClasses:@[[NSURL class]] options:nil];
            NSMutableString* paths = [NSMutableString string];
            for (NSURL* url in urls) {
                if ([url isFileURL]) [paths appendFormat:@"%@\n", [url path]];
            }
            raw = [paths dataUsingEncoding:NSUTF8StringEncoding];
        }
        if (!raw) { error = "clipboard has no supported data"; return false; }
        const auto* bytes = static_cast<const uint8_t*>([raw bytes]);
        data.assign(bytes, bytes + [raw length]);
        return data.size() <= kMaxClipboardBytes;
    }

    bool write(ClipboardKind kind, const std::vector<uint8_t>& data, std::string& error) override {
        NSPasteboard* board = [NSPasteboard generalPasteboard];
        [board clearContents];
        NSData* raw = [NSData dataWithBytes:data.data() length:data.size()];
        if (kind == ClipboardKind::png) {
            if (![board setData:raw forType:NSPasteboardTypePNG]) { error = "could not write PNG clipboard"; return false; }
        } else if (kind == ClipboardKind::html) {
            if (![board setData:raw forType:NSPasteboardTypeHTML]) { error = "could not write HTML clipboard"; return false; }
        } else if (kind == ClipboardKind::rtf) {
            if (![board setData:raw forType:NSPasteboardTypeRTF]) { error = "could not write RTF clipboard"; return false; }
        } else if (kind == ClipboardKind::file_list) {
            NSString* paths = [[NSString alloc] initWithData:raw encoding:NSUTF8StringEncoding];
            NSMutableArray* urls = [NSMutableArray array];
            for (NSString* path in [paths componentsSeparatedByString:@"\n"]) {
                if (path.length > 0) [urls addObject:[NSURL fileURLWithPath:path]];
            }
            if (![board writeObjects:urls]) { error = "could not write file list clipboard"; return false; }
        } else {
            NSString* text = [[NSString alloc] initWithData:raw encoding:NSUTF8StringEncoding];
            if (!text || ![board setString:text forType:NSPasteboardTypeString]) { error = "could not write text clipboard"; return false; }
        }
        last_change_ = [board changeCount];
        return true;
    }

private:
    ChangeHandler handler_;
    std::atomic<bool> running_{false};
    std::thread thread_;
    NSInteger last_change_ = 0;
    std::string error_;
};

std::unique_ptr<ClipboardPlatform> create_clipboard_platform() { return std::make_unique<MacClipboardPlatform>(); }

} // namespace lan_kvm

#endif
