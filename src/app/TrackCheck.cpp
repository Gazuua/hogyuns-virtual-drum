// 자체 검사의 한 부분 (장치 없이): MP3 시작 자리, 드럼 뺀 반주 목록, 드럼 빼기, 반주 파형.

#include "SelfTestChecks.h"

#include "BackingLibrary.h"
#include "MainComponent.h"
#include "MusicFile.h"
#include "Text.h"
#include "TrackControls.h"

namespace selftest
{

/** MP3의 음악 데이터가 시작하는 자리를 찾는 규칙을 만든 바이트로 확인한다. 문제가 없으면 true. */
bool checkMp3Start (juce::String& report)
{
    // 192kbps, 44.1kHz 레이어 3 프레임(626바이트)의 머리만 있고 속은 비어 있는 가짜 프레임들
    const auto appendFrames = [] (juce::MemoryBlock& block, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            const juce::uint8 frame[626] = { 0xff, 0xfb, 0xb0, 0x00 };
            block.append (frame, sizeof (frame));
        }
    };

    const auto appendId3 = [] (juce::MemoryBlock& block, int bodySize)
    {
        const juce::uint8 head[10] = { 'I', 'D', '3', 3, 0, 0,
                                       0, 0, static_cast<juce::uint8> (bodySize >> 7), static_cast<juce::uint8> (bodySize & 0x7f) };
        block.append (head, sizeof (head));
        block.setSize (block.getSize() + static_cast<std::size_t> (bodySize), true);
    };

    const auto startOf = [] (const juce::MemoryBlock& block)
    {
        juce::MemoryInputStream stream (block, false);
        return findMp3AudioStart (stream);
    };

    // 1. 태그 바로 뒤에 음악이 오는 보통 파일: 손댈 것이 없다
    juce::MemoryBlock plain;
    appendId3 (plain, 300);
    appendFrames (plain, 4);

    // 2. 태그와 음악 사이에 덩어리가 끼어 있고, 그 안에 프레임 머리처럼 보이는 글자(FF FE …)가 있는 파일
    juce::MemoryBlock stuffed;
    appendId3 (stuffed, 300);
    const juce::uint8 junk[] = { 'I', 'T', 'A', 'G', 0, 0, 0, 0, 0x01, 0xff, 0xfe, 0xb3, 0x30, 0xf3, 0x30, 0, 0, 0xff, 0xfb, 0xb0, 0x00, 0, 0 };
    stuffed.append (junk, sizeof (junk));
    stuffed.setSize (stuffed.getSize() + 2000, true);
    const auto expected = static_cast<juce::int64> (stuffed.getSize());
    appendFrames (stuffed, 4);

    // 3. 태그가 없고 처음부터 음악인 파일, 4. 음악이 아닌 파일
    juce::MemoryBlock bare, noise;
    appendFrames (bare, 4);
    noise.setSize (5000, true);

    const auto ok = startOf (plain) == 0 && startOf (stuffed) == expected && startOf (bare) == 0 && startOf (noise) == 0;

    report << "\n[mp3 start]\n" << (ok ? "ok" : "FAILED") << " (stuffed file: audio found at " << startOf (stuffed)
           << ", expected " << expected << ")\n";
    return ok;
}

/** 드럼 뺀 반주 목록을 임시 폴더에서 본다 (사용자의 backings/는 쓰지 않는다). 드럼 분리 도구는 띄우지 않는다.
    리듬 게임 때의 색인 읽기, 원곡 찾기와 옛 charts 경로, 옮긴 음악 폴더, 프로그램 둘이 index.json을 함께 쓰기,
    깨진 색인, 도구 없이 만들기, 반주 저장, 남은 임시 파일. */
