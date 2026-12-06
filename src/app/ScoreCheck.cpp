// 자체 검사의 한 부분: 악보 (ScoreCheck.h). 부분마다 파일 하나이고 여기서 차례로 부른다 (ScoreCheckSupport.h).

#include "ScoreCheck.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include "ScoreCheckSupport.h"

namespace
{

bool writeTone (const juce::File& file, double seconds, double frequency)
{
    constexpr double sampleRate = 44100.0;
    const auto frames = static_cast<int> (seconds * sampleRate);
    juce::AudioBuffer<float> buffer (2, frames);

    for (int i = 0; i < frames; ++i)
    {
        const auto value = 0.4f * static_cast<float> (std::sin (6.283185307179586 * frequency * i / sampleRate));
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

} // namespace

//==============================================================================
bool checkScores (const juce::File& temp, juce::String& report)
{
    report << "\n[scores]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto root = temp.getChildFile ("scores check");
    const auto kitFolder = root.getChildFile ("kits").getChildFile ("default");
    const auto keymapFile = root.getChildFile ("keymaps").getChildFile ("test.json");
    const auto song = root.getChildFile ("music").getChildFile ("score song.wav");
    const auto other = root.getChildFile ("music").getChildFile ("other song.wav");
    const auto scoresFolder = root.getChildFile ("scores");

    kitFolder.getChildFile ("samples").createDirectory();
    keymapFile.getParentDirectory().createDirectory();
    song.getParentDirectory().createDirectory();

    const auto written = writeTone (kitFolder.getChildFile ("samples").getChildFile ("tone.wav"), 0.1, 220.0)
                      && kitFolder.getChildFile ("kit.json").replaceWithText (R"({"name": "small", "pads": [
                             {"id": "kick", "name": "Kick", "samples": ["samples/tone.wav"]},
                             {"id": "snare", "name": "Snare", "samples": ["samples/tone.wav"]},
                             {"id": "hihat_closed", "name": "Hat", "samples": ["samples/tone.wav"]},
                             {"id": "crash1", "name": "Crash", "samples": ["samples/tone.wav"]}]})")
                      && keymapFile.replaceWithText (R"({"name": "test", "tempo": 120, "bindings": [{"key": "Space", "pad": "kick", "velocity": 1.0}]})")
                      && writeTone (song, 12.0, 440.0) && writeTone (other, 6.0, 330.0);
    expect (written, "a small kit and two songs are written");

    // 부분마다 차례로 돈다. 앞 부분이 만든 것을 뒤 부분이 쓴다 (ScoreCheckSupport.h).
    ScoreCheckContext context { report, ok, root, kitFolder, keymapFile, song, other, scoresFolder };
    checkScoreFiles (context);
    checkScoreStore (context);
    checkScorePages (context);
    checkRecordingBasis (context);
    return checkScoreLive (context);
}
