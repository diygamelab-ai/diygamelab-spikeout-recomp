#pragma once

namespace tools {

enum class MicrophonePermission { granted, pending, denied };

#ifdef __APPLE__
MicrophonePermission request_microphone_permission();
#endif

} // namespace tools
