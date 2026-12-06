// 자체 검사의 한 부분 (장치 없이): 킷·키 배열 문서, 백업, 문제 띠 문구, 설정 파일.

#include "SelfTestChecks.h"

#include "Documents.h"
#include "Json.h"
#include "KeymapLoader.h"
#include "MainComponent.h"
#include "SfzImport.h"
#include "Text.h"

namespace selftest
{

namespace
{

/** 저장한 킷(after)이 원래 킷(before)의 항목을 모두 그대로 가지는지. 패드는 id로 짝짓고, 검사에서 바꾼 패드 값(changed)은
    보지 않는다. 더한 패드와 항목은 상관없다. */
bool keepsKitEntries (const juce::var& before, const juce::var& after, const juce::String& changed)
{
    const auto same = [] (const juce::var& a, const juce::var& b) { return juce::JSON::toString (a, true) == juce::JSON::toString (b, true); };
    const auto* kitObject = before.getDynamicObject();
    const auto* beforePads = before["pads"].getArray();
    const auto* afterPads = after["pads"].getArray();

    if (kitObject == nullptr || beforePads == nullptr || afterPads == nullptr)
        return false;

    for (const auto& entry : kitObject->getProperties())
        if (entry.name.toString() != "pads" && ! same (entry.value, after[entry.name]))
            return false;

    for (const auto& pad : *beforePads)
    {
        const auto match = std::find_if (afterPads->begin(), afterPads->end(), [&pad] (const juce::var& other) { return other["id"] == pad["id"]; });

        if (match == afterPads->end() || pad.getDynamicObject() == nullptr)
            return false;

        for (const auto& entry : pad.getDynamicObject()->getProperties())
            if (entry.name.toString() != changed && ! same (entry.value, (*match)[entry.name]))
                return false;
    }

    return true;
}

} // namespace

/** 편집 화면이 쓰는 문서 클래스로 킷과 키 배열 파일을 고쳐 저장하고, 다시 읽어 그대로인지 확인한다. */
bool checkDocuments (const juce::File& dataRoot, const juce::File& temp, juce::String& report)
{
    report << "\n[documents]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    // 키 배열: 줄을 하나 넣고 저장한 뒤 다시 읽는다.
    const auto keymapCopy = temp.getChildFile ("keymap.json");
    dataRoot.getChildFile ("keymaps").getChildFile ("default.json").copyFileTo (keymapCopy);

    KeymapDocument keymap;
    expect (keymap.load (keymapCopy), "keymap: load");
    const auto numBindings = keymap.getNumBindings();

    auto* binding = new juce::DynamicObject();
    binding->setProperty ("key", "F9");
    binding->setProperty ("pad", "kick");
    const auto added = keymap.addBinding (juce::var (binding));
    keymap.setBindingProperty (added, "velocity", 0.5);
    expect (keymap.save(), "keymap: save");

    const auto reloaded = loadKeymap (keymapCopy);
    expect (reloaded.ok && static_cast<int> (reloaded.spec.bindings.size()) == numBindings + 1, "keymap: one more binding after reload");
    expect (reloaded.ok && ! reloaded.spec.bindings.empty() && reloaded.spec.bindings.back().key == "F9"
                && std::abs (reloaded.spec.bindings.back().velocity - 0.5f) < 1.0e-6f,
            "keymap: new binding kept its values");

    // 키 배열 줄 편집: 동작이나 주법을 바꾸면 쓰지 않게 된 항목만 지우고, 모르는 항목은 남긴다.
    {
        const juce::StringArray padIds { "kick", "snare", "hihat_closed", "hihat_open", "hihat_pedal", "crash1", "ride", "ride_bell" };
        auto* line = new juce::DynamicObject();
        line->setProperty ("key", "F10");
        line->setProperty ("pad", "snare");
        line->setProperty ("stroke", "repeat");
        line->setProperty ("rate", "1/8");
        line->setProperty ("accentEvery", 4);
        line->setProperty ("swellMs", 800);
        line->setProperty ("note", "kept");
        const auto at = keymap.addBinding (juce::var (line));
        const auto has = [&keymap, at] (const char* name) { return keymap.getBinding (at).hasProperty (name); };

        keymap.setBindingStroke (at, "flam");
        expect (keymap.getBinding (at)["stroke"] == "flam" && ! has ("rate") && ! has ("accentEvery") && has ("swellMs") && has ("note"),
                "keymap line: stroke change drops the other stroke's values");
        keymap.setBindingStroke (at, "pattern");
        expect (keymap.getBinding (at)["steps"] == "X.x." && static_cast<int> (keymap.getBinding (at)["division"]) == 4, "keymap line: pattern starts with steps");
        keymap.setBindingStroke (at, "single");
        expect (! has ("stroke") && ! has ("steps") && ! has ("division"), "keymap line: single needs no stroke values");

        keymap.setBindingPads (at, { "snare", "kick" });
        expect (keymap.getBindingPads (at) == juce::StringArray ("snare", "kick") && has ("pads") && ! has ("pad"), "keymap line: two pads as a list");
        keymap.setBindingPads (at, { "snare" });
        expect (keymap.getBindingPads (at) == juce::StringArray ("snare") && has ("pad") && ! has ("pads"), "keymap line: one pad as pad");

        keymap.setBindingAction (at, "choke", padIds);
        expect (keymap.getBinding (at)["action"] == "choke" && keymap.getBindingPads (at) == juce::StringArray ("crash1", "ride", "ride_bell")
                    && ! has ("velocity") && ! has ("swellMs") && has ("note"),
                "keymap line: choke starts with the cymbals except the hi-hat");
        keymap.setBindingAction (at, "pedal", padIds);
        expect (keymap.getBindingPads (at).isEmpty() && keymap.getBinding (at)["swap"]["hihat_closed"] == "hihat_open"
                    && keymap.getBinding (at)["releasePad"] == "hihat_pedal",
                "keymap line: pedal starts as the hi-hat pedal");
        keymap.setBindingAction (at, "hit", padIds);
        expect (! has ("action") && ! has ("swap") && ! has ("releasePad") && keymap.getBindingPads (at) == juce::StringArray ("kick")
                    && static_cast<double> (keymap.getBinding (at)["velocity"]) == 1.0 && has ("note"),
                "keymap line: back to hit with the first pad");
        keymap.removeBinding (at);
    }

    // 킷: 값을 바꾸고, 패드를 추가해 킷 폴더 밖의 샘플을 넣는다.
    const auto kitFolder = temp.getChildFile ("kit");
    kitFolder.createDirectory();
    const auto kitCopy = kitFolder.getChildFile ("kit.json");
    dataRoot.getChildFile ("kits").getChildFile ("default").getChildFile ("kit.json").copyFileTo (kitCopy);

    // 화면이 모르는 항목(손으로 적은 것, 나중 판의 것)을 킷 전체와 패드 하나에 더해 둔다. 저장한 뒤에도
    // 이것들과 배치(view, fixedView), 모아 둔 소리가 그대로여야 한다.
    juce::var kitBefore;
    juce::JSON::parse (kitCopy.loadFileAsString(), kitBefore);

    if (auto* object = kitBefore.getDynamicObject())
        object->setProperty ("x-selftest", "kept");

    if (auto* pads = kitBefore["pads"].getArray(); pads != nullptr && ! pads->isEmpty())
        if (auto* pad = pads->getReference (0).getDynamicObject())
            pad->setProperty ("x-selftest", "kept");

    kitCopy.replaceWithText (juce::JSON::toString (kitBefore));

    const auto outsideSample = temp.getChildFile ("outside.wav");
    expect (writeSineWav (outsideSample, 0.2, 44100.0), "kit: write a sample outside the kit folder");

    KitDocument kit;
    expect (kit.load (kitCopy), "kit: load");
    const auto numPads = kit.getPadIds().size();
    kit.setPadNumber ("snare", "volume", 0.5);
    kit.setPadNumber ("kick", "volume", 7.5);    // 예전 한도(4)를 넘는 값도 그대로 읽혀야 한다

    const auto newPad = kit.addPad ("test pad");
    expect (kit.setPadSamples (newPad, juce::Array<juce::File> (outsideSample), false).isEmpty(), "kit: set samples of the new pad");
    expect (kitFolder.getChildFile ("samples").getChildFile (newPad).getChildFile ("outside.wav").existsAsFile(),
            "kit: outside sample was copied into the kit folder");
    expect (kit.save(), "kit: save");
    expect (keepsKitEntries (kitBefore, juce::JSON::parse (kitCopy.loadFileAsString()), "volume"),
            "kit: saving keeps the layout, the collected sounds and entries the program does not know");

    // 다른 패드의 샘플은 이 임시 폴더에 없으므로 경고가 나오는 것이 맞다. 새 패드만 소리가 난다.
    const auto loaded = loadKit (kitCopy);
    expect (loaded.kit != nullptr && static_cast<int> (loaded.kit->pads.size()) == numPads + 1, "kit: one more pad after reload");

    if (loaded.kit != nullptr)
    {
        const auto snare = loaded.kit->findPad ("snare");
        const auto added2 = loaded.kit->findPad (newPad.toStdString());
        expect (snare >= 0 && std::abs (loaded.kit->pads[static_cast<std::size_t> (snare)].volume - 0.5f) < 1.0e-6f, "kit: changed volume was saved");
        const auto kick = loaded.kit->findPad ("kick");
        expect (kick >= 0 && std::abs (loaded.kit->pads[static_cast<std::size_t> (kick)].volume - 7.5f) < 1.0e-6f, "kit: a volume above 4 is kept (limit 10)");
        expect (added2 >= 0 && loaded.kit->pads[static_cast<std::size_t> (added2)].layers.size() == 1, "kit: new pad plays its sample");
    }

    // 모아 둔 소리: 패드의 "sounds" 가운데 하나를 고르면 그 소리의 샘플 구성이 "layers"가 된다.
    {
        const auto soundsFolder = temp.getChildFile ("sounds-kit");
        soundsFolder.createDirectory();
        const auto soundsFile = soundsFolder.getChildFile ("kit.json");

        soundsFile.replaceWithText (R"({
          "name": "sounds",
          "pads": [
            { "id": "hihat_closed", "name": "closed", "sound": "a",
              "layers": [ { "upTo": 1.0, "samples": [ "a_closed.wav" ] } ],
              "sounds": [
                { "id": "a", "name": "A", "family": "lib-a/hat", "layers": [ { "upTo": 1.0, "samples": [ "a_closed.wav" ] } ] },
                { "id": "b", "name": "B", "family": "lib-b/hat",
                  "layers": [ { "upTo": 0.5, "samples": [ "b_closed_soft.wav" ] }, { "upTo": 1.0, "samples": [ "b_closed.wav" ] } ] } ] },
            { "id": "hihat_open", "name": "open", "sound": "a",
              "layers": [ { "upTo": 1.0, "samples": [ "a_open.wav" ] } ],
              "sounds": [
                { "id": "a", "name": "A", "family": "lib-a/hat", "layers": [ { "upTo": 1.0, "samples": [ "a_open.wav" ] } ] },
                { "id": "b", "name": "B", "family": "lib-b/hat", "layers": [ { "upTo": 1.0, "samples": [ "b_open.wav" ] } ] } ] },
            { "id": "kick", "name": "kick", "samples": [ "kick.wav" ] }
          ]
        })");

        KitDocument sounds;
        expect (sounds.load (soundsFile), "sounds: load");
        expect (sounds.getPadSounds ("hihat_closed").size() == 2 && sounds.getPadSounds ("kick").isEmpty(), "sounds: listed per pad");
        expect (sounds.getPadSoundIndex ("hihat_closed") == 0 && sounds.getPadSoundIndex ("kick") == -1, "sounds: current sound found");

        // 같은 악기에서 나온 소리를 가진 다른 패드도 함께 바뀐다
        expect (sounds.selectPadSound ("hihat_closed", 1, true) == 2, "sounds: choosing one changes its family too");
        expect (sounds.getPadSoundIndex ("hihat_closed") == 1 && sounds.getPadSoundIndex ("hihat_open") == 1
                    && sounds.countLayers ("hihat_closed") == 2 && sounds.countSamples ("hihat_open") == 1
                    && sounds.findPad ("hihat_open")["layers"][0]["samples"][0].toString() == "b_open.wav",
                "sounds: the pads now play the chosen sound");

        // 혼자만 바꿀 수도 있고, 모아 둔 원본은 그대로 남는다
        expect (sounds.selectPadSound ("hihat_closed", 0, false) == 1 && sounds.getPadSoundIndex ("hihat_open") == 1
                    && sounds.findPad ("hihat_closed")["sounds"][1]["layers"].size() == 2,
                "sounds: one pad can be changed alone");
        expect (sounds.selectPadSound ("hihat_closed", 5, true) == 0 && sounds.selectPadSound ("kick", 0, true) == 0, "sounds: bad choices are ignored");

        // 저장했다가 다시 읽어도 그대로이고, 샘플을 직접 고르면 "모아 둔 소리"가 아니게 된다
        expect (sounds.save() && sounds.load (soundsFile) && sounds.getPadSoundIndex ("hihat_open") == 1, "sounds: saved and read back");
        expect (sounds.setPadSamples ("hihat_open", juce::Array<juce::File> (outsideSample), false).isEmpty()
                    && sounds.getPadSoundIndex ("hihat_open") == -1 && sounds.getPadSounds ("hihat_open").size() == 2,
                "sounds: choosing files by hand leaves the collection");
    }

