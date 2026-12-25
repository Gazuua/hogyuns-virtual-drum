#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <mutex>
#include <optional>

/** 새 버전 알리기와 받기. GitHub 릴리스에 함께 올린 update.json(scripts/make-installer.ps1이 만든다)을 읽어
    지금보다 새 버전이 있는지 보고, 누르면 설치 파일을 받아 확인한 뒤 조용히 설치하게 한다.
    설치 파일로 깐 앱에서만 켠다 (직접 빌드한 앱은 저장소의 킷과 섞이므로 건드리지 않는다). */
namespace updates
{

struct Package
{
    juce::String file, sha256;
    juce::int64 size = 0;

    bool isValid() const;
};

struct Release
{
    juce::String version;
    juce::StringArray notes;    // 바뀐 점 (한 줄에 하나)
    juce::String sounds;        // 이 버전이 쓰는 소리 묶음의 이름표
    Package full, small;        // small은 소리를 뺀 것. 가진 소리가 같을 때만 쓴다

    /** 가진 소리 묶음이 sounds와 같으면 작은 것, 아니면 전체. */
    const Package& packageFor (const juce::String& installedSounds) const;
};

/** update.json을 읽는다. 버전이나 파일 이름, 크기, 해시가 꼴에 맞지 않으면 비어 있다. */
std::optional<Release> parse (const juce::String& json);

/** "0.10.0"이 "0.9.1"보다 크다. a가 크면 양수, 같으면 0. */
int compareVersions (const juce::String& a, const juce::String& b);

/** 받을 곳. 환경 변수 HVD_UPDATE_FEED로 바꿀 수 있지만 이 PC 안(127.0.0.1)만 받는다 (업데이트를 시험할 때). */
juce::String feedAddress();

/** 설치 파일로 깐 폴더인지 (제거 프로그램이 옆에 있다). */
bool isInstalledCopy (const juce::File& appFolder);

/** 그 폴더에 깔린 소리 묶음의 이름표. 없으면 빈 글. */
juce::String installedSounds (const juce::File& appFolder);

} // namespace updates

//==============================================================================
/** 확인과 받기는 다른 스레드에서 한다. 나머지 함수는 화면 스레드에서만 부른다. */
class Updater final : private juce::Thread
{
public:
    enum class Step
    {
        off,            // 설치한 앱이 아니다
        idle,           // 아직 확인하지 않았다
        checking,
        upToDate,
        available,      // 새 버전이 있다
        downloading,
        downloaded,     // 받아서 확인까지 했다. 설치만 남았다
        failed
    };

    struct Status
    {
        Step step = Step::off;
        juce::String version;         // 새 버전
        juce::StringArray notes;
        juce::int64 size = 0, done = 0;
        juce::String problem;         // failed일 때 까닭

        bool hasNewVersion() const noexcept    { return version.isNotEmpty(); }
    };

    struct Options
    {
        juce::String currentVersion;
        juce::File appFolder;
        juce::File downloadFolder;    // 받은 설치 파일을 두는 곳. 켤 때마다 비운다
        juce::String feed;
    };

    Updater();
    ~Updater() override;

    void enable (const Options& options);
    bool isEnabled() const noexcept    { return enabled; }

    void check();
    void download();
    void cancel();

    Status getStatus() const;

    /** 받아 둔 설치 파일을 띄운다. 띄웠으면 앱을 바로 끝내야 한다 (설치 파일이 앱이 꺼지기를 기다린다). */
    bool launchInstaller();

    /** 화면 찍기와 검사용: 이 상태인 것처럼 보인다. */
    void preview (const Status& status);

private:
    enum class Work { check, download };

    void run() override;
    void runCheck();
    void runDownload();
    void begin (Work work, Step step);
    void set (const Status& status);
    void fail (const juce::String& problem);

    /** 주소를 열어 consume에 조각씩 넘긴다. 못 받았으면 까닭을 돌려준다. */
    juce::String fetch (const juce::String& address, juce::int64 limit, const std::function<bool (const char*, int)>& consume);

    bool enabled = false;
    Options options;
    Work work = Work::check;

    mutable std::mutex mutex;                        // 아래 셋을 지킨다
    Status status;
    std::optional<updates::Release> release;
    juce::WebInputStream* connection = nullptr;      // 멈출 때 끊을 연결

    juce::File installer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Updater)
};
