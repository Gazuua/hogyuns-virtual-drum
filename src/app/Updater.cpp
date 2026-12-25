#include "Updater.h"

#include <juce_cryptography/juce_cryptography.h>

#include "Text.h"

namespace updates
{

namespace
{

constexpr const char* officialFeed = "https://github.com/Gazuua/hogyuns-virtual-drum/releases/";
constexpr juce::int64 maxPackageSize = 2'000'000'000;

bool isVersion (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text, ".", {});

    if (parts.size() != 3)
        return false;

    for (const auto& part : parts)
        if (part.isEmpty() || part.length() > 5 || ! part.containsOnly ("0123456789"))
            return false;

    return true;
}

Package packageFrom (const juce::var& value)
{
    Package package;
    package.file = value["file"].toString();
    package.sha256 = value["sha256"].toString().toLowerCase();
    package.size = static_cast<juce::int64> (value["size"]);
    return package;
}

} // namespace

bool Package::isValid() const
{
    // 이름은 주소와 내려받을 파일 이름에 그대로 쓴다. 폴더를 벗어나는 글자는 받지 않는다.
    return file.startsWith ("HogyunsVirtualDrum-") && file.endsWith (".exe")
        && file.containsOnly ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-") && ! file.contains ("..")
        && sha256.length() == 64 && sha256.containsOnly ("0123456789abcdef")
        && size > 0 && size <= maxPackageSize;
}

const Package& Release::packageFor (const juce::String& installed) const
{
    return small.isValid() && sounds.isNotEmpty() && sounds == installed ? small : full;
}

std::optional<Release> parse (const juce::String& json)
{
    juce::var parsed;

    if (juce::JSON::parse (json, parsed).failed() || ! parsed.isObject())
        return {};

    Release release;
    release.version = parsed["version"].toString();
    release.sounds = parsed["sounds"].toString();
    release.full = packageFrom (parsed["full"]);
    release.small = packageFrom (parsed["small"]);

    if (const auto* notes = parsed["notes"].getArray())
        for (const auto& note : *notes)
            if (const auto text = note.toString().trim(); text.isNotEmpty())
                release.notes.add (text);

    if (! isVersion (release.version) || ! release.full.isValid())
        return {};

    return release;
}

int compareVersions (const juce::String& a, const juce::String& b)
{
    const auto left = juce::StringArray::fromTokens (a, ".", {}), right = juce::StringArray::fromTokens (b, ".", {});

    for (int i = 0; i < juce::jmax (left.size(), right.size()); ++i)
        if (const auto difference = left[i].getIntValue() - right[i].getIntValue(); difference != 0)
            return difference;

    return 0;
}

juce::String feedAddress()
{
    const auto wanted = juce::SystemStats::getEnvironmentVariable ("HVD_UPDATE_FEED", {});

    return wanted.startsWith ("http://127.0.0.1:") && wanted.endsWithChar ('/') && ! wanted.containsChar ('@') ? wanted : juce::String (officialFeed);
}

bool isInstalledCopy (const juce::File& appFolder)
{
    return appFolder.getChildFile ("unins000.exe").existsAsFile() && installedSounds (appFolder).isNotEmpty();
}

juce::String installedSounds (const juce::File& appFolder)
{
    return appFolder.getChildFile ("kits").getChildFile ("sounds.id").loadFileAsString().trim();
}

} // namespace updates

//==============================================================================
Updater::Updater() : juce::Thread ("updater") {}

Updater::~Updater()
{
    cancel();
    stopThread (5000);
}

void Updater::enable (const Options& newOptions)
{
    options = newOptions;
    enabled = true;
    options.downloadFolder.deleteRecursively();    // 지난번에 받아 쓴 설치 파일

    const std::scoped_lock lock (mutex);
    status.step = Step::idle;
}

Updater::Status Updater::getStatus() const
{
    const std::scoped_lock lock (mutex);
    return status;
}

void Updater::set (const Status& newStatus)
{
    const std::scoped_lock lock (mutex);
    status = newStatus;
}

void Updater::preview (const Status& newStatus)
{
    set (newStatus);
}

void Updater::fail (const juce::String& problem)
{
    const std::scoped_lock lock (mutex);
    status.step = Step::failed;
    status.done = 0;
    status.problem = problem;
}

void Updater::check()
{
    begin (Work::check, Step::checking);
}

void Updater::download()
{
    if (getStatus().hasNewVersion())
        begin (Work::download, Step::downloading);
}

void Updater::begin (Work newWork, Step step)
{
    if (! enabled || isThreadRunning())
        return;

    work = newWork;

    {
        const std::scoped_lock lock (mutex);
        status.step = step;
        status.done = 0;
        status.problem = {};
    }

    startThread (juce::Thread::Priority::low);
}

void Updater::cancel()
{
    signalThreadShouldExit();

    const std::scoped_lock lock (mutex);

    if (connection != nullptr)
        connection->cancel();
}

