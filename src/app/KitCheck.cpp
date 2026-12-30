// 자체 검사의 한 부분 (장치 없이): 킷 재생과 읽기, 작은 킷 파일. 검사들이 함께 쓰는 사인파 WAV와 소리 파일 재기도 여기 있다.

#include "SelfTestChecks.h"

#include <filesystem>

#include "Documents.h"
#include "KitLoader.h"
#include "MainComponent.h"
#include "SampleCache.h"
#include "Text.h"

namespace selftest
{

/** 킷의 모든 패드를 장치 없이 직접 재생해 보고 약한 타격과 센 타격의 크기를 적는다. */
bool checkKitOffline (const juce::File& kitFile, juce::String& report)
{
    report << "\n[kit offline render]\n";

    auto loaded = loadKit (kitFile);

    if (loaded.kit == nullptr)
    {
        report << "FAILED: " << loaded.error << "\n";
        return false;
    }

    hvd::Engine engine;
    engine.prepare (48000.0);

    hvd::EngineCommand setKit;
    setKit.type = hvd::EngineCommand::Type::setKit;
    setKit.kit = loaded.kit.get();
    engine.postFromControl (setKit);

    constexpr int numFrames = 9600;    // 0.2초
    std::vector<float> left (numFrames), right (numFrames);
    auto ok = true;

    const auto playPeak = [&] (int pad, float velocity)
    {
        hvd::EngineCommand allOff;
        allOff.type = hvd::EngineCommand::Type::allSoundOff;
        engine.postFromControl (allOff);

        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        float* channels[] = { left.data(), right.data() };
        engine.render (channels, 2, numFrames);    // 앞 소리를 지운다

        hvd::EngineCommand hit;
        hit.pad = static_cast<std::uint16_t> (pad);
        hit.velocity = velocity;
        engine.postFromInput (hit);

        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        engine.render (channels, 2, numFrames);

        auto peak = 0.0f;

        for (int i = 0; i < numFrames; ++i)
            peak = std::max ({ peak, std::abs (left[static_cast<std::size_t> (i)]), std::abs (right[static_cast<std::size_t> (i)]) });

        return peak;
    };

    for (int pad = 0; pad < static_cast<int> (loaded.kit->pads.size()); ++pad)
    {
        const auto& settings = loaded.kit->pads[static_cast<std::size_t> (pad)];
        const auto name = juce::String (settings.id).paddedRight (' ', 14);

        // 믹서에서 음량을 0으로 내린 패드는 소리가 안 나는 것이 맞다. 사용자가 고친 값이라 실패로 치지 않는다.
        if (settings.volume <= 0.0f)
        {
            report << name << " skipped (volume 0)\n";
            continue;
        }

        const auto soft = playPeak (pad, 0.3f);
        const auto hard = playPeak (pad, 1.0f);
        const auto padOk = soft > 0.0f && (hard > soft || (settings.velocityCurve <= 0.0f && hard >= soft));    // 곡선 0이면 세기와 상관없이 같다
        ok = ok && padOk;

        report << name
               << " soft " << juce::String (juce::Decibels::gainToDecibels (soft), 1).paddedLeft (' ', 6) << " dB"
               << "   hard " << juce::String (juce::Decibels::gainToDecibels (hard), 1).paddedLeft (' ', 6) << " dB"
               << (padOk ? "" : "   FAILED") << "\n";
    }

    engine.detachKit();
    return ok;
}

namespace
{

/** 킷 화면에서 패드 하나의 소리를 다음 것으로 넘긴 것과 같은 킷 파일을 temp 폴더에 만든다.
    샘플 경로는 원래 킷 폴더 기준의 절대 경로로 바꾼다. 바꾼 패드의 id를 돌려준다. 바꿀 패드가 없으면 빈 문자열. */
juce::String writeKitWithOtherSound (const juce::File& kitFile, const juce::File& target)
{
    juce::var root;

    if (juce::JSON::parse (kitFile.loadFileAsString(), root).failed() || root["pads"].getArray() == nullptr)
        return {};

    const auto folder = kitFile.getParentDirectory();
    const auto absolute = [&folder] (const juce::var& list)
    {
        if (auto* files = list.getArray())
            for (auto& file : *files)
                file = folder.getChildFile (file.toString()).getFullPathName();
    };

    juce::String changed;

    for (auto& pad : *root["pads"].getArray())
    {
        auto* object = pad.getDynamicObject();
        const auto* sounds = pad["sounds"].getArray();

        // 스네어를 먼저 고른다 (소리가 많고 파일이 24개).
        if (object != nullptr && sounds != nullptr && sounds->size() >= 2 && changed.isEmpty() && pad["id"].toString() == "snare")
        {
            auto next = 0;

            for (int i = 0; i < sounds->size(); ++i)
                if ((*sounds)[i]["id"].toString() == pad["sound"].toString())
                    next = (i + 1) % sounds->size();

            object->setProperty ("sound", (*sounds)[next]["id"]);
            object->setProperty ("layers", juce::JSON::parse (juce::JSON::toString ((*sounds)[next]["layers"])));
            changed = pad["id"].toString();
        }

        absolute (pad["samples"]);

        if (const auto* layers = pad["layers"].getArray())
            for (const auto& layer : *layers)
                absolute (layer["samples"]);
    }

    if (changed.isNotEmpty())
        target.replaceWithText (juce::JSON::toString (root));

    return changed;
}

/** 두 킷이 같은 소리를 내는지: 패드, 레이어, 샘플 번호와 샘플 내용이 모두 같은지. */
bool sameKitContent (const hvd::Kit& a, const hvd::Kit& b)
{
    if (a.samples.size() != b.samples.size() || a.pads.size() != b.pads.size())
        return false;

    for (std::size_t i = 0; i < a.samples.size(); ++i)
    {
        const auto& x = *a.samples[i];
        const auto& y = *b.samples[i];

        if (x.sampleRate != y.sampleRate || x.left != y.left || x.right != y.right)
            return false;
    }

    for (std::size_t i = 0; i < a.pads.size(); ++i)
    {
        const auto& x = a.pads[i];
        const auto& y = b.pads[i];

        if (x.id != y.id || x.layers.size() != y.layers.size())
            return false;

        for (std::size_t j = 0; j < x.layers.size(); ++j)
            if (x.layers[j].upTo != y.layers[j].upTo || x.layers[j].nominal != y.layers[j].nominal || x.layers[j].samples != y.layers[j].samples)
                return false;
    }

    return true;
}

} // namespace

/** 킷을 읽는 데 걸리는 시간(처음, 같은 킷을 다시, 소리 하나를 바꾼 킷)과, 읽어 둔 샘플을 다시 써도 같은 킷이 되는지. */
bool checkKitLoading (const juce::File& kitFile, const juce::File& temp, juce::String& report)
{
    report << "\n[kit loading]\n";

    const auto timed = [] (const juce::File& file, KitLoadResult& result)
    {
        const auto start = juce::Time::getMillisecondCounterHiRes();
        result = loadKit (file);
        return juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - start);
    };

