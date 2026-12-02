#include "DrumSeparator.h"

#include <process.h>    // _getpid

#include "Text.h"

namespace
{

constexpr int startSeconds = 240;    // 도구가 준비될 때까지 기다리는 시간 (처음에는 모델을 내려받는다)
constexpr int jobSeconds = 1200;
const char* const cancelledText = "cancelled";

/** 맡긴 일을 거둬들인다. 도구가 아직 안 받았으면 일감 파일이 지워지고, 이미 하고 있으면 .cancel을 보고 그만둔다. */
void withdraw (const juce::File& folder, const juce::String& name)
{
    if (! folder.isDirectory())
        return;

    folder.getChildFile (name + ".job").deleteFile();
    folder.getChildFile (name + ".cancel").replaceWithText ("cancel");
}

} // namespace

DrumSeparator::DrumSeparator (const juce::File& dataRoot)
    : python (dataRoot.getChildFile ("tools").getChildFile ("demucs-env").getChildFile ("Scripts").getChildFile ("python.exe")),
      script (dataRoot.getChildFile ("tools").getChildFile ("separate_drums.py"))
{
}

DrumSeparator::~DrumSeparator()
{
    stop();
}

bool DrumSeparator::isInstalled() const
{
    return python.existsAsFile() && script.existsAsFile();
}

juce::String DrumSeparator::getDevice() const
{
    const juce::ScopedLock scope (lock);
    return device;
}

juce::String DrumSeparator::lastLogLine (const juce::File& folder)
{
    // 도구는 파이썬 오류를 큐 폴더의 log.txt에 남긴다. 마지막 줄이 보통 까닭이다 (예: ModuleNotFoundError: ...).
    juce::StringArray lines;
    lines.addLines (folder.getChildFile ("log.txt").loadFileAsString());
    lines.removeEmptyStrings();
    return lines.isEmpty() ? juce::String() : lines[lines.size() - 1].trim().substring (0, 200);
}

juce::String DrumSeparator::start (Caller& caller)
{
    juce::File folder;

    for (;;)
    {
        {
            const juce::ScopedLock scope (lock);

            if (! starting)
            {
                if (ready && process.isRunning())
                    return {};

                if (caller.shouldStop())
                    return cancelledText;

                stopUnlocked();    // 스스로 끝난 도구가 있으면 그 큐 폴더를 치운다

                folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("hvd-separator-" + juce::String::toHexString (juce::Time::currentTimeMillis())
                                            + juce::String::toHexString (juce::Random::getSystemRandom().nextInt (0x10000)));
                folder.createDirectory();

                // --parent: 이 프로그램이 끝나면(죽어도) 도구도 하던 일을 마치고 끝난다.
                const juce::StringArray command { python.getFullPathName(), script.getFullPathName(), "--queue", folder.getFullPathName(),
                                                  "--parent", juce::String (_getpid()) };

                if (! process.start (command, 0))
                {
                    folder.deleteRecursively();
                    return ko ("드럼 분리 도구를 실행하지 못했습니다");
                }

                queue = folder;
                starting = true;
                break;
            }
        }

        // 다른 스레드가 띄우는 중이다. lock을 쥐지 않고 기다린다.
        if (caller.shouldStop())
            return cancelledText;

        caller.pause (100);
    }

    // 모델을 읽을 때까지 기다린다. 처음 쓸 때는 모델을 내려받느라 오래 걸릴 수 있다.
    const auto readyFile = folder.getChildFile ("ready");
    juce::String error;

    for (int i = 0; ! readyFile.existsAsFile(); ++i)
    {
        auto running = false;

        {
            const juce::ScopedLock scope (lock);
            running = queue == folder && process.isRunning();
        }

        if (! running || i >= startSeconds * 10)
        {
            error = ko ("드럼 분리 도구가 준비되지 않았습니다");
            break;
        }

        if (caller.shouldStop())
        {
            error = cancelledText;
            break;
        }

        caller.pause (100);
    }

    const juce::ScopedLock scope (lock);
    starting = false;

    if (error.isEmpty() && queue == folder)
    {
        device = readyFile.loadFileAsString().trim();    // "cuda" 또는 "cpu"
        ready = true;
        return {};
    }

    if (error.isEmpty())
        error = ko ("드럼 분리 도구가 준비되지 않았습니다");    // 기다리는 동안 누가 도구를 끝냈다

    // 켜지다 죽었으면 파이썬이 남긴 까닭을 붙인다.
    if (error != cancelledText)
        if (const auto reason = lastLogLine (folder); reason.isNotEmpty())
            error << ": " << reason;

    if (queue == folder)
        stopUnlocked();

    return error;
}

