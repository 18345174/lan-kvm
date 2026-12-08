#if defined(__APPLE__)

#import <AppKit/AppKit.h>

#include "lan_kvm/app_controller.hpp"

#include <memory>

using lan_kvm::AppController;
using lan_kvm::AppSettings;
using lan_kvm::AppState;
using lan_kvm::DiscoveredPeer;
using lan_kvm::SessionConfig;

NSString* ns_string(const std::string& value) {
    return [NSString stringWithUTF8String:value.c_str()] ?: @"";
}

std::string std_string(NSString* value) {
    return value ? std::string([value UTF8String] ?: "") : std::string{};
}

@interface LanKvmDesktop : NSObject <NSApplicationDelegate, NSWindowDelegate>
@end

@implementation LanKvmDesktop {
    NSStatusItem* status_item_;
    NSWindow* window_;
    NSTextField* device_name_;
    NSSecureTextField* secret_;
    NSTextField* peer_address_;
    NSTextField* port_;
    NSPopUpButton* role_;
    NSPopUpButton* peers_;
    NSButton* auto_discover_;
    NSButton* auto_connect_;
    NSButton* edge_switching_;
    NSButton* clipboard_sync_;
    NSTextField* status_;
    NSButton* connect_button_;
    NSButton* disconnect_button_;
    std::unique_ptr<AppController> controller_;
    std::vector<DiscoveredPeer> discovered_peers_;
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification {
    (void)notification;
    NSLog(@"LAN KVM: applicationDidFinishLaunching");
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    controller_ = std::make_unique<AppController>(AppSettings::load());
    [self buildStatusItem];
    [self buildWindow];
    NSLog(@"LAN KVM: settings window created: %@", window_);
    [self loadSettingsIntoControls];
    [self bindController];
    [self showWindow:nil];
    NSLog(@"LAN KVM: settings window shown");
    if (!controller_->settings().pairing_secret.empty()) {
        std::string error;
        if (!controller_->start(error)) [self setStatus:std::string("启动失败: ") + error state:AppState::error];
    }
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)application {
    (void)application;
    return NO;
}

- (void)buildStatusItem {
    status_item_ = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
    status_item_.button.title = @"LAN KVM";
    NSMenu* menu = [[NSMenu alloc] initWithTitle:@"LAN KVM"];
    [menu addItemWithTitle:@"打开设置" action:@selector(showWindow:) keyEquivalent:@"o"];
    [menu addItemWithTitle:@"连接" action:@selector(connect:) keyEquivalent:@"c"];
    [menu addItemWithTitle:@"断开" action:@selector(disconnect:) keyEquivalent:@"d"];
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItemWithTitle:@"退出" action:@selector(quit:) keyEquivalent:@"q"];
    status_item_.menu = menu;
}

- (NSTextField*)label:(NSString*)text frame:(NSRect)frame {
    NSTextField* label = [NSTextField labelWithString:text];
    label.frame = frame;
    return label;
}

- (void)buildWindow {
    window_ = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 520, 430)
                                           styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable)
                                             backing:NSBackingStoreBuffered defer:NO];
    window_.title = @"LAN KVM 设置";
    window_.delegate = self;
    [window_ center];
    NSView* content = window_.contentView;
    CGFloat y = 375;
    [content addSubview:[self label:@"控制角色" frame:NSMakeRect(28, y, 100, 24)]];
    role_ = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(150, y - 2, 310, 28) pullsDown:NO];
    [role_ addItemsWithTitles:@[@"Mac 控制端", @"Windows 目标端"]];
    [content addSubview:role_]; y -= 48;
    [content addSubview:[self label:@"设备名称" frame:NSMakeRect(28, y, 100, 24)]];
    device_name_ = [[NSTextField alloc] initWithFrame:NSMakeRect(150, y - 2, 310, 28)]; [content addSubview:device_name_]; y -= 48;
    [content addSubview:[self label:@"配对密钥" frame:NSMakeRect(28, y, 100, 24)]];
    secret_ = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(150, y - 2, 310, 28)]; [content addSubview:secret_]; y -= 48;
    [content addSubview:[self label:@"目标地址" frame:NSMakeRect(28, y, 100, 24)]];
    peer_address_ = [[NSTextField alloc] initWithFrame:NSMakeRect(150, y - 2, 205, 28)]; [content addSubview:peer_address_];
    peers_ = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(365, y - 2, 95, 28) pullsDown:NO]; peers_.target = self; peers_.action = @selector(peerSelected:); [content addSubview:peers_]; y -= 48;
    [content addSubview:[self label:@"TCP 端口" frame:NSMakeRect(28, y, 100, 24)]];
    port_ = [[NSTextField alloc] initWithFrame:NSMakeRect(150, y - 2, 100, 28)]; [content addSubview:port_]; y -= 42;
    auto_discover_ = [self checkbox:@"自动发现局域网设备" frame:NSMakeRect(150, y, 300, 24)]; [content addSubview:auto_discover_]; y -= 30;
    auto_connect_ = [self checkbox:@"发现后自动连接" frame:NSMakeRect(150, y, 300, 24)]; [content addSubview:auto_connect_]; y -= 30;
    edge_switching_ = [self checkbox:@"启用屏幕边缘切换" frame:NSMakeRect(150, y, 300, 24)]; [content addSubview:edge_switching_]; y -= 30;
    clipboard_sync_ = [self checkbox:@"同步系统剪贴板" frame:NSMakeRect(150, y, 300, 24)]; [content addSubview:clipboard_sync_]; y -= 40;
    status_ = [NSTextField labelWithString:@"未启动"]; status_.frame = NSMakeRect(28, y, 245, 24); [content addSubview:status_];
    connect_button_ = [[NSButton alloc] initWithFrame:NSMakeRect(285, y - 4, 95, 30)]; connect_button_.title = @"连接"; connect_button_.bezelStyle = NSBezelStyleRounded; connect_button_.target = self; connect_button_.action = @selector(connect:); [content addSubview:connect_button_];
    disconnect_button_ = [[NSButton alloc] initWithFrame:NSMakeRect(390, y - 4, 105, 30)]; disconnect_button_.title = @"断开连接"; disconnect_button_.bezelStyle = NSBezelStyleRounded; disconnect_button_.target = self; disconnect_button_.action = @selector(disconnect:); disconnect_button_.enabled = NO; [content addSubview:disconnect_button_];
}