bool checkBackingLibrary (const juce::File& temp, juce::String& report)
{
    report << "\n[backing library]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto root = temp.getChildFile ("backing-library");
    const auto folder = root.getChildFile ("backings");
    const auto music = root.getChildFile ("music");
    const auto indexFile = folder.getChildFile ("index.json");
    folder.createDirectory();

    const auto idOf = [] (const juce::File& song) { return BackingLibrary::makeId (song); };
    const auto backingOf = [&folder] (const juce::File& song) { return folder.getChildFile (BackingLibrary::makeId (song) + ".backing.ogg"); };
    const auto readIndex = [&indexFile] { return juce::JSON::parse (indexFile.loadFileAsString()); };
    const auto about = [] (double value, double wanted) { return std::abs (value - wanted) < 0.01; };

    // 곡과 반주는 이름과 크기만 본다. 소리는 없어도 된다.
    const auto makeFile = [] (const juce::File& file, int bytes)
    {
        const juce::MemoryBlock data (static_cast<std::size_t> (bytes), true);
        return file.getParentDirectory().createDirectory().wasOk() && file.replaceWithData (data.getData(), data.getSize());
    };

    // 리듬 게임 때의 색인: 곡마다 채보의 요약과 최고 기록이 함께 들어 있다.
    const auto writeOldIndex = [&indexFile] (const std::vector<std::pair<juce::File, double>>& songs)
    {
        auto* index = new juce::DynamicObject();
        const juce::var holder (index);

        for (const auto& [song, tempo] : songs)
        {
            auto* best = new juce::DynamicObject();
            best->setProperty ("score", 901234);
            best->setProperty ("grade", "A");

            auto* entry = new juce::DynamicObject();
            entry->setProperty ("file", song.getFullPathName());
            entry->setProperty ("size", song.getSize());
            entry->setProperty ("precise", true);
            entry->setProperty ("tempo", tempo);
            entry->setProperty ("duration", 237.3);
            entry->setProperty ("stars", juce::Array<juce::var> { 1.3, 2.2, 2.6, 3.1 });
            entry->setProperty ("notes", juce::Array<juce::var> { 577, 1272, 1699, 1963 });
            entry->setProperty ("best", juce::Array<juce::var> { juce::var (best) });
            index->setProperty (BackingLibrary::makeId (song), juce::var (entry));
        }

        return indexFile.replaceWithText (juce::JSON::toString (holder, false, 4));
    };

    // 1. id는 곡 경로(소문자)로 만든다. 이미 만든 반주 파일의 이름이라 달라지면 안 된다.
    expect (idOf (juce::File ("C:\\Music\\Album\\Song One.mp3")) == "705f8f414814b6ea"
                && idOf (juce::File ("c:\\music\\ALBUM\\song one.MP3")) == "705f8f414814b6ea"
                && idOf (juce::File (ko ("D:\\노래\\앨범\\곡 하나.flac"))) == "40bb2d4f7ad6b1af",
            "song ids are made as before");

    const auto album = music.getChildFile ("album");
    const auto one = album.getChildFile ("Song One.mp3");
    const auto two = album.getChildFile ("Song Two.mp3");
    const auto three = album.getChildFile ("Song Three.mp3");
    const auto four = album.getChildFile ("Song Four.mp3");
    const auto unknown = album.getChildFile ("No Backing.mp3");              // 색인에만 있고 반주는 없는 곡
    const auto twinA = music.getChildFile ("a").getChildFile ("Twin.mp3");    // 이름과 크기가 같은 두 곡
    const auto twinB = music.getChildFile ("b").getChildFile ("Twin.mp3");
    const auto stray = folder.getChildFile ("0123abcd.backing.ogg");          // 색인에 없는 반주
    const auto oldPlace = root.getChildFile ("charts").getChildFile (idOf (one) + ".backing.ogg");    // 옛 연주 로그에 적힌 자리 (파일은 없다)

    expect (makeFile (one, 5000) && makeFile (two, 7000) && makeFile (three, 9000) && makeFile (four, 11000) && makeFile (unknown, 13000)
                && makeFile (twinA, 3000) && makeFile (twinB, 3000) && makeFile (stray, 100)
                && makeFile (backingOf (one), 100) && makeFile (backingOf (two), 100) && makeFile (backingOf (three), 100) && makeFile (backingOf (four), 100)
                && makeFile (backingOf (twinA), 100) && makeFile (backingOf (twinB), 100)
                && writeOldIndex ({ { one, 164.7 }, { two, 120.0 }, { three, 0.0 }, { four, 98.0 }, { unknown, 140.0 }, { twinA, 100.0 }, { twinB, 100.0 } }),
            "songs, their backings and an index from the rhythm game are written");

    const auto indexText = indexFile.loadFileAsString();

    // 2. 리듬 게임 때의 색인을 그대로 읽는다.
    {
        BackingLibrary library (root, folder);
        expect (library.getBackingFile (one) == backingOf (one) && library.getBackingFile (unknown) == juce::File()
                    && library.getBackingFile (album.getChildFile ("New.mp3")) == juce::File(),
                "a song's backing is found by the song's path");
        expect (about (library.getTempoHint (one), 164.7) && about (library.getTempoHint (backingOf (one)), 164.7) && about (library.getTempoHint (unknown), 140.0)
                    && library.getTempoHint (three) == 0.0f && library.getTempoHint (album.getChildFile ("New.mp3")) == 0.0f,
                "the tempo kept in the old index is known, for a song and for its backing");

        // 3. 반주 파일은 이름으로 원곡을 알아본다. 옛 연주 로그에 적힌 charts 폴더의 경로도.
        expect (library.getOriginalFile (backingOf (one)) == one && library.getOriginalFile (oldPlace) == one,
                "a backing file is known by its song, at its old place too");
        expect (library.getOriginalFile (one) == one && library.getOriginalFile (stray) == stray && library.getOriginalFile ({}) == juce::File(),
                "other files are left as they are");

        // 4. 옛 자리에 없는 반주는 반주 폴더에서 찾는다.
        const auto gone = root.getChildFile ("charts").getChildFile ("ffff.backing.ogg");
        expect (library.locate (oldPlace) == backingOf (one) && library.locate (backingOf (one)) == backingOf (one) && library.locate (gone) == gone
                    && library.locate (one) == one && library.locate (album.getChildFile ("New.mp3")) == album.getChildFile ("New.mp3"),
                "a backing logged at its old place is found in the backings folder");

        library.poll();
    }

    expect (indexFile.loadFileAsString() == indexText, "reading leaves index.json as it was");

    // 5. 음악 폴더를 옮긴 곡: 이름과 크기가 같은 곡의 반주를 쓰고 색인에 적어 둔다.
    const auto moved = music.getChildFile ("moved");
    const auto movedOne = moved.getChildFile ("Song One.mp3");
    const auto movedTwo = moved.getChildFile ("Song Two.mp3");
    const auto movedThree = moved.getChildFile ("Song Three.mp3");
    const auto movedFour = moved.getChildFile ("Song Four.mp3");
    expect (album.moveFileTo (moved) && movedOne.existsAsFile() && ! one.existsAsFile(), "the album folder is moved");

    {
        BackingLibrary library (root, folder);
        expect (library.getBackingFile (movedOne) == backingOf (one) && about (library.getTempoHint (movedOne), 164.7),
                "a moved song uses the backing and the tempo it had");
        library.poll();    // 저장한다

        const auto saved = readIndex();
        const auto entry = saved[juce::Identifier (idOf (movedOne))];
        expect (entry["chart"].toString() == idOf (one) && entry["file"].toString() == movedOne.getFullPathName()
                    && static_cast<juce::int64> (entry["size"]) == 5000 && about (static_cast<double> (entry["tempo"]), 164.7),
                "the moved song is written down with the backing it uses");

        const auto kept = saved[juce::Identifier (idOf (one))];
        expect (kept["file"].toString() == one.getFullPathName() && static_cast<juce::int64> (kept["size"]) == 5000 && about (static_cast<double> (kept["tempo"]), 164.7)
                    && ! kept.hasProperty ("stars") && ! kept.hasProperty ("best") && saved[juce::Identifier (idOf (unknown))].isObject(),
                "saving keeps every song and drops what only the rhythm game used");
    }

    {
        BackingLibrary library (root, folder);
        expect (library.getBackingFile (movedOne) == backingOf (one) && about (library.getTempoHint (movedOne), 164.7)
                    && library.getOriginalFile (backingOf (one)) == one,
                "read again, the moved song still finds its backing");

        // 6. 이름과 크기가 같은 곡의 반주가 둘이면 어느 것인지 몰라 잇지 않는다.
        const auto twinC = music.getChildFile ("c").getChildFile ("Twin.mp3");
        expect (makeFile (twinC, 3000) && library.getBackingFile (twinC) == juce::File() && library.getBackingFile (twinA) == backingOf (twinA),
                "a song is not given one of two backings that both fit");
    }

    // 7. 프로그램을 둘 켜 두고 저마다 색인에 적어도 서로의 것을 지우지 않는다.
    {
        BackingLibrary first (root, folder), second (root, folder);
        expect (first.getTempoHint (two) > 0.0f && second.getTempoHint (two) > 0.0f, "two programs read the index");
        expect (first.getBackingFile (movedTwo) == backingOf (two) && second.getBackingFile (movedThree) == backingOf (three),
                "each finds a moved song");
        first.poll();
        second.poll();

        const auto saved = readIndex();
        expect (saved[juce::Identifier (idOf (movedTwo))]["chart"].toString() == idOf (two)
                    && saved[juce::Identifier (idOf (movedThree))]["chart"].toString() == idOf (three),
                "two programs saving index.json keep each other's songs");
    }

    // 8. 읽지 못하는 index.json은 남겨 두고 새로 만든다. 색인은 처음 쓸 때 읽는다.
    {
        const juce::String brokenText ("{ \"broken\": ");
        const auto brokenCopies = [&folder]
        {
            juce::Array<juce::File> copies;
            folder.findChildFiles (copies, juce::File::findFiles, false, "index.broken-*.json");
            return copies;
        };

        BackingLibrary writer (root, folder);
        const auto readBefore = writer.getTempoHint (four) > 0.0f;    // 색인을 읽어 둔다
        expect (readBefore && indexFile.replaceWithText (brokenText), "index.json is broken after one program read it");

        BackingLibrary reader (root, folder);
        expect (reader.getBackingFile (one) == backingOf (one) && reader.takeIndexProblem().isEmpty(),
                "a backing is found by its name before the index is read");
        expect (reader.getTempoHint (one) == 0.0f && reader.takeIndexProblem().isNotEmpty() && reader.takeIndexProblem().isEmpty(),
                "a broken index is reported once");
        expect (brokenCopies().size() == 1 && brokenCopies()[0].loadFileAsString() == brokenText, "the broken index is kept");

        // 색인을 읽어 둔 쪽에 새로 적을 것이 생기면, 읽어 둔 것으로 새 파일을 쓴다.
        expect (writer.getBackingFile (movedFour) == backingOf (four), "the other program finds a moved song");
        writer.poll();

        const auto saved = readIndex();
        expect (saved.isObject() && saved[juce::Identifier (idOf (one))].isObject()
                    && saved[juce::Identifier (idOf (movedFour))]["chart"].toString() == idOf (four) && brokenCopies().size() == 1,
                "index.json is written anew from what was read before");
    }

    // 9. 반주 만들기: 드럼 분리 도구가 없으면 까닭을 알리고 끝난다 (root 아래에는 tools/가 없다. 검사에서는 도구를 띄우지 않는다).
    {
        struct Listener final : juce::ChangeListener
        {
            void changeListenerCallback (juce::ChangeBroadcaster*) override    { ++count; }
            int count = 0;
        };

        // 만드는 스레드가 끝낼 때까지 기다린다. 끝난 결과는 poll()이 받는다.
        const auto waitUntilIdle = [] (BackingLibrary& library)
        {
            for (int waited = 0; waited < 10000 && library.getProgress().running; waited += 10)
            {
                juce::Thread::sleep (10);
                library.poll();
            }

            library.poll();
            return ! library.getProgress().running;
        };

        Listener listener;
        BackingLibrary library (root, folder);
        library.addChangeListener (&listener);
        library.makeBacking (movedOne);
        const auto ended = waitUntilIdle (library);
        library.dispatchPendingMessages();

        juce::File song, none;
        const auto error = library.takeResult (song);
        report << "without the separator: " << error << "\n";
        expect (! library.isSeparatorInstalled() && ended && error.isNotEmpty() && song == movedOne,
                "making a backing without the separator ends with the reason");
        expect (library.takeResult (none).isEmpty() && none == juce::File(), "the result is handed over once");
        expect (listener.count == 1, "the end is announced");

        library.makeBacking (movedTwo);
        library.cancel();
        expect (waitUntilIdle (library), "nothing is left running after cancelling");
        library.removeChangeListener (&listener);
    }

    // 10. 반주 저장: OGG로 쓰고, 멈추면 쓰다 만 파일을 남기지 않는다.
    const auto tone = root.getChildFile ("tone.wav");
    juce::Array<juce::File> parts;
    expect (writeSineWav (tone, 1.0, 44100.0) && writeAsOgg (tone, folder.getChildFile ("saved.ogg"))
                && measureAudioFile (folder.getChildFile ("saved.ogg")).first > 0.9,
            "a backing is saved as OGG");
    expect (! writeAsOgg (tone, folder.getChildFile ("stopped.ogg"), [] { return true; }) && ! folder.getChildFile ("stopped.ogg").existsAsFile()
                && folder.findChildFiles (parts, juce::File::findFiles, false, "*.part") == 0,
            "a stopped backing save leaves no file behind");

    // 11. 남은 임시 파일: 정한 때보다 오래된 것만 지운다. 리듬 게임 때의 임시 폴더(hvd-chart-*)도 치운다.
    const auto fakeTemp = root.getChildFile ("temp");
    const auto leftover = fakeTemp.getChildFile ("hvd-backing-0123-4567");
    const auto oldLeftover = fakeTemp.getChildFile ("hvd-chart-0123-4567");
    const auto queue = fakeTemp.getChildFile ("hvd-separator-89ab");
    const auto unrelated = fakeTemp.getChildFile ("other");
    const auto part = folder.getChildFile ("x.backing.ogg.1234.part");
    leftover.getChildFile ("input.wav").create();
    oldLeftover.getChildFile ("input.wav").create();
    queue.createDirectory();
    unrelated.createDirectory();
    part.create();

    BackingLibrary::removeLeftovers (fakeTemp, folder, juce::Time::getCurrentTime() - juce::RelativeTime::hours (1.0));
    expect (leftover.isDirectory() && oldLeftover.isDirectory() && queue.isDirectory() && part.existsAsFile(), "fresh temporary files are kept");

    BackingLibrary::removeLeftovers (fakeTemp, folder, juce::Time::getCurrentTime() + juce::RelativeTime::minutes (1.0));
    expect (! leftover.exists() && ! oldLeftover.exists() && ! queue.exists() && ! part.exists() && unrelated.isDirectory() && backingOf (one).existsAsFile(),
            "old temporary files are removed, backings stay");

    return ok;
}