    const auto describe = [] (const KitLoadResult& result)
    {
        return juce::String (result.decodedFiles) + " decoded, " + juce::String (result.reusedFiles) + " reused";
    };

    const auto changedFile = temp.getChildFile ("changed-sound").getChildFile ("kit.json");
    changedFile.getParentDirectory().createDirectory();
    const auto changedPad = writeKitWithOtherSound (kitFile, changedFile);

    clearSampleCache();

    KitLoadResult first, again, changed;
    const auto firstMs = timed (kitFile, first);
    const auto againMs = timed (kitFile, again);
    const auto changedMs = changedPad.isNotEmpty() ? timed (changedFile, changed) : -1;

    auto ok = first.kit != nullptr && again.kit != nullptr && changed.kit != nullptr;

    report << "first " << firstMs << " ms (" << describe (first) << ")\n"
           << "same kit again " << againMs << " ms (" << describe (again) << ")\n"
           << "one sound changed (" << changedPad << ") " << changedMs << " ms (" << describe (changed) << ")\n";

    // 기본 킷의 샘플을 함께 쓰는 프리셋으로 바꾸기 (kit.json만 있는 킷). 기본 킷과 같은 소리인 "음량맞춤"이 먼저다.
    auto presets = kitFile.getParentDirectory().getParentDirectory().findChildFiles (juce::File::findDirectories, false, "*",
                                                                                     juce::File::FollowSymlinks::no);
    std::stable_partition (presets.begin(), presets.end(), [] (const juce::File& folder) { return folder.getFileName() == ko ("음량맞춤"); });