    // SFZ 가져오기: 건반 둘, 세기 구간 둘, 초크 그룹이 든 작은 SFZ를 만들어 읽는다.
    const auto sfzFolder = temp.getChildFile ("sfz");
    sfzFolder.getChildFile ("samples").createDirectory();
    writeSineWav (sfzFolder.getChildFile ("samples").getChildFile ("kick 1.wav"), 0.2, 44100.0);
    writeSineWav (sfzFolder.getChildFile ("samples").getChildFile ("snare.wav"), 0.2, 44100.0);

    const auto sfzFile = sfzFolder.getChildFile ("test kit.sfz");
    sfzFile.replaceWithText ("// test\n<control> default_path=samples/\n<global> volume=-6\n"
                             "<group> key=36\n<region> sample=kick 1.wav lovel=0 hivel=63\n"
                             "<region> sample=kick 1.wav lovel=64 hivel=127\n"
                             "<group> key=d2 group=1 off_by=2\n<region> sample=snare.wav\n"
                             "<region> sample=missing.wav key=60 trigger=release\n");

    const auto kitsFolder = temp.getChildFile ("kits");
    kitsFolder.createDirectory();
    const auto imported = importSfz (sfzFile, kitsFolder);
    expect (imported.error.isEmpty() && imported.numPads == 2 && imported.numSamples == 2 && imported.numMissing == 0, "sfz: two pads, two samples");