/** 드럼 빼기: 드럼 뺀 반주가 있는 곡을 원곡과 반주로 오가며 틀어도 구간과 속도가 그대로인지, 드럼을 빼기로 해 두면
    곡을 열 때 반주가 열리는지 본다. 분리 도구는 돌리지 않는다 (반주는 미리 만들어 둔다). */
bool checkDrumless (const juce::File& temp, juce::String& report)
{
    report << "\n[drumless backing]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto root = temp.getChildFile ("drumless");
    const auto kitFolder = root.getChildFile ("kits").getChildFile ("default");
    const auto keymapFile = root.getChildFile ("keymaps").getChildFile ("test.json");
    const auto song = root.getChildFile ("music").getChildFile ("song.wav");
    const auto other = root.getChildFile ("music").getChildFile ("other.wav");
    const auto backingsFolder = root.getChildFile ("backings");
    const auto backing = backingsFolder.getChildFile (BackingLibrary::makeId (song) + ".backing.ogg");

    kitFolder.getChildFile ("samples").createDirectory();
    keymapFile.getParentDirectory().createDirectory();
    song.getParentDirectory().createDirectory();
    backingsFolder.createDirectory();

    auto written = writeSineWav (kitFolder.getChildFile ("samples").getChildFile ("kick.wav"), 0.2, 48000.0)
                && kitFolder.getChildFile ("kit.json").replaceWithText (R"({"name": "small", "pads": [{"id": "kick", "name": "Kick", "samples": ["samples/kick.wav"]}]})")
                && keymapFile.replaceWithText (R"({"name": "test", "tempo": 120, "bindings": [{"key": "Space", "pad": "kick", "velocity": 1.0}]})")
                && writeSineWav (song, 12.0, 44100.0) && writeSineWav (other, 6.0, 44100.0) && writeAsOgg (song, backing);

    // 색인: 반주의 원곡이 어느 파일인지
    {
        auto* entry = new juce::DynamicObject();
        entry->setProperty ("file", song.getFullPathName());
        entry->setProperty ("size", song.getSize());
        auto* index = new juce::DynamicObject();
        index->setProperty (BackingLibrary::makeId (song), juce::var (entry));
        written = written && backingsFolder.getChildFile ("index.json").replaceWithText (juce::JSON::toString (juce::var (index)));
    }

    expect (written, "a song with a drumless backing, and a song without one, are written");

    Session::Options options;
    options.dataRoot = root;
    options.keymapFile = keymapFile;
    options.rememberSettings = false;
    options.startKeyboard = false;
    options.backingsFolder = backingsFolder;

    Session session (options);
    auto& track = session.getTrack();

    expect (session.loadTrack (song).isEmpty() && session.getTrackFile() == song && ! session.isTrackDrumless() && ! session.wantsDrumless(),
            "the song opens as it is");

    // 켜면 같은 곡의 반주로 바뀌고, 구간과 속도는 그대로다. 속도 올리기도 이어진다 (같은 곡이다).
    track.setSpeed (0.8f);
    track.setLoop (2.0, 4.0, true);
    const auto training = session.getLoopTrainer().start (session.getSongFile());
    const auto trainedSpeed = track.getSpeed();

    session.setDrumless (true);
    session.poll();
    expect (session.getTrackFile() == backing && session.isTrackDrumless() && session.getSongFile() == song && session.wantsDrumless(),
            "turning drumless on swaps to the backing of the same song");
    expect (std::abs (track.getSpeed() - trainedSpeed) < 0.001f && track.isLoopEnabled()
                && std::abs (track.getLoopStart() - 2.0) < 1.0e-6 && std::abs (track.getLoopEnd() - 4.0) < 1.0e-6,
            "speed and loop stay through the swap");
    expect (training && session.getLoopTrainer().isOn(), "the speed trainer keeps going through the swap");
    session.getLoopTrainer().stop();

    // 드럼을 빼기로 해 둔 동안에는 곡을 열면 반주가 열린다.
    expect (session.loadTrack (song).isEmpty() && session.getTrackFile() == backing && session.getDrumlessProblem().isEmpty(),
            "with drumless on, opening the song opens its backing");

    // 반주가 없는 곡: 여기에는 분리 도구가 없으므로 원곡이 열리고 까닭이 남는다.
    expect (session.loadTrack (other).isEmpty() && session.getTrackFile() == other && ! session.isTrackDrumless()
                && session.getDrumlessProblem().isNotEmpty(),
            "a song with no backing opens as it is and says why");

    // 끄면 원곡으로 돌아간다.
    session.loadTrack (song);
    track.setLoop (1.0, 3.0, true);
    session.setDrumless (false);
    expect (session.getTrackFile() == song && ! session.isTrackDrumless() && ! session.wantsDrumless()
                && track.isLoopEnabled() && std::abs (track.getLoopStart() - 1.0) < 1.0e-6,
            "turning drumless off swaps back to the song, loop kept");

    // 반주 파일을 바로 열면 그대로 열린다 (옛 연주의 구간 연습).
    expect (session.loadTrack (backing).isEmpty() && session.isTrackDrumless() && session.getSongFile() == song,
            "a backing file opened directly plays as it is");

    return ok;
}

