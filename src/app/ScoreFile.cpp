#include "ScoreFile.h"

#include "Json.h"
#include "core/ScoreEdit.h"

namespace
{

juce::String quoted (const std::string& text)
{
    return juce::JSON::toString (juce::var (juce::String (juce::CharPointer_UTF8 (text.c_str()))), true);
}

/** 쓸데없는 0을 떼고 적는다: 1, 0.9, 123.45 */
juce::String number (double value, int decimals)
{
    auto text = juce::String (value, decimals);

    if (text.containsChar ('.'))
    {
        while (text.endsWithChar ('0'))
            text = text.dropLastCharacters (1);

        if (text.endsWithChar ('.'))
            text = text.dropLastCharacters (1);
    }

    return text;
}

} // namespace

juce::String scoreToJson (const hvd::Score& score)
{
    juce::String text;
    text.preallocateBytes (score.notes.size() * 32 + 1024);

    text << "{\n"
         << "  \"version\": 1,\n"
         << "  \"name\": " << quoted (score.name) << ",\n";

    if (score.hasSong())
        text << "  \"song\": { \"file\": " << quoted (score.songFile) << ", \"size\": " << juce::String (score.songSize)
             << ", \"seconds\": " << number (score.songSeconds, 3) << " },\n";

    text << "  \"beatsPerBar\": " << score.beatsPerBar() << ",\n";

    if (score.compound)
        text << "  \"compound\": true,\n";    // 겹박자 (6/8, 9/8, 12/8). 홑박자면 적지 않는다

    text << "  \"tempo\": [";

    const auto& anchors = score.tempo.getAnchors();

    for (std::size_t i = 0; i < anchors.size(); ++i)
        text << (i > 0 ? ", " : "") << "{ \"seconds\": " << number (anchors[i].seconds, 6) << ", \"beat\": " << number (anchors[i].beat, 6)
             << ", \"bpm\": " << number (anchors[i].bpm, 6) << " }";

    text << "],\n"
         << "  \"bars\": " << score.barCount() << ",\n"
         << "  \"marks\": [";

    for (std::size_t i = 0; i < score.marks.size(); ++i)
        text << (i > 0 ? ", " : "") << "[" << score.marks[i].bar << ", " << quoted (score.marks[i].text) << "]";

    text << "],\n";

    // 크레센도·디크레센도: [처음 틱, 끝 틱, 1(크레센도) 또는 -1(디크레센도)]. 없으면 적지 않는다.
    if (! score.hairpins.empty())
    {
        text << "  \"hairpins\": [";

        for (std::size_t i = 0; i < score.hairpins.size(); ++i)
            text << (i > 0 ? ", " : "") << "[" << juce::String (score.hairpins[i].from) << ", " << juce::String (score.hairpins[i].to) << ", "
                 << (score.hairpins[i].louder ? 1 : -1) << "]";

        text << "],\n";
    }

    text << "  \"notes\": [\n";

    for (std::size_t i = 0; i < score.notes.size(); ++i)
    {
        const auto& note = score.notes[i];
        text << "    [" << juce::String (note.tick) << ", " << quoted (note.pad) << ", " << number (note.velocity, 3);

        if (note.flags != 0 || ! note.extras.empty())
            text << ", " << static_cast<int> (note.flags);

        if (! note.extras.empty())
        {
            text << ", [";

            for (std::size_t e = 0; e < note.extras.size(); ++e)
                text << (e > 0 ? ", " : "") << "[" << number (note.extras[e].afterMs, 1) << ", " << number (note.extras[e].velocity, 3) << "]";

            text << "]";
        }

        text << "]" << (i + 1 < score.notes.size() ? ",\n" : "\n");
    }

    text << "  ]\n}\n";
    return text;
}

