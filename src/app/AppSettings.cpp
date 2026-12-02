#include "AppSettings.h"

#include "Json.h"

AppSettings::AppSettings (bool rememberSettings, const juce::File& settingsFile)
    : remember (rememberSettings), file (settingsFile), settings (new juce::DynamicObject())
{
    // 읽지 못한 파일은 기본값으로 켜되 덮어쓰지 않는다. 고쳐서 다시 켜면 적어 둔 값이 그대로 읽힌다.
    // 빈 파일은 잃을 것이 없으니 새로 쓴다.
    if (remember && file.getSize() > 0 && ! json::loadJsonObject (file, settings))
        readFailed = true;
}

juce::File AppSettings::getFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("HogyunsVirtualDrum")
               .getChildFile ("settings.json");
}

juce::var AppSettings::get (const juce::Identifier& name, const juce::var& fallback) const
{
    const auto& value = settings[name];
    return value.isVoid() ? fallback : value;
}

void AppSettings::set (const juce::Identifier& name, const juce::var& value)
{
    if (auto* object = settings.getDynamicObject(); object != nullptr && object->getProperty (name) != value)
    {
        object->setProperty (name, value);
        save();
    }
}

void AppSettings::setLater (const juce::Identifier& name, const juce::var& value)
{
    if (auto* object = settings.getDynamicObject(); object != nullptr && object->getProperty (name) != value)
    {
        object->setProperty (name, value);
        pending = true;
    }
}

void AppSettings::saveIfPending()
{
    if (pending)
        save();
}

void AppSettings::save()
{
    pending = false;

    if (! remember || readFailed)
        return;

    // 쓰다가 끊겨도 반쯤 쓴 파일이 남지 않게 임시 파일에 쓴 뒤 바꿔치기한다.
    file.getParentDirectory().createDirectory();
    json::writeTextSafely (file, juce::JSON::toString (settings));
}