    const auto sfzKit = loadKit (kitsFolder.getChildFile (imported.kitFolderName).getChildFile ("kit.json"));
    expect (sfzKit.kit != nullptr && sfzKit.warnings.isEmpty(), "sfz: imported kit loads without warnings");

    if (sfzKit.kit != nullptr)
    {
        const auto kick = sfzKit.kit->findPad ("kick");
        const auto snare = sfzKit.kit->findPad ("snare");
        expect (kick >= 0 && sfzKit.kit->pads[static_cast<std::size_t> (kick)].layers.size() == 2, "sfz: note 36 became the kick with two velocity layers");
        expect (kick >= 0 && std::abs (sfzKit.kit->pads[static_cast<std::size_t> (kick)].volume - 0.5f) < 0.01f, "sfz: volume opcode applied");
        expect (snare >= 0 && sfzKit.kit->pads[static_cast<std::size_t> (snare)].group >= 0
                    && sfzKit.kit->pads[static_cast<std::size_t> (snare)].cutsMask != 0, "sfz: note d2 became the snare with choke settings");
    }

    return ok;
}

/** 킷과 키 배열의 백업: 내용이 바뀔 때만 남기고, 잇달아 저장할 때는 하나만 남기고, 오래된 것은 솎아 내는지 본다. */
bool checkBackups (const juce::File& temp, juce::String& report)
{
    report << "\n[backups]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto dataRoot = temp.getChildFile ("backup-data");
    const auto original = dataRoot.getChildFile ("kits").getChildFile ("default").getChildFile ("kit.json");

    FileBackups backups;
    expect (! backups.keep (original, "a"), "nothing is kept when no folder is set");
    backups.setFolders (temp.getChildFile ("backup-store"), dataRoot);

    const juce::Time start (2026, 10, 20, 10, 10, 0);    // 10시 10분: 아래의 세 백업이 같은 한 시간 안에 든다
    const auto after = [start] (double seconds) { return start + juce::RelativeTime::seconds (seconds); };

    expect (backups.getFolderFor (original).getFileName() == "kits__default__kit.json", "one folder for each file, named after its path");
    expect (backups.keep (original, "one", false, after (0)), "first content is kept");
    expect (! backups.keep (original, "one", false, after (60)), "same content is not kept again");
    expect (! backups.keep (original, "two", false, after (5)), "a save right after another is not kept");
    expect (backups.keep (original, "two", true, after (5)), "unless it must be (before a restore)");
    expect (backups.keep (original, "three", false, after (60)), "later content is kept");

    auto entries = backups.list (original);
    expect (entries.size() == 3 && entries.front().file.loadFileAsString() == "three" && entries.back().file.loadFileAsString() == "one",
            "backups are listed newest first");
    expect (entries.size() == 3 && entries.front().time == after (60) && entries.front().file.getFileName() == "20261120-101100.json",
            "file names carry the time");

    // 다섯 시간 뒤: 앞의 셋은 같은 한 시간 안의 것이므로 가장 새것 하나만 남는다.
    expect (backups.keep (original, "four", false, after (5 * 3600)), "content five hours later is kept");
    entries = backups.list (original);
    expect (entries.size() == 2 && entries.back().file.loadFileAsString() == "three", "older than an hour: one per hour remains");

    // 닷새 뒤: 첫날의 둘 가운데 가장 새것 하나만 남는다.
    expect (backups.keep (original, "five", false, after (5 * 86400)), "content five days later is kept");
    entries = backups.list (original);
    expect (entries.size() == 2 && entries.back().file.loadFileAsString() == "four", "older than two days: one per day remains");

    return ok;
}