    for (const auto& folder : presets)
    {
        const auto presetFile = folder.getChildFile ("kit.json");

        if (folder == kitFile.getParentDirectory() || ! presetFile.loadFileAsString().contains ("../default/"))
            continue;

        KitLoadResult preset;
        const auto presetMs = timed (presetFile, preset);
        report << "preset that shares the default samples (" << folder.getFileName() << ") " << presetMs << " ms ("
               << describe (preset) << ")\n";
        ok = ok && preset.kit != nullptr;
        break;
    }

    if (! ok)
    {
        report << "FAILED: kit not loaded\n";
        return false;
    }

    // 다시 읽은 킷은 같은 샘플을 함께 쓴다. 소리를 바꾼 킷은 바뀐 패드의 파일만 새로 읽는다.
    auto shared = again.kit->samples.size() == first.kit->samples.size();

    for (std::size_t i = 0; shared && i < first.kit->samples.size(); ++i)
        shared = again.kit->samples[i] == first.kit->samples[i];

    ok = ok && shared && again.decodedFiles == 0 && again.reusedFiles == first.decodedFiles
      && changed.decodedFiles > 0 && changed.decodedFiles < first.decodedFiles && first.warnings == again.warnings;
    report << (shared ? "ok      " : "FAILED  ") << "the same kit read again shares the decoded samples\n";

    // 처음부터 디코드한 것과 내용이 같다.
    again = {};
    clearSampleCache();
    KitLoadResult fresh;
    timed (kitFile, fresh);
    const auto sameAsFresh = fresh.kit != nullptr && sameKitContent (*first.kit, *fresh.kit) && first.warnings == fresh.warnings
                          && first.memoryBytes == fresh.memoryBytes && first.totalSeconds == fresh.totalSeconds;
    report << (sameAsFresh ? "ok      " : "FAILED  ") << "kit from shared samples is the same as a fresh decode\n";

    first = {};
    fresh = {};
    clearSampleCache();
    timed (changedFile, fresh);
    const auto changedSame = fresh.kit != nullptr && sameKitContent (*changed.kit, *fresh.kit);
    report << (changedSame ? "ok      " : "FAILED  ") << "kit with a changed sound is the same as a fresh decode\n";

    changed = {};
    fresh = {};
    trimSampleCache();
    const auto stats = getSampleCacheStats();
    constexpr double megabyte = 1024.0 * 1024.0;
    report << "kept for later: " << stats.numSamples << " samples, " << juce::String (static_cast<double> (stats.unusedBytes) / megabyte, 1)
           << " MB not used by any kit (limit " << juce::roundToInt (static_cast<double> (sampleCacheUnusedBytes) / megabyte) << " MB)\n";

    return ok && sameAsFresh && changedSame && stats.unusedBytes <= sampleCacheUnusedBytes;
}

/** 440 Hz 사인파가 든 WAV 파일을 만든다. 크기는 levels의 값마다 secondsEach초씩 이어진다 (조용한 구간과 큰 구간이 있는 곡). */
bool writeSineWav (const juce::File& file, std::initializer_list<float> levels, double secondsEach, double sampleRate)
{
    const auto framesEach = juce::jmax (1, static_cast<int> (secondsEach * sampleRate));
    const auto frames = framesEach * static_cast<int> (levels.size());
    juce::AudioBuffer<float> buffer (2, frames);

    for (int i = 0; i < frames; ++i)
    {
        const auto value = levels.begin()[i / framesEach] * static_cast<float> (std::sin (6.283185307179586 * 440.0 * i / sampleRate));
        buffer.setSample (0, i, value);
        buffer.setSample (1, i, value);
    }

    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

    if (stream == nullptr)
        return false;

    juce::WavAudioFormat wav;
    const auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate)
                                                                                     .withNumChannels (2)
                                                                                     .withBitsPerSample (16));

    return writer != nullptr && writer->writeFromAudioSampleBuffer (buffer, 0, frames);
}