bool scoreFromJson (const juce::String& text, hvd::Score& score)
{
    juce::var parsed;

    // var::isObject()는 배열에도 참이다. 객체인지는 이렇게 본다.
    if (juce::JSON::parse (text, parsed).failed() || parsed.getDynamicObject() == nullptr)
        return false;

    hvd::Score read;
    read.name = parsed["name"].toString().toStdString();

    if (const auto& song = parsed["song"]; song.getDynamicObject() != nullptr)
    {
        read.songFile = song["file"].toString().toStdString();
        read.songSize = static_cast<juce::int64> (song["size"]);
        read.songSeconds = json::numberOr (song["seconds"], 0.0);
    }

    std::vector<hvd::TempoAnchor> anchors;

    if (const auto* list = parsed["tempo"].getArray())
        for (const auto& item : *list)
            if (item.getDynamicObject() != nullptr)
                anchors.push_back ({ json::numberOr (item["seconds"], 0.0), json::numberOr (item["beat"], 0.0), json::numberOr (item["bpm"], 0.0) });

    read.tempo.setAnchors (std::move (anchors));    // 템포가 0 이하인 기준점은 버려진다

    if (! read.tempo.isValid())
        read.tempo = hvd::TempoMap (120.0, 0.0);

    read.tempo.beatsPerBar = juce::jlimit (1, 16, static_cast<int> (json::numberOr (parsed["beatsPerBar"], 4.0)));
    read.compound = static_cast<bool> (parsed["compound"]);
    read.numBars = juce::jmax (0, static_cast<int> (json::numberOr (parsed["bars"], 0.0)));

    if (const auto* marks = parsed["marks"].getArray())
    {
        for (const auto& item : *marks)
            if (const auto* fields = item.getArray(); fields != nullptr && fields->size() >= 2)
                read.marks.push_back ({ static_cast<int> (fields->getReference (0)), fields->getReference (1).toString().toStdString() });

        std::stable_sort (read.marks.begin(), read.marks.end(), [] (const hvd::ScoreMark& a, const hvd::ScoreMark& b) { return a.bar < b.bar; });
    }

    if (const auto* hairpins = parsed["hairpins"].getArray())
    {
        // 겹치거나 너무 짧은 것은 addHairpin이 걸러 준다.
        for (const auto& item : *hairpins)
            if (const auto* fields = item.getArray(); fields != nullptr && fields->size() >= 3)
                hvd::addHairpin (read, static_cast<juce::int64> (fields->getReference (0)), static_cast<juce::int64> (fields->getReference (1)),
                                 static_cast<int> (fields->getReference (2)) > 0);
    }

    if (const auto* notes = parsed["notes"].getArray())
    {
        read.notes.reserve (static_cast<std::size_t> (notes->size()));

        for (const auto& item : *notes)
        {
            const auto* fields = item.getArray();

            if (fields == nullptr || fields->size() < 2 || fields->getReference (1).toString().isEmpty())
                continue;

            hvd::ScoreNote note;
            note.tick = static_cast<juce::int64> (fields->getReference (0));
            note.pad = fields->getReference (1).toString().toStdString();
            note.velocity = fields->size() > 2 ? juce::jlimit (0.0f, 1.0f, static_cast<float> (json::numberOr (fields->getReference (2), 1.0))) : 1.0f;
            note.flags = fields->size() > 3 ? static_cast<std::uint8_t> (static_cast<int> (fields->getReference (3)) & 0xff) : std::uint8_t { 0 };

            if (fields->size() > 4)
                if (const auto* extras = fields->getReference (4).getArray())
                    for (const auto& extra : *extras)
                        if (const auto* pair = extra.getArray(); pair != nullptr && pair->size() >= 2)
                            note.extras.push_back ({ static_cast<float> (json::numberOr (pair->getReference (0), 0.0)),
                                                     juce::jlimit (0.0f, 1.0f, static_cast<float> (json::numberOr (pair->getReference (1), 1.0))) });

            read.notes.push_back (std::move (note));
        }
    }

    read.sortNotes();
    score = std::move (read);
    return true;
}

bool readScoreFile (const juce::File& file, hvd::Score& score)
{
    return file.existsAsFile() && scoreFromJson (file.loadFileAsString(), score);
}

bool writeScoreFile (const juce::File& file, const hvd::Score& score)
{
    file.getParentDirectory().createDirectory();
    return json::writeTextSafely (file, scoreToJson (score));
}