/** 프로그램에 물려 있는 키 배열 파일을 밖에서 고쳐 보고, 고치기 전의 내용이 남는지와 그것으로 되돌아가는지 본다.
    (자체 검사의 키 배열은 임시 폴더에 따로 만든 것이나 --keymap 파일의 사본이라 사용자의 파일은 건드리지 않는다.) */
bool checkBackupRoundTrip (Session& session, juce::String& report)
{
    report << "\n[backup and restore]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto file = session.getKeymapFile();
    const auto before = file.loadFileAsString();
    const auto changed = before.replace ("\"tempo\": 120", "\"tempo\": 121");

    expect (changed != before && file.replaceWithData (changed.toRawUTF8(), changed.getNumBytesAsUTF8()), "keymap file changed from outside");
    session.reloadKeymap();    // 화면 타이머가 파일이 바뀐 것을 알아챘을 때 부르는 것과 같은 길

    auto entries = session.getBackups().list (file);
    expect (entries.size() == 1 && entries.front().file.loadFileAsString() == before, "the content before the change was kept");
    expect (std::abs (session.getEngine().getTempo() - 121.0f) < 0.01f, "the changed file is in use");

    expect (! entries.empty() && session.restoreKeymapBackup (entries.front().file).isEmpty(), "restored from the backup");
    expect (file.loadFileAsString() == before, "the file is back to what it was");
    expect (std::abs (session.getEngine().getTempo() - 120.0f) < 0.01f, "the restored file is in use");

    entries = session.getBackups().list (file);
    expect (entries.size() == 2 && entries.front().file.loadFileAsString() == changed, "the state before the restore was kept too");

    return ok;
}

