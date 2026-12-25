#include "SelfTestChecks.h"

#include <juce_cryptography/juce_cryptography.h>

#include <functional>
#include <map>
#include <mutex>

#include "Text.h"
#include "Updater.h"

// 새 버전 확인과 받기 (Updater). 이 PC 안에 작은 서버를 띄워 실제로 받아 본다. 바깥에는 접속하지 않는다.
namespace
{

/** GET에 정해 둔 내용을 돌려주는 서버. 큰 파일은 천천히 보내 중간에 멈춰 볼 수 있다. */
class SmallServer final : private juce::Thread
{
public:
    SmallServer() : juce::Thread ("update test server")
    {
        listening = listener.createListener (0, "127.0.0.1");
        startThread();
    }

    ~SmallServer() override
    {
        signalThreadShouldExit();
        listener.close();
        stopThread (3000);
    }

    bool isListening() const noexcept    { return listening; }
    juce::String getAddress() const      { return "http://127.0.0.1:" + juce::String (listener.getBoundPort()) + "/"; }

    void put (const juce::String& path, const juce::MemoryBlock& content)
    {
        const std::scoped_lock lock (mutex);
        files["/" + path] = content;
    }

    juce::StringArray takeRequests()
    {
        const std::scoped_lock lock (mutex);
        return std::exchange (requests, {});
    }

    std::atomic<int> pauseMs { 0 };    // 조각 사이에 쉬는 시간

private:
    void run() override
    {
        while (! threadShouldExit())
        {
            const std::unique_ptr<juce::StreamingSocket> client (listener.waitForNextConnection());

            if (client == nullptr)
                continue;

            juce::String request;
            char letter = 0;

            while (! request.endsWith ("\r\n\r\n") && request.length() < 8000 && client->waitUntilReady (true, 2000) == 1 && client->read (&letter, 1, true) == 1)
                request << juce::String::charToString (static_cast<juce::juce_wchar> (letter));

            const auto path = request.fromFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf (" ", false, false);
            juce::MemoryBlock content;
            auto found = false;

            {
                const std::scoped_lock lock (mutex);
                requests.add (path);

                if (const auto file = files.find (path); file != files.end())
                {
                    content = file->second;
                    found = true;
                }
            }

            const auto head = juce::String (found ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 Not Found") + "\r\nContent-Length: " + juce::String (content.getSize())
                            + "\r\nConnection: close\r\n\r\n";
            client->write (head.toRawUTF8(), static_cast<int> (head.getNumBytesAsUTF8()));

            for (std::size_t at = 0; at < content.getSize() && ! threadShouldExit();)
            {
                const auto size = juce::jmin (std::size_t { 50'000 }, content.getSize() - at);

                if (client->write (static_cast<const char*> (content.getData()) + at, static_cast<int> (size)) <= 0)
                    break;

                at += size;

                if (const auto pause = pauseMs.load(); pause > 0)
                    wait (pause);
            }
        }
    }

    juce::StreamingSocket listener;
    bool listening = false;
    std::mutex mutex;
    std::map<juce::String, juce::MemoryBlock> files;
    juce::StringArray requests;
};

juce::MemoryBlock noise (std::size_t size, int seed)
{
    juce::MemoryBlock block (size);
    juce::Random random (seed);
    random.fillBitsRandomly (block.getData(), size);
    return block;
}

juce::String describe (const juce::String& file, const juce::MemoryBlock& content)
{
    return R"({"file": ")" + file + R"(", "size": )" + juce::String (content.getSize()) + R"(, "sha256": ")" + juce::SHA256 (content).toHexString() + "\"}";
}

} // namespace

bool selftest::checkUpdates (const juce::File& temp, juce::String& report)
{
    using Step = Updater::Step;
    auto passed = true;
    const auto expect = [&] (bool condition, const juce::String& what)
    {
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
        passed = passed && condition;
    };

    report << "\n[updates]\n";

    // 1. 버전 견주기와 update.json 읽기
    expect (updates::compareVersions ("0.10.0", "0.9.9") > 0 && updates::compareVersions ("1.0.0", "1.0.0") == 0 && updates::compareVersions ("0.2.9", "0.3.0") < 0,
            "versions compare as numbers");

    const auto hash = juce::String::repeatedString ("ab", 32);
    const auto manifest = [&hash] (const juce::String& version, const juce::String& file)
    {
        return R"({"version": ")" + version + R"(", "sounds": "s1", "notes": ["a", " "], "full": {"file": ")" + file + R"(", "size": 10, "sha256": ")" + hash + "\"}}";
    };

    const auto good = updates::parse (manifest ("0.4.0", "HogyunsVirtualDrum-Setup-0.4.0.exe"));
    expect (good.has_value() && good->notes.size() == 1 && ! good->small.isValid() && &good->packageFor ("s1") == &good->full, "a release without a small package offers the full one");

    auto refused = true;

    for (const auto& bad : { manifest ("0.4", "HogyunsVirtualDrum-Setup-0.4.0.exe"), manifest ("0.4.x", "HogyunsVirtualDrum-Setup-0.4.0.exe"),
                             manifest ("../..", "HogyunsVirtualDrum-Setup-0.4.0.exe"), manifest ("0.4.0", "HogyunsVirtualDrum-/../evil.exe"),
                             manifest ("0.4.0", "HogyunsVirtualDrum-..exe"), manifest ("0.4.0", "other.exe"), manifest ("0.4.0", "HogyunsVirtualDrum-Setup.bat"),
                             juce::String ("not json"), juce::String ("[]"), juce::String() })
        refused = refused && ! updates::parse (bad).has_value();