- (NSButton*)checkbox:(NSString*)title frame:(NSRect)frame {
    NSButton* button = [NSButton checkboxWithTitle:title target:nil action:nil]; button.frame = frame; return button;
}

- (void)loadSettingsIntoControls {
    AppSettings settings = controller_->settings();
    device_name_.stringValue = ns_string(settings.device_name);
    secret_.stringValue = ns_string(settings.pairing_secret);
    peer_address_.stringValue = ns_string(settings.peer_address);
    port_.stringValue = [NSString stringWithFormat:@"%u", settings.port];
    [role_ selectItemAtIndex:settings.role == SessionConfig::Role::target ? 1 : 0];
    auto_discover_.state = settings.auto_discover ? NSControlStateValueOn : NSControlStateValueOff;
    auto_connect_.state = settings.auto_connect ? NSControlStateValueOn : NSControlStateValueOff;
    edge_switching_.state = settings.edge_switching ? NSControlStateValueOn : NSControlStateValueOff;
    clipboard_sync_.state = settings.clipboard_sync ? NSControlStateValueOn : NSControlStateValueOff;
}

- (void)bindController {
    LanKvmDesktop* weakSelf = self;
    controller_->set_state_handler([weakSelf](AppState state, const std::string& message) {
        // Copy callback data before dispatching. AppController invokes this
        // handler from worker threads and the reference is only valid for the
        // duration of the callback.
        const std::string message_copy = message;
        dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf setStatus:message_copy state:state]; });
    });
    controller_->set_peer_handler([weakSelf](const DiscoveredPeer& peer) {
        const DiscoveredPeer peer_copy = peer;
        dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf addPeer:peer_copy]; });
    });
}

- (void)setStatus:(const std::string&)message state:(AppState)state {
    status_.stringValue = ns_string(message);
    connect_button_.enabled = state != AppState::connected && state != AppState::connecting;
    disconnect_button_.enabled = state != AppState::stopped;
    // Keep the menu bar item static. On newer macOS releases the AppKit status
    // item proxy can be replaced while the menu bar is rebuilding; the window
    // status label is the authoritative connection indicator.
}

- (void)addPeer:(const DiscoveredPeer&)peer {
    discovered_peers_.push_back(peer);
    [peers_ addItemWithTitle:ns_string(peer.display_name + "  " + peer.address)];
}

- (void)peerSelected:(id)sender {
    (void)sender;
    NSInteger index = peers_.indexOfSelectedItem;
    if (index >= 0 && index < static_cast<NSInteger>(discovered_peers_.size())) peer_address_.stringValue = ns_string(discovered_peers_[index].address);
}

- (void)showWindow:(id)sender {
    (void)sender;
    if (!window_) [self buildWindow];
    [window_ setIsVisible:YES];
    [window_ makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    NSLog(@"LAN KVM: showWindow visible=%@", window_.isVisible ? @"YES" : @"NO");
}
- (void)connect:(id)sender {
    (void)sender;
    AppSettings settings = controller_->settings();
    settings.device_name = std_string(device_name_.stringValue);
    settings.pairing_secret = std_string(secret_.stringValue);
    settings.peer_address = std_string(peer_address_.stringValue);
    settings.port = static_cast<uint16_t>(port_.integerValue);
    settings.role = role_.indexOfSelectedItem == 1 ? SessionConfig::Role::target : SessionConfig::Role::controller;
    settings.auto_discover = auto_discover_.state == NSControlStateValueOn;
    settings.auto_connect = auto_connect_.state == NSControlStateValueOn;
    settings.edge_switching = edge_switching_.state == NSControlStateValueOn;
    settings.clipboard_sync = clipboard_sync_.state == NSControlStateValueOn;
    std::string error;
    if (!settings.save(error)) { [self setStatus:std::string("保存失败: ") + error state:AppState::error]; return; }
    if (settings.pairing_secret.empty()) { [self setStatus:std::string("请输入配对密钥") state:AppState::stopped]; return; }
    controller_->disconnect();
    controller_->apply_settings(settings);
    if (!controller_->start(error)) {
        [self setStatus:std::string("启动失败: ") + error state:AppState::error];
        return;
    }
    if (settings.role == SessionConfig::Role::controller && !settings.auto_connect) controller_->connect_now();
}
- (void)disconnect:(id)sender { (void)sender; controller_->disconnect(); }
- (void)quit:(id)sender { (void)sender; [NSApp terminate:nil]; }
- (void)windowWillClose:(NSNotification*)notification { (void)notification; }

@end

int main(int argc, const char* argv[]) {
    @autoreleasepool {
        NSApplication* application = [NSApplication sharedApplication];
        LanKvmDesktop* delegate = [[LanKvmDesktop alloc] init];
        application.delegate = delegate;
        [application run];
    }
    return 0;
}

#endif