/** 문제 띠와 설정 창의 문구: 한국어로, 전체 경로와 파일 속 키 이름 없이. 샘플 폴더를 옮겨 파일이 없으면 "파일 없음"으로,
    까닭마다 한 줄로 알린다. 띠의 줄이 잘려도 툴팁으로 전부 읽힌다. 메인 화면을 만든 뒤에 부른다 (설정 창 문구). */
bool checkProblemText (const juce::File& temp, juce::String& report)
{
    report << "\n[problem text]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    // 샘플 폴더를 옮겨 버린 킷 (프리셋이 쓰는 ../default 폴더가 없어진 것과 같다)
    const auto folder = temp.getChildFile ("moved-kit");
    folder.createDirectory();
    const auto kitFile = folder.getChildFile ("kit.json");
    kitFile.replaceWithText (R"({"name": "moved", "pads": [
        {"id": "kick", "name": "Kick", "samples": ["../gone/kick_1.wav", "../gone/kick_2.wav"]},
        {"id": "snare", "name": "Snare", "samples": ["../gone/snare_1.wav"]}]})");

    const auto kit = loadKit (kitFile);
    const auto kitText = kit.warnings.joinIntoString (" / ");
    report << "kit warnings: " << kitText << "\n";
    expect (kit.kit != nullptr && kit.warnings.contains (ko ("샘플 3개: 파일 없음 (kick_1.wav 등)")),
            "missing samples are told as missing files, in one line");
    expect (kit.warnings.contains (ko ("Kick: 낼 소리가 없음")), "pads are told by their names");
    expect (! kitText.contains ("gone") && ! kitText.contains (temp.getFullPathName()), "kit warnings carry no folder paths");

    const auto missing = loadKit (temp.getChildFile ("no-kit").getChildFile ("kit.json"));
    expect (missing.kit == nullptr && missing.error == ko ("kit.json이 없음: no-kit"), "a missing kit file is told by its folder name");

    // 키 배열: 화면의 키 이름으로
    hvd::MappingSpec spec;
    hvd::BindingSpec binding;
    binding.key = "KeyP";
    binding.pads = { "no_such_pad" };
    spec.bindings.push_back (binding);

    std::vector<std::string> warnings;
    hvd::resolveMapping (spec, *kit.kit, warnings);
    const auto keyText = warnings.empty() ? juce::String() : fromUtf8 (warnings.front());
    report << "keymap warning: " << keyText << "\n";
    expect (keyText.startsWith (ko ("P 키: ")) && ! keyText.contains ("KeyP"), "keymap warnings name the key as it is shown");

    // 띠가 좁아 잘린 줄도 툴팁으로 읽는다
    NoticeBand band;
    band.setLines ({ keyText, kitText });
    expect (band.getTooltip().contains (keyText) && band.getTooltip().contains (kitText), "the problem band shows every line in full as a tooltip");

    // 설정 창 (JUCE의 장치 고르기) 문구
    expect (TRANS ("Audio buffer size:") == ko ("버퍼 크기") && TRANS ("Active MIDI inputs:") == ko ("MIDI 입력"),
            "the audio settings speak Korean");

    folder.deleteRecursively();
    return ok;
}

