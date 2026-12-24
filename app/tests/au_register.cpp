// Registers the built KS-32.component with this process only, so the checks can host it without
// installing it. It gets a subtype of its own (KsTt): an installed KS-32 (Ks32) is never picked instead.
#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>

#include <cstring>

const char* registerBuiltAudioUnit(const char* bundlePath);  // app_tests.cpp

// The identifier JUCE's Audio Unit host takes, or nullptr when the bundle does not load.
const char* registerBuiltAudioUnit(const char* bundlePath) {
    const auto url = CFURLCreateFromFileSystemRepresentation(
        nullptr, reinterpret_cast<const UInt8*>(bundlePath), static_cast<CFIndex>(std::strlen(bundlePath)), true);
    if (!url) return nullptr;
    const auto bundle = CFBundleCreate(nullptr, url);  // kept for the life of the process: its code runs
    CFRelease(url);
    if (!bundle || !CFBundleLoadExecutable(bundle)) return nullptr;
    const auto factory = reinterpret_cast<AudioComponentFactoryFunction>(
        CFBundleGetFunctionPointerForName(bundle, CFSTR("KS_32AUFactory")));
    if (!factory) return nullptr;
    const AudioComponentDescription desc{kAudioUnitType_MusicDevice, 'KsTt', 'Kemu', 0, 0};
    if (!AudioComponentRegister(&desc, CFSTR("KS-32 Emulator: KS-32"), 0x000700, factory)) return nullptr;
    return "AudioUnit:Synths/aumu,KsTt,Kemu";
}