/** 반주의 파형: 곡을 열면 만들어지고(조용한 구간과 큰 구간이 갈린다), 다른 곡이나 그 곡의 드럼 뺀 반주로 바꾸면 지금 트는 것의
    파형이 되고, 곡을 닫으면 없어진다. 진행 막대가 그 파형을 그리는지도 본다. */
bool checkTrackWaveform (const juce::File& temp, juce::String& report)
{
    report << "\n[track waveform]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto root = temp.getChildFile ("waveform");
    const auto kitFolder = root.getChildFile ("kits").getChildFile ("default");
    const auto keymapFile = root.getChildFile ("keymaps").getChildFile ("test.json");
    const auto song = root.getChildFile ("music").getChildFile ("song.wav");
    const auto other = root.getChildFile ("music").getChildFile ("other.wav");
    const auto flat = root.getChildFile ("music").getChildFile ("flat.wav");
    const auto backingsFolder = root.getChildFile ("backings");
    const auto backing = backingsFolder.getChildFile (BackingLibrary::makeId (song) + ".backing.ogg");

    kitFolder.getChildFile ("samples").createDirectory();
    keymapFile.getParentDirectory().createDirectory();
    song.getParentDirectory().createDirectory();
    backingsFolder.createDirectory();

    // 곡: 2초씩 조용하게(0.05), 크게(0.8), 무음. 그 곡의 드럼 뺀 반주로는 크기가 고른(0.25) 소리를 둔다.
    auto written = writeSineWav (kitFolder.getChildFile ("samples").getChildFile ("kick.wav"), 0.2, 48000.0)
                && kitFolder.getChildFile ("kit.json").replaceWithText (R"({"name": "small", "pads": [{"id": "kick", "name": "Kick", "samples": ["samples/kick.wav"]}]})")
                && keymapFile.replaceWithText (R"({"name": "test", "tempo": 120, "bindings": [{"key": "Space", "pad": "kick", "velocity": 1.0}]})")
                && writeSineWav (song, { 0.05f, 0.8f, 0.0f }, 2.0, 44100.0) && writeSineWav (other, 5.0, 44100.0)
                && writeSineWav (flat, { 0.25f }, 6.0, 44100.0) && writeAsOgg (flat, backing);

    {
        auto* entry = new juce::DynamicObject();
        entry->setProperty ("file", song.getFullPathName());
        entry->setProperty ("size", song.getSize());
        auto* index = new juce::DynamicObject();
        index->setProperty (BackingLibrary::makeId (song), juce::var (entry));
        written = written && backingsFolder.getChildFile ("index.json").replaceWithText (juce::JSON::toString (juce::var (index)));
    }

    expect (written, "a song with a quiet, a loud and a silent part, its backing, and another song are written");

    Session::Options options;
    options.dataRoot = root;
    options.keymapFile = keymapFile;
    options.rememberSettings = false;
    options.startKeyboard = false;
    options.backingsFolder = backingsFolder;

    Session session (options);

    // 곡의 from ~ to (0 ~ 1) 사이 칸들의 꼭대기 가운데 가장 작은 것과 큰 것
    using Wave = std::shared_ptr<const hvd::TrackWaveform>;

    const auto lowest = [] (const Wave& wave, double from, double to)
    {
        const auto count = static_cast<double> (wave->size());
        return *std::min_element (wave->peaks.begin() + static_cast<int> (from * count), wave->peaks.begin() + static_cast<int> (to * count));
    };

    const auto highest = [] (const Wave& wave, double from, double to)
    {
        return hvd::TrackWaveform::highestBetween (wave->peaks, from, to);
    };

    const auto isSong = [&lowest, &highest] (const Wave& wave)
    {
        return wave != nullptr && wave->size() == 4000 && std::abs (wave->seconds - 6.0) < 0.01
            && lowest (wave, 0.02, 0.31) > 0.04f && highest (wave, 0.02, 0.31) < 0.06f      // 조용한 구간
            && lowest (wave, 0.36, 0.64) > 0.75f && highest (wave, 0.36, 0.64) < 0.81f      // 큰 구간
            && highest (wave, 0.69, 0.98) == 0.0f                                           // 무음
            && std::abs (wave->highestPeak - 0.8f) < 0.01f;
    };

    expect (session.getTrackWaveform() == nullptr, "no waveform while no track is open");

    const auto opened = session.loadTrack (song).isEmpty();
    const auto songWave = session.getTrackWaveform();
    expect (opened && songWave != nullptr && songWave->size() == 4000 && std::abs (songWave->seconds - 6.0) < 0.01,
            "opening a track makes its waveform");
    expect (isSong (songWave), "the quiet, loud and silent parts are told apart");

    if (songWave != nullptr)
    {
        auto levelsBelowPeaks = true;

        for (std::size_t bin = 0; bin < songWave->size(); ++bin)
            levelsBelowPeaks = levelsBelowPeaks && songWave->levels[bin] <= songWave->peaks[bin] + 1.0e-6f;

        expect (levelsBelowPeaks && hvd::TrackWaveform::highestBetween (songWave->levels, 0.36, 0.64) > 0.4f, "the average level sits inside the peaks");
    }

    // 다른 곡을 열면 그 곡의 파형으로 바뀐다. 앞의 것은 들고 있는 쪽이 놓을 때까지 그대로다.
    session.loadTrack (other);
    const auto otherWave = session.getTrackWaveform();
    expect (otherWave != nullptr && otherWave != songWave && std::abs (otherWave->seconds - 5.0) < 0.01
                && lowest (otherWave, 0.0, 1.0) > 0.45f && highest (otherWave, 0.0, 1.0) < 0.51f && isSong (songWave),
            "another track brings its own waveform");

    // 드럼 빼기로 원곡과 반주를 바꿔 틀면 지금 트는 것의 파형이 된다.
    session.loadTrack (song);
    session.setDrumless (true);
    session.poll();
    const auto backingWave = session.getTrackWaveform();
    expect (session.isTrackDrumless() && backingWave != nullptr && std::abs (backingWave->seconds - 6.0) < 0.05
                && lowest (backingWave, 0.05, 0.95) > 0.2f && highest (backingWave, 0.05, 0.95) < 0.3f,
            "swapping to the drumless backing shows the backing's waveform");

    session.setDrumless (false);
    expect (! session.isTrackDrumless() && session.getTrackWaveform() != backingWave && isSong (session.getTrackWaveform()),
            "swapping back shows the song's again");

    // 진행 막대: 큰 구간에서 파형이 높게, 조용한 구간에서 낮게 그려진다. 지나온 쪽과 남은 쪽은 색이 다르다.
    // 그 곡의 악보(0.5초부터 2초마다 한 마디)도 두어 마디선이 파형 위에 함께 그려지게 한다.
    // (곡의 길이는 오디오 스레드가 곡을 받아야 정해지므로, 장치 없이도 그려지게 여기서 준다.)
    {
        hvd::Score score;
        score.tempo = hvd::TempoMap (120.0, 0.5);
        score.songFile = song.getFullPathName().toStdString();
        score.songSize = song.getSize();
        score.numBars = 2;
        session.addScore (std::move (score), "waveform");

        TrackBar bar;
        bar.setSize (600, 64);
        bar.update (session);
        bar.setState (0.0, 6.0, 0.0, 0.0, false);
        auto image = bar.createComponentSnapshot (bar.getLocalBounds(), true, 1.0f);

        const auto drawnIn = [&image] (int x)    // 그 세로줄에서 바탕과 다른 화소의 수 (위아래 테두리 한 줄씩은 빼고)
        {
            auto count = 0;

            for (int y = 1; y < image.getHeight() - 1; ++y)
                count += image.getPixelAt (x, y) != ui::theme().well ? 1 : 0;

            return count;
        };

        const auto quiet = drawnIn (100), loud = drawnIn (300), silent = drawnIn (500);
        report << "bar columns drawn: quiet " << quiet << ", loud " << loud << ", silent " << silent << " of " << image.getHeight() << " px\n";
        expect (bar.hasWaveform() && loud > 40 && quiet < loud / 4 && quiet >= silent && silent >= 1,
                "the progress bar draws the waveform taller where the track is louder");
        expect (session.isTrackOfScore() && drawnIn (50) == image.getHeight() - 2, "the bar lines of the song's score are drawn over it");

        bar.setState (3.0, 6.0, 0.0, 0.0, false);
        image = bar.createComponentSnapshot (bar.getLocalBounds(), true, 1.0f);
        expect (image.getPixelAt (260, 32) != image.getPixelAt (340, 32) && image.getPixelAt (260, 12) != image.getPixelAt (340, 12),
                "the played side and the rest are drawn in different colours");

        // 재생 중에는 재생선이 지나간 곳만 다시 그린다. 그곳만 다시 그린 그림이 통째로 그린 그림과 같아야 한다.
        // 가운데(파형의 큰 구간, 반복 구간의 시작 2.45초, 마디선 2.5초가 든 곳)와 둥근 양 끝에서, 화면 배율마다 본다.
        const auto sameImage = [] (const juce::Image& first, const juce::Image& second)
        {
            if (first.getBounds() != second.getBounds() || first.getFormat() != second.getFormat())
                return false;

            const juce::Image::BitmapData a (first, juce::Image::BitmapData::readOnly), b (second, juce::Image::BitmapData::readOnly);
            const auto lineBytes = static_cast<std::size_t> (a.width) * static_cast<std::size_t> (a.pixelStride);

            for (int y = 0; y < a.height; ++y)
                if (std::memcmp (a.getLinePointer (y), b.getLinePointer (y), lineBytes) != 0)
                    return false;

            return true;
        };

        struct Move { double from, to; };
        auto patchedRight = true;

        for (const auto scale : { 1.0f, 1.25f, 1.5f, 2.0f })
        {
            for (const auto move : { Move { 2.4, 2.6 }, Move { 0.0, 0.03 }, Move { 5.96, 6.0 } })
            {
                bar.setState (move.from, 6.0, 2.45, 4.5, true);
                auto patched = bar.createComponentSnapshot (bar.getLocalBounds(), true, scale);
                const auto crossed = bar.areaBetween (move.from, move.to).getIntersection (bar.getLocalBounds());
                bar.setState (move.to, 6.0, 2.45, 4.5, true);
                const auto whole = bar.createComponentSnapshot (bar.getLocalBounds(), true, scale);
                const auto changed = ! sameImage (patched, whole);

                // 창에서는 그 자리에 깔린 화면이 먼저 다시 그려진다. 여기서는 비운다.
                patched.clear ((crossed.toFloat() * scale).getSmallestIntegerContainer());

                {
                    juce::Graphics g (patched);
                    g.addTransform (juce::AffineTransform::scale (scale));
                    g.reduceClipRegion (crossed);
                    bar.paintEntireComponent (g, true);
                }

                if (! (changed && crossed.getWidth() < 60 && sameImage (patched, whole)))
                {
                    patchedRight = false;
                    report << "not the same picture: scale " << scale << ", playhead from " << move.from << " s to " << move.to << " s\n";
                }
            }
        }

        expect (patchedRight, "repainting only what the playhead crossed gives the same picture as painting the bar whole");

        // 그리는 데 걸리는 시간 (재생 중에는 재생선이 지나간 곳만 다시 그린다. 이것은 통째로 그릴 때다)
        const auto paintStart = juce::Time::getMillisecondCounterHiRes();

        for (int i = 0; i < 20; ++i)
            image = bar.createComponentSnapshot (bar.getLocalBounds(), true, 1.0f);

        report << "bar painted whole (600 x 64): " << juce::String ((juce::Time::getMillisecondCounterHiRes() - paintStart) / 20.0, 2) << " ms\n";

        // 곡을 닫으면 파형도 없어진다.
        session.unloadTrack();
        bar.update (session);
        expect (session.getTrackWaveform() == nullptr && ! bar.hasWaveform(), "closing the track clears the waveform");
    }

    // 파형을 만드는 데 걸리는 시간: 곡을 열 때 화면 스레드에서 곡을 한 번 훑는다 (곡 파일을 읽는 시간에 더해진다).
    {
        hvd::TrackData longTrack;
        longTrack.samples.resize (static_cast<std::size_t> (240 * 44100) * 2);
        auto seed = 12345u;

        for (auto& sample : longTrack.samples)
            sample = static_cast<std::int16_t> ((seed = seed * 1664525u + 1013904223u) >> 16);

        const auto start = juce::Time::getMillisecondCounterHiRes();
        const auto wave = hvd::makeTrackWaveform (longTrack);
        report << "waveform of a 4 min track: " << juce::String (juce::Time::getMillisecondCounterHiRes() - start, 1) << " ms ("
               << static_cast<int> (wave.size()) << " bins)\n";
    }

    return ok;
}

} // namespace selftest