void DrumSeparator::stop()
{
    const juce::ScopedLock scope (lock);
    stopUnlocked();
}

void DrumSeparator::stopUnlocked()
{
    ready = false;

    if (queue != juce::File())
    {
        queue.getChildFile ("quit").replaceWithText ("quit");

        if (process.isRunning() && ! process.waitForProcessToFinish (1500))
            process.kill();

        queue.deleteRecursively();
        queue = juce::File();
    }
}

juce::String DrumSeparator::separate (const juce::File& input, const juce::File& drums, const juce::File& backing, Caller& caller)
{
    auto* request = new juce::DynamicObject();
    request->setProperty ("input", input.getFullPathName());
    request->setProperty ("drums", drums.getFullPathName());
    request->setProperty ("backing", backing.getFullPathName());
    const auto requestText = juce::JSON::toString (juce::var (request));
    const auto toolEnded = ko ("드럼 분리 도구가 중간에 끝났습니다");

    // 도구는 5분 동안 일이 없으면 스스로 끝난다. 그 순간과 겹쳐 일을 받지 못하고 끝났으면 다시 띄워 한 번 더 맡긴다.
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        if (auto error = start (caller); error.isNotEmpty())
            return error;

        juce::File folder;

        {
            const juce::ScopedLock scope (lock);
            folder = queue;
        }

        if (folder == juce::File())
            continue;

        // 다 쓴 뒤에 이름을 바꿔서, 도구가 쓰다 만 파일을 읽지 않게 한다. 도구는 이름 순서대로 하나씩 처리한다.
        const auto name = "job" + juce::String (jobCount.fetch_add (1) + 1).paddedLeft ('0', 6);
        const auto job = folder.getChildFile (name + ".job");
        const auto pending = folder.getChildFile (name + ".tmp");
        pending.replaceWithText (requestText);
        pending.moveFileTo (job);

        caller.setStage (ko ("드럼 분리 중"));
        const auto done = folder.getChildFile (name + ".done");
        const auto progressFile = folder.getChildFile (name + ".progress");
        auto taken = false;      // 도구가 이 일을 받아 갔다 (일감 파일이 없어졌다)
        auto retry = false;

        for (int i = 0; i < jobSeconds * 10; ++i)
        {
            if (done.existsAsFile())
            {
                const auto text = done.loadFileAsString().trim();
                done.deleteFile();
                progressFile.deleteFile();
                return text == "ok" ? juce::String() : ko ("드럼 분리 실패: ") + text;
            }

            if (caller.shouldStop())
            {
                withdraw (folder, name);
                return cancelledText;
            }

            if (i % 10 == 0)
            {
                auto ended = false;

                {
                    const juce::ScopedLock scope (lock);
                    ended = queue != folder || ! process.isRunning();
                }

                if (ended && ! done.existsAsFile())
                {
                    if (! taken)
                    {
                        job.deleteFile();
                        retry = true;
                        break;
                    }

                    const auto reason = lastLogLine (folder);
                    return reason.isNotEmpty() ? toolEnded + ": " + reason : toolEnded;
                }

                taken = taken || ! job.existsAsFile();
            }

            if (i % 5 == 0 && progressFile.existsAsFile())
                caller.setFraction (progressFile.loadFileAsString().getFloatValue());

            caller.pause (100);
        }

        if (! retry)
        {
            withdraw (folder, name);
            return ko ("드럼 분리가 너무 오래 걸립니다");
        }
    }

    return toolEnded;
}