/** 설정 파일: 손으로 고치다 틀린 settings.json은 기본값으로 켜되 덮어쓰지 않는다. 빈 파일과 없는 파일은 새로 쓴다.
    사용자의 설정 파일은 건드리지 않고 folder 안의 파일로 본다. */
bool checkSettingsFile (const juce::File& folder, juce::String& report)
{
    report << "\n[settings file]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    folder.createDirectory();
    const auto file = folder.getChildFile ("settings.json");
    const auto savedText = [&file] (const char* name)
    {
        juce::var saved;
        return json::loadJsonObject (file, saved) ? saved[name].toString() : juce::String ("(unreadable)");
    };

    // 쉼표 하나가 빠진 파일
    const juce::String broken ("{\n  \"kit\": \"Sonor\"\n  \"playLog\": false\n}\n");
    file.replaceWithText (broken);
    const auto brokenOnDisk = file.loadFileAsString();    // 줄바꿈이 CRLF로 적힌다

    {
        AppSettings settings (true, file);
        expect (settings.couldNotRead() && settings.get ("kit", "default").toString() == "default", "an unreadable settings file starts with the defaults");

        settings.set ("padView", "kit");
        settings.setLater ("masterGain", 1.2);
        settings.saveIfPending();
        expect (file.loadFileAsString() == brokenOnDisk && settings.get ("padView", {}).toString() == "kit",
                "an unreadable settings file is left as it was, the values still change for this run");
    }

    // 고친 파일은 그대로 읽고, 바꾼 값을 보태 쓴다
    file.replaceWithText ("{\n  \"kit\": \"Sonor\",\n  \"playLog\": false\n}\n");

    {
        AppSettings settings (true, file);
        settings.set ("padView", "kit");
        expect (! settings.couldNotRead() && settings.get ("kit", "default").toString() == "Sonor"
                    && savedText ("kit") == "Sonor" && savedText ("playLog") == juce::var (false).toString() && savedText ("padView") == "kit",
                "a readable settings file keeps its values when saved");
    }

    // 빈 파일과 없는 파일은 잃을 것이 없으니 새로 쓴다
    file.deleteFile();
    file.create();

    {
        AppSettings settings (true, file);
        settings.set ("padView", "tiles");
        expect (! settings.couldNotRead() && savedText ("padView") == "tiles", "an empty settings file is written anew");
    }

    file.deleteFile();

    {
        AppSettings settings (true, file);
        settings.set ("padView", "tiles");
        expect (! settings.couldNotRead() && savedText ("padView") == "tiles", "a missing settings file is made");
    }

    // 기억하지 않는 설정(자체 검사, 도구)은 읽지도 쓰지도 않는다
    file.replaceWithText (broken);

    {
        AppSettings settings (false, file);
        settings.set ("padView", "kit");
        expect (! settings.couldNotRead() && file.loadFileAsString() == brokenOnDisk, "settings that are not remembered leave the file alone");
    }

    return ok;
}

} // namespace selftest