/** 크기가 고른(0.5) 사인파 WAV. */
bool writeSineWav (const juce::File& file, double seconds, double sampleRate)
{
    return writeSineWav (file, { 0.5f }, seconds, sampleRate);
}

/** 믹서에서 음량을 0으로 내렸거나 세기 곡선이 0인 패드가 있어도 킷 재생 검사가 실패하지 않는지 (사용자가 고칠 수 있는 값이다). */
bool checkQuietPads (const juce::File& temp, juce::String& report)
{
    const auto folder = temp.getChildFile ("quiet-kit");
    folder.createDirectory();
    writeSineWav (folder.getChildFile ("tone.wav"), 0.2, 48000.0);
    folder.getChildFile ("kit.json").replaceWithText (R"({"name": "quiet", "pads": [
        {"id": "kick", "name": "Kick", "volume": 0, "samples": ["tone.wav"]},
        {"id": "snare", "name": "Snare", "velocityCurve": 0, "samples": ["tone.wav"]}]})");

    juce::String details;
    const auto ok = checkKitOffline (folder.getChildFile ("kit.json"), details);
    report << (ok ? "ok      " : "FAILED  ") << "a pad turned down to 0 or with a flat velocity curve is not a failure\n";

    if (! ok)
        report << details;

    return ok;
}

/** 소리 파일의 길이(초)와 최대 크기를 잰다. 못 읽으면 길이가 0이다. */
std::pair<double, float> measureAudioFile (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples <= 0)
        return { 0.0, 0.0f };

    const auto frames = static_cast<int> (reader->lengthInSamples);
    juce::AudioBuffer<float> buffer (2, frames);
    reader->read (&buffer, 0, frames, 0, true, true);
    return { frames / reader->sampleRate, buffer.getMagnitude (0, frames) };
}

/** 작은 킷과 키 배열을 임시 폴더에 만들어 세션을 따로 열고, 사용자의 파일을 지키는 일들을 본다.
    - 읽지 못하는 킷은 고르지 않고, 읽지 못한 파일을 화면에서 고쳐도 예전 내용으로 덮지 않고, 킷을 다시 읽어도 키가 죽지 않는다.
    - 한 번에 많이 바꾸는 동작 바로 앞의 상태는 20초 규칙과 상관없이 백업으로 남는다. */
