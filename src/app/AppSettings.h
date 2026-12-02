#pragma once

#include <juce_core/juce_core.h>

/** 프로그램 설정: %APPDATA%\HogyunsVirtualDrum\settings.json (고른 킷·키 배열, 전체 음량 등). 화면 스레드에서만 쓴다. */
class AppSettings
{
public:
    /** remember가 false이면 파일을 읽지도 쓰지도 않는다 (자체 검사와 도구 실행). file은 검사가 임시 파일을 줄 때만 준다. */
    explicit AppSettings (bool remember, const juce::File& file = getFile());

    static juce::File getFile();

    /** 파일이 있는데 읽지 못했는지(손으로 고치다 틀린 것 등). 그러면 기본값으로 켜고, 이번 실행에서는 그 파일을 덮어쓰지 않는다. */
    bool couldNotRead() const noexcept    { return readFailed; }

    juce::var get (const juce::Identifier& name, const juce::var& fallback) const;

    /** 값이 바뀌었으면 바로 파일에 쓴다. 미뤄 둔 값도 함께 적힌다. */
    void set (const juce::Identifier& name, const juce::var& value);

    /** 값을 바꾸기만 하고, 파일에는 saveIfPending()에서 쓴다 (슬라이더를 끄는 동안). */
    void setLater (const juce::Identifier& name, const juce::var& value);

    bool isPending() const noexcept       { return pending; }
    void saveIfPending();

private:
    void save();

    bool remember;
    juce::File file;
    bool readFailed = false;
    bool pending = false;
    juce::var settings;
};
