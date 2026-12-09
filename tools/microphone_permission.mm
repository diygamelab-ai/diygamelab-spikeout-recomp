#include "microphone_permission.hpp"

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>

#include <atomic>

namespace tools {

MicrophonePermission request_microphone_permission() {
    switch ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio]) {
    case AVAuthorizationStatusAuthorized: return MicrophonePermission::granted;
    case AVAuthorizationStatusDenied:
    case AVAuthorizationStatusRestricted: return MicrophonePermission::denied;
    case AVAuthorizationStatusNotDetermined:
        // Standalone developer binaries have no usage description. The app
        // bundle supplies one so macOS can present its permission prompt.
        if (![[NSBundle mainBundle] objectForInfoDictionaryKey:@"NSMicrophoneUsageDescription"])
            return MicrophonePermission::granted;
        static std::atomic<bool> pending{false};
        if (!pending.exchange(true))
            [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL) { pending = false; }];
        return MicrophonePermission::pending;
    }
    return MicrophonePermission::denied;
}

} // namespace tools