    expect (refused, "malformed versions, file names and texts are refused");
    expect (updates::feedAddress().startsWith ("https://github.com/Gazuua/") || updates::feedAddress().startsWith ("http://127.0.0.1:"), "updates come from the project's own releases");

    // 2. 이 PC 안의 서버에서 받아 보기
    const auto app = temp.getChildFile ("installed app"), downloads = temp.getChildFile ("update downloads");
    app.getChildFile ("kits").createDirectory();
    expect (! updates::isInstalledCopy (app), "a folder without an uninstaller is not an installed copy");
    app.getChildFile ("unins000.exe").replaceWithText ("x");
    app.getChildFile ("kits").getChildFile ("sounds.id").replaceWithText ("s1\n");
    expect (updates::isInstalledCopy (app) && updates::installedSounds (app) == "s1", "an installed copy tells which sounds it has");

    SmallServer server;
    expect (server.isListening(), "the test server listens");

    const auto full = noise (900'000, 1), small = noise (300'000, 2);
    const juce::String fullName ("HogyunsVirtualDrum-Setup-9.0.0.exe"), smallName ("HogyunsVirtualDrum-Update-9.0.0.exe");
    const auto publish = [&] (const juce::String& version, const juce::String& sounds, const juce::MemoryBlock& smallContent)
    {
        const auto text = R"({"version": ")" + version + R"(", "sounds": ")" + sounds + R"(", "notes": ["one", "two"], "full": )" + describe (fullName, full)
                        + R"(, "small": )" + describe (smallName, small) + "}";
        server.put ("latest/download/update.json", juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()));
        server.put ("download/v9.0.0/" + fullName, full);
        server.put ("download/v9.0.0/" + smallName, smallContent);
    };

    const auto settle = [] (const Updater& updater)
    {
        for (int i = 0; i < 1000; ++i)
        {
            if (const auto status = updater.getStatus(); status.step != Step::checking && status.step != Step::downloading)
                return status;

            juce::Thread::sleep (10);
        }

        return updater.getStatus();
    };

    const auto again = [&settle] (Updater& updater, const std::function<void()>& start)
    {
        juce::Thread::sleep (30);    // 앞의 일을 하던 스레드가 끝나기를 기다린다
        start();
        return settle (updater);
    };

    downloads.createDirectory();
    downloads.getChildFile ("old.exe").replaceWithText ("x");

    Updater updater;
    updater.check();
    expect (updater.getStatus().step == Step::off, "an app that was not installed never asks for updates");
    updater.enable ({ "8.9.0", app, downloads, server.getAddress() });
    expect (updater.getStatus().step == Step::idle && ! downloads.exists(), "the last download is cleaned up at the start");

    updater.check();
    auto status = settle (updater);
    expect (status.step == Step::failed && status.problem.isNotEmpty() && ! status.hasNewVersion(), "a missing release is reported, not taken for an update");

    publish ("8.9.0", "s1", small);
    status = again (updater, [&] { updater.check(); });
    expect (status.step == Step::upToDate && ! status.hasNewVersion(), "the same version is not an update");

    publish ("9.0.0", "s1", small);
    status = again (updater, [&] { updater.check(); });
    expect (status.step == Step::available && status.version == "9.0.0" && status.notes.size() == 2 && status.size == 300'000, "a newer version is offered with its notes and the small size");

    server.takeRequests();
    status = again (updater, [&] { updater.download(); });
    juce::MemoryBlock received;
    downloads.getChildFile (smallName).loadFileAsData (received);
    expect (status.step == Step::downloaded && received == small && server.takeRequests() == juce::StringArray ("/download/v9.0.0/" + smallName),
            "with the same sounds only the small package is downloaded");

    // 받은 것이 알려진 것과 다르면 지우고 설치하지 않는다: 내용이 바뀜, 끝이 잘림, 더 김
    auto broken = small, cut = small, longer = small;
    static_cast<char*> (broken.getData())[1234] ^= 1;
    cut.setSize (200'000);
    longer.append ("more", 4);
    auto allRefused = true;

    for (const auto* content : { &broken, &cut, &longer })
    {
        downloads.deleteRecursively();
        publish ("9.0.0", "s1", *content);
        again (updater, [&] { updater.check(); });
        status = again (updater, [&] { updater.download(); });
        allRefused = allRefused && status.step == Step::failed && status.hasNewVersion() && downloads.getNumberOfChildFiles (juce::File::findFiles) == 0 && ! updater.launchInstaller();
    }

    expect (allRefused, "a changed, cut or longer file is thrown away and never started");

    // 소리가 바뀐 버전은 전체를 받는다. 받다가 멈추면 다시 누를 수 있다.
    publish ("9.0.0", "s2", small);
    server.pauseMs = 60;
    status = again (updater, [&] { updater.check(); });
    expect (status.size == 900'000, "with other sounds the full package is offered");
    juce::Thread::sleep (30);
    updater.download();

    for (int i = 0; i < 300 && updater.getStatus().done == 0; ++i)
        juce::Thread::sleep (5);

    const auto halfway = updater.getStatus();
    updater.cancel();
    status = settle (updater);
    expect (halfway.done > 0 && halfway.done < 900'000 && status.step == Step::available && downloads.getNumberOfChildFiles (juce::File::findFiles) == 0,
            "a download can be stopped halfway and offered again");

    server.pauseMs = 0;
    status = again (updater, [&] { updater.download(); });
    expect (status.step == Step::downloaded && status.done == 900'000 && downloads.getChildFile (fullName).getSize() == 900'000, "the full package is downloaded after that");

    downloads.deleteRecursively();
    app.deleteRecursively();
    return passed;
}
