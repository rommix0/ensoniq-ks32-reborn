#include "AppSettings.h"

namespace {

// saveDelayMs: 0 saves on every change, -1 never.
juce::PropertiesFile::Options options(int saveDelayMs) {
    juce::PropertiesFile::Options o;
    o.storageFormat = juce::PropertiesFile::storeAsXML;
    o.millisecondsBeforeSaving = saveDelayMs;
    return o;
}

}  // namespace

AppSettings::AppSettings() : props_(folder().getChildFile("settings.xml"), options(-1)) {}

// Changes one value in the file as it is now. The file is shared (other instances, the editor), so
// saving the whole of props_ would put back old values of the others.
void AppSettings::set(const char* name, const juce::var& value) {
    props_.setValue(name, value);
    props_.setNeedsToBeSaved(false);  // not saved from here, nor by the destructor
    juce::PropertiesFile(props_.getFile(), options(0)).setValue(name, value);
}

juce::File AppSettings::folder() {
    const auto env = juce::SystemStats::getEnvironmentVariable("KS32_SETTINGS_DIR", {});
    return env.isNotEmpty() ? juce::File(env)
                            : juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                                  .getChildFile("KS-32");
}

juce::File AppSettings::romFolder() const {
    const auto path = props_.getValue("romFolder");
    return juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File();
}

void AppSettings::setRomFolder(const juce::File& dir) { set("romFolder", dir.getFullPathName()); }

juce::File AppSettings::memoryFile() const {
    const auto path = props_.getValue("memoryFile");
    return juce::File::isAbsolutePath(path) ? juce::File(path) : folder().getChildFile("ks32-memory.bin");
}

void AppSettings::setMemoryFile(const juce::File& file) { set("memoryFile", file.getFullPathName()); }

bool AppSettings::keysShown() const { return props_.getBoolValue("showKeys", true); }

void AppSettings::setKeysShown(bool shown) { set("showKeys", shown); }