void Updater::run()
{
    if (work == Work::check)
        runCheck();
    else
        runDownload();
}

juce::String Updater::fetch (const juce::String& address, juce::int64 limit, const std::function<bool (const char*, int)>& consume)
{
    juce::WebInputStream stream (juce::URL (address), false);
    stream.withConnectionTimeout (15000).withNumRedirectsToFollow (5);

    {
        const std::scoped_lock lock (mutex);
        connection = &stream;
    }

    const juce::ScopeGuard forget { [this]
    {
        const std::scoped_lock lock (mutex);
        connection = nullptr;
    } };

    if (threadShouldExit() || ! stream.connect (nullptr))
        return ko ("인터넷에 연결하지 못함");

    if (stream.getStatusCode() != 200)
        return ko ("서버가 답하지 않음 (") + juce::String (stream.getStatusCode()) + ")";

    juce::HeapBlock<char> buffer (65536);
    juce::int64 total = 0;

    while (! threadShouldExit())
    {
        const auto read = stream.read (buffer, 65536);

        if (read <= 0)
            return {};

        total += read;

        if (total > limit)
            return ko ("받은 파일이 알려진 것과 다름");

        if (! consume (buffer, read))
            return ko ("파일을 쓰지 못함 (디스크 공간 확인)");
    }

    return ko ("멈춤");
}

void Updater::runCheck()
{
    juce::MemoryOutputStream text;
    const auto problem = fetch (options.feed + "latest/download/update.json", 200'000,
                                [&text] (const char* data, int size) { return text.write (data, static_cast<std::size_t> (size)); });

    if (problem.isNotEmpty())
        return fail (problem);

    const auto found = updates::parse (text.toUTF8());

    if (! found.has_value())
        return fail (ko ("새 버전 정보를 읽지 못함"));

    const std::scoped_lock lock (mutex);
    release = found;
    status = {};
    status.step = Step::upToDate;

    if (updates::compareVersions (found->version, options.currentVersion) > 0)
    {
        status.step = Step::available;
        status.version = found->version;
        status.notes = found->notes;
        status.size = found->packageFor (updates::installedSounds (options.appFolder)).size;
    }
}

void Updater::runDownload()
{
    updates::Package package;
    juce::String version;

    {
        const std::scoped_lock lock (mutex);

        if (! release.has_value())
            return;

        package = release->packageFor (updates::installedSounds (options.appFolder));
        version = release->version;
    }

    options.downloadFolder.createDirectory();

    if (options.downloadFolder.getBytesFreeOnVolume() < package.size + 50'000'000)
        return fail (ko ("디스크 공간이 모자람"));

    const auto partial = options.downloadFolder.getChildFile (package.file + ".part");
    partial.deleteFile();
    juce::String problem;

    {
        juce::FileOutputStream output (partial);

        if (output.failedToOpen())
            return fail (ko ("파일을 쓰지 못함"));

        problem = fetch (options.feed + "download/v" + version + "/" + package.file, package.size, [&] (const char* data, int size)
        {
            const auto written = output.write (data, static_cast<std::size_t> (size));
            const std::scoped_lock lock (mutex);
            status.done += size;
            return written;
        });

        output.flush();

        if (problem.isEmpty() && output.getStatus().failed())
            problem = ko ("파일을 쓰지 못함 (디스크 공간 확인)");
    }

    // 멈춘 것은 잘못된 것이 아니다. 다시 [업데이트]를 누를 수 있는 모습으로 돌아간다.
    if (threadShouldExit())
    {
        partial.deleteFile();
        const std::scoped_lock lock (mutex);
        status.step = Step::available;
        status.done = 0;
        return;
    }

    if (problem.isEmpty() && (partial.getSize() != package.size || juce::SHA256 (partial).toHexString() != package.sha256))
        problem = ko ("받은 파일이 온전하지 않음");

    installer = options.downloadFolder.getChildFile (package.file);

    if (problem.isEmpty() && (! installer.deleteFile() || ! partial.moveFileTo (installer)))
        problem = ko ("파일을 쓰지 못함");

    if (problem.isNotEmpty())
    {
        partial.deleteFile();
        return fail (problem);
    }

    const std::scoped_lock lock (mutex);
    status.step = Step::downloaded;
}

bool Updater::launchInstaller()
{
    if (getStatus().step != Step::downloaded || ! installer.existsAsFile())
        return false;

    // /UPDATE=1: 끝나면 앱을 다시 켠다 (installer/setup.iss). 진행 막대만 있는 작은 창이 잠깐 뜬다.
    const auto arguments = "/SILENT /SP- /NOCANCEL /NORESTART /UPDATE=1 /DIR=" + options.appFolder.getFullPathName().quoted()
                         + " /LOG=" + options.downloadFolder.getChildFile ("update.log").getFullPathName().quoted();

    if (installer.startAsProcess (arguments))
        return true;

    fail (ko ("설치 파일을 열지 못함 (보안 프로그램이 막았을 수 있음)"));
    return false;
}