bool checkSmallKitFiles (const juce::File& temp, juce::String& report)
{
    report << "\n[unreadable kit and keymap]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto root = temp.getChildFile ("unreadable");
    const auto kitFolder = root.getChildFile ("kits").getChildFile ("default");
    const auto kitFile = kitFolder.getChildFile ("kit.json");
    const auto brokenKitFile = root.getChildFile ("kits").getChildFile ("broken").getChildFile ("kit.json");
    const auto keymapFile = root.getChildFile ("keymaps").getChildFile ("test.json");
    const auto brokenKeymapFile = root.getChildFile ("keymaps").getChildFile ("broken.json");

    const juce::String kitText (R"({"name": "small", "pads": [{"id": "kick", "name": "Kick", "samples": ["samples/kick.wav"]}]})");
    const juce::String brokenKitText (R"({"name": "broken", "pads": [)");
    const juce::String keymapText (R"({"name": "test", "tempo": 120, "bindings": [{"key": "Space", "pad": "kick", "velocity": 1.0}]})");
    const auto brokenKeymapText = keymapText.dropLastCharacters (1);
    const auto brokenOwnKitText = kitText.dropLastCharacters (1);

    kitFolder.getChildFile ("samples").createDirectory();
    brokenKitFile.getParentDirectory().createDirectory();
    keymapFile.getParentDirectory().createDirectory();
    expect (writeSineWav (kitFolder.getChildFile ("samples").getChildFile ("kick.wav"), 0.2, 48000.0)
                && kitFile.replaceWithText (kitText) && brokenKitFile.replaceWithText (brokenKitText) && keymapFile.replaceWithText (keymapText)
                && brokenKeymapFile.replaceWithText (brokenKeymapText),
            "a small kit and a keymap, and a broken one of each, are written");

    Session::Options options;
    options.dataRoot = root;
    options.keymapFile = keymapFile;
    options.rememberSettings = false;
    options.startKeyboard = false;
    options.backingsFolder = root.getChildFile ("backings");
    options.backupsFolder = root.getChildFile ("backups");

    Session session (options);
    expect (session.getKit() != nullptr && session.getMapping() != nullptr, "the small kit and the keymap are in use");

    // 1. 키 배열 파일이 밖에서 깨지면, 킷을 다시 읽어도 키가 살아 있고, 화면에서 고쳐도 그 파일을 덮지 않는다.
    keymapFile.replaceWithText (brokenKeymapText);
    session.reloadKeymap();
    session.reloadKit();
    const auto space = hvd::keyFromName ("Space");
    expect (space && session.getMapping() != nullptr && ! session.getMapping()->onPress[*space].empty(), "keys still play after the kit is read again");

    session.getKeymapDocument().setBindingProperty (0, "note", "edited after a failed read");
    session.markKeymapEdited();
    session.poll();
    expect (keymapFile.loadFileAsString() == brokenKeymapText, "an edit does not write over a keymap file that cannot be read");

    keymapFile.replaceWithText (keymapText);
    session.reloadKeymap();
    session.getKeymapDocument().setBindingProperty (0, "note", "edited after the file was fixed");
    session.markKeymapEdited();
    session.poll();
    expect (keymapFile.loadFileAsString().contains ("edited after the file was fixed"), "an edit is saved again once the keymap file reads");

    // 2. 읽지 못하는 킷·키 배열을 고르면 지금 것을 그대로 쓴다. 설정도 바꾸지 않는다 (다음에 킷 없이 켜지지 않게).
    //    실패는 부른 쪽에 돌려주고, 지금 킷의 경고 띠에는 남기지 않는다.
    const auto mentionsBroken = [&session] { return session.getMessages().joinIntoString ("\n").contains ("broken"); };

    const auto kitError = session.selectKit ("broken");
    expect (session.getKitFolderName() == "default" && session.getSetting ("kit", "default").toString() == "default",
            "a kit that cannot be read is not selected");
    expect (session.getKit() != nullptr && session.getMapping() != nullptr && kitError.contains ("broken") && ! mentionsBroken(),
            "the kit in use keeps playing and the failure is reported once");

    const auto keymapSetting = session.getSetting ("keymap", {}).toString();
    const auto keymapError = session.selectKeymap ("broken");
    expect (session.getKeymapFile() == keymapFile && session.getSetting ("keymap", {}).toString() == keymapSetting,
            "a keymap that cannot be read is not selected");
    expect (space && session.getMapping() != nullptr && ! session.getMapping()->onPress[*space].empty() && keymapError.contains ("broken") && ! mentionsBroken(),
            "the keymap in use keeps playing and the failure is reported once");

    // 3. 지금 킷 파일이 밖에서 깨지면, 화면에서 고쳐도 그 파일을 덮지 않는다. 고쳐 놓으면 다시 저장된다.
    kitFile.replaceWithText (brokenOwnKitText);
    session.reloadKit();    // 화면 타이머가 파일이 바뀐 것을 알아챘을 때와 같은 길
    session.setPadValue (0, "volume", 0.25);
    expect (! session.saveKit (false) && kitFile.loadFileAsString() == brokenOwnKitText, "an edit does not write over a kit file that cannot be read");
    expect (session.getKit() != nullptr && session.getMapping() != nullptr, "the kit read before keeps playing");

    kitFile.replaceWithText (kitText);
    session.reloadKit();
    session.setPadValue (0, "volume", 0.25);
    expect (session.saveKit (false) && kitFile.loadFileAsString().contains ("0.25"), "an edit is saved again once the kit file reads");

    // 킷을 읽은 뒤(읽는 사이 포함) 밖에서 바뀐 파일에 화면의 편집을 저장하면, 저장한 파일을 다시 읽어 소리도 파일과 맞춘다.
    const auto* kitBefore = session.getKit();
    kitFile.setLastModificationTime (kitFile.getLastModificationTime() + juce::RelativeTime::seconds (2.0));
    session.setPadValue (0, "volume", 0.3);
    expect (session.saveKit (false) && session.getKit() != kitBefore && kitFile.loadFileAsString().contains ("0.3"),
            "an edit saved over a kit file changed from outside is read again");

    // 4. 한 번에 많이 바꾸는 동작(여기서는 이펙트 초기화) 바로 앞의 상태는, 바로 전 백업과 20초 안이라도 남는다.
    report << "\n[backup before a big change]\n";
    const auto& backups = session.getBackups();
    const auto isRecent = [] (const std::vector<FileBackups::Entry>& entries)
    {
        return ! entries.empty() && (juce::Time::getCurrentTime() - entries.front().time).inSeconds() < 20.0;
    };

    session.setPadValue (0, "volume", 0.5);
    session.saveKit (false);
    session.setPadValue (0, "volume", 0.75);
    session.saveKit (false);
    const auto beforeReset = kitFile.loadFileAsString();
    expect (isRecent (backups.list (kitFile)) && backups.list (kitFile).front().file.loadFileAsString() != beforeReset,
            "the last kit edit has no backup yet (a backup was kept less than 20 seconds ago)");

    session.keepKitBackup();
    session.setFx ({});
    session.saveKit (false);
    expect (kitFile.loadFileAsString() != beforeReset && backups.list (kitFile).front().file.loadFileAsString() == beforeReset,
            "the kit right before a reset is kept");

    // 키 배열: 아직 저장하지 않은 편집까지 남는다 (편집하고 바로 키 동작을 지운 경우).
    session.getKeymapDocument().setBindingProperty (0, "note", "edited right before removal");
    session.markKeymapEdited();
    expect (isRecent (backups.list (keymapFile)), "a keymap backup was kept less than 20 seconds ago");

    session.keepKeymapBackup();
    session.getKeymapDocument().removeBinding (0);
    session.markKeymapEdited();
    session.poll();
    const auto keymapBackups = backups.list (keymapFile);
    expect (! keymapFile.loadFileAsString().contains ("Space") && ! keymapBackups.empty()
                && keymapBackups.front().file.loadFileAsString().contains ("edited right before removal"),
            "the keymap right before a removal is kept, with the edit not yet saved");

    // 5. 복제는 숨긴 폴더에 다 복사한 뒤 이름을 바꾼다. 도중에 꺼져 남은 숨긴 폴더는 목록에 나오지 않고 다음 복제가 지운다.
    report << "\n[kit duplicate]\n";
    const auto kitsFolder = root.getChildFile ("kits");
    const auto leftover = kitsFolder.getChildFile (".copying");
    leftover.createDirectory();
    leftover.getChildFile ("kit.json").replaceWithText (kitText);
    const auto halfCopyListed = session.getKitFolderNames().contains (".copying");

    expect (! halfCopyListed && session.duplicateKit ("small copy").isEmpty() && session.getKitFolderName() == "small copy"
                && kitsFolder.getChildFile ("small copy").getChildFile ("samples").getChildFile ("kick.wav").existsAsFile() && ! leftover.exists(),
            "a kit is copied whole under its name, and a half-done copy is not listed");

    // 화면의 [복제]는 다른 스레드에서 복사한다 (화면이 멈추지 않는다). poll()이 마무리하고 알림을 한 번 내준다.
    // 킷은 바꾸지 않는다 (그동안 연주하고 있을 수 있다). 바꾸기는 알림을 받은 화면이 정한다 (MainComponent::copiedKitStepOf).
    const auto source = session.getKitFolderName();
    const auto started = session.startKitCopy ("small copy two").isEmpty() && session.isCopyingKit();
    const auto secondRefused = session.startKitCopy ("small copy three").isNotEmpty();

    for (int i = 0; i < 500 && session.isCopyingKit(); ++i)
    {
        juce::Thread::sleep (10);
        session.poll();
    }

    const auto notice = session.takeKitCopyNotice();
    report << "copy in the background: notice " << (notice.has_value() ? notice->text + " (" + notice->folder + " from " + notice->source + ")" : juce::String ("none")) << "\n";
    KitDocument copied;
    expect (started && secondRefused && ! session.isCopyingKit() && notice.has_value() && notice->ok && notice->text == "small copy two"
                && notice->folder == "small copy two" && notice->source == source && session.getKitFolderName() == source
                && kitsFolder.getChildFile ("small copy two").getChildFile ("samples").getChildFile ("kick.wav").existsAsFile()
                && copied.load (kitsFolder.getChildFile ("small copy two").getChildFile ("kit.json")) && copied.getName() == "small copy two"
                && ! session.takeKitCopyNotice().has_value(),
            "the kit page's copy runs in the background, one at a time, then names the copy and tells once, keeping the kit in use");

    // 바로 바꾸는 것은 킷 화면에서 기다리고 있고 복사한 킷이 아직 골라져 있을 때만. 아니면 알림의 [바꾸기]로.
    // 연주 화면에서는 [바꾸기]도 달지 않는다 (알림이 보면대 머리줄 위에 떠, 연주 중에 잘못 눌러 킷이 바뀌지 않게).
    using Step = MainComponent::CopiedKitStep;
    const auto kitPage = MainComponent::pageIndexFromName ("kit");
    const auto playPage = MainComponent::pageIndexFromName ("play");
    const auto mixerPage = MainComponent::pageIndexFromName ("mixer");
    expect (notice.has_value() && MainComponent::copiedKitStepOf (*notice, kitPage, source) == Step::switchNow
                && MainComponent::copiedKitStepOf (*notice, mixerPage, source) == Step::offerSwitch
                && MainComponent::copiedKitStepOf (*notice, kitPage, "another kit") == Step::offerSwitch,
            "a finished copy is switched to at once only on the kit page with its source still chosen, otherwise by the notice's button");
    expect (notice.has_value() && MainComponent::copiedKitStepOf (*notice, playPage, source) == Step::tellOnly
                && MainComponent::copiedKitStepOf (*notice, playPage, "another kit") == Step::tellOnly,
            "on the play page the notice only tells, with no button to switch the kit while playing");
    expect (session.selectKit (notice.has_value() ? notice->folder : juce::String()).isEmpty() && session.getKitFolderName() == "small copy two"
                && session.getKitDocument().getName() == "small copy two",
            "the notice's button switches to the copy");

    // 복제한 킷의 샘플은 원래 것과 같은 파일이고(하드 링크), 고쳐 쓰는 kit.json은 따로다. 원래 킷을 지워도 소리는 남는다.
    const auto linksTo = [] (const juce::File& file)
    {
        std::error_code error;
        const auto count = std::filesystem::hard_link_count (std::filesystem::path (file.getFullPathName().toWideCharPointer()), error);
        return error ? 0 : static_cast<int> (count);
    };

    const auto original = kitsFolder.getChildFile (source), copy = kitsFolder.getChildFile ("small copy two");
    const auto sampleLinks = linksTo (copy.getChildFile ("samples/kick.wav")), documentLinks = linksTo (copy.getChildFile ("kit.json"));
    const auto originalGone = original.deleteRecursively();
    const auto afterwards = loadKit (copy.getChildFile ("kit.json"));
    report << "links: sample " << sampleLinks << ", kit.json " << documentLinks << "\n";
    expect (sampleLinks == 2 && documentLinks == 1 && originalGone && ! original.exists() && afterwards.kit != nullptr
                && afterwards.warnings.isEmpty() && afterwards.kit->samples.size() == 1,
            "a copied kit shares the sample files, keeps its own kit.json, and still sounds after the original is deleted");

    // 6. 내보내기: 다른 킷과 킷 폴더 밖의 샘플을 쓰는 킷도 ZIP만으로 소리가 난다. 경로에 이 PC의 폴더가 남지 않는다.
    report << "\n[kit export]\n";
    const auto lender = kitsFolder.getChildFile ("lender"), borrower = kitsFolder.getChildFile ("borrower"), elsewhere = root.getChildFile ("elsewhere");
    const auto zip = root.getChildFile ("borrower.zip");
    lender.getChildFile ("samples").createDirectory();
    borrower.createDirectory();
    elsewhere.createDirectory();

    const auto borrowerText = juce::String (R"({"name": "borrower", "pads": [
        {"id": "kick", "name": "Kick", "sound": "a", "layers": [{"upTo": 1.0, "samples": ["../lender/samples/kick.wav"]}],
         "sounds": [{"id": "a", "name": "A", "layers": [{"upTo": 1.0, "samples": ["../lender/samples/kick.wav"]}]},
                    {"id": "b", "name": "B", "layers": [{"upTo": 1.0, "samples": ["../lender/samples/unused.wav"]}]}]},
        {"id": "snare", "name": "Snare", "samples": ["ELSEWHERE"],
         "sounds": [{"id": "c", "name": "C", "layers": [{"upTo": 1.0, "samples": ["../lender/samples/unused.wav"]}]}]}]})")
                                  .replace ("ELSEWHERE", elsewhere.getChildFile ("kick.wav").getFullPathName().replaceCharacter ('\\', '/'));

    expect (writeSineWav (lender.getChildFile ("samples/kick.wav"), 0.2, 48000.0) && writeSineWav (lender.getChildFile ("samples/unused.wav"), 0.2, 48000.0)
                && writeSineWav (elsewhere.getChildFile ("kick.wav"), 0.3, 48000.0) && lender.getChildFile ("CREDITS.txt").replaceWithText ("who recorded it")
                && borrower.getChildFile ("kit.json").replaceWithText (borrowerText) && session.selectKit ("borrower").isEmpty(),
            "a kit that borrows samples from another kit and from outside is in use");

    const auto writtenText = borrower.getChildFile ("kit.json").loadFileAsString();    // 줄바꿈은 쓸 때 CRLF가 된다
    const auto exportError = session.exportKit (zip);
    const auto untouched = borrower.getChildFile ("kit.json").loadFileAsString() == writtenText;
    session.selectKit ("small copy two");
    const auto sourcesGone = lender.deleteRecursively() && elsewhere.deleteRecursively() && borrower.deleteRecursively();
    const auto importError = session.importKit (zip);
    const auto imported = session.getKitFile();
    const auto importedText = imported.loadFileAsString();
    const auto importedKit = loadKit (imported);
    const auto numFiles = juce::ZipFile (zip).getNumEntries();
    report << "export: " << numFiles << " files" << (exportError + importError).replace ("\n", " ") << "\n";

    expect (exportError.isEmpty() && untouched && sourcesGone && importError.isEmpty() && numFiles == 4
                && importedKit.kit != nullptr && importedKit.warnings.isEmpty() && importedKit.kit->pads.size() == 2 && importedKit.kit->samples.size() == 2,
            "the exported kit sounds with only the ZIP at hand, and the kit itself is left as it was");
    expect (! importedText.contains ("..") && ! importedText.contains (":/") && importedText.contains ("samples/kick.wav") && importedText.contains ("samples/kick-2.wav"),
            "the paths in the ZIP point inside it, with a number when two files share a name");
    expect (session.getKitDocument().getPadSounds ("kick").size() == 1 && session.getKitDocument().getPadSounds ("snare").isEmpty()
                && ! importedText.contains ("unused") && imported.getSiblingFile ("CREDITS.txt").loadFileAsString() == "who recorded it",
            "sounds left out of the ZIP leave the list, and the credits come along");

    return ok;
}

} // namespace selftest
