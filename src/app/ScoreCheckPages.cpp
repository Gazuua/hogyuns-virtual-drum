// 악보 검사(checkScores)의 한 부분: 5. 화면.

#include "ScoreCheckSupport.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>

#include "PlayPage.h"
#include "ScoreControls.h"
#include "ScoreDemo.h"
#include "ScorePage.h"
#include "ScoreSheet.h"
#include "core/ScoreEdit.h"
#include "core/ScoreLayout.h"
#include "core/ScorePerform.h"

namespace
{

/** 종이 악보 PDF를 읽어 본 것. ScoreSheet가 적는 꼴만 안다 (PDF를 두루 읽지는 못한다). */
struct SheetPdf
{
    bool wellFormed = false;     // "%PDF-"로 시작해 "%%EOF"로 끝나고, 객체의 자리를 적은 표(xref)가 객체마다 제자리를 가리킨다
    int numObjects = 0;
    int numPages = 0;            // 쪽 묶음에 적힌 쪽 수
    int numImages = 0;
    int width = 0, height = 0;   // 첫 그림의 크기
    int channels = 0;            // 1(DeviceGray) 또는 3(DeviceRGB)
    juce::int64 unpacked = 0;    // 첫 그림의 화소를 풀었을 때의 바이트 수
};

SheetPdf readSheetPdf (const juce::File& file)
{
    SheetPdf pdf;
    juce::MemoryBlock block;

    if (! file.loadFileAsData (block))
        return pdf;

    const std::string data (static_cast<const char*> (block.getData()), block.getSize());

    const auto isAt = [&data] (long long at, const std::string& text)
    {
        return at >= 0 && static_cast<std::size_t> (at) + text.size() <= data.size() && data.compare (static_cast<std::size_t> (at), text.size(), text) == 0;
    };

    const auto numberAfter = [&data] (const std::string& key, std::size_t from) -> long long
    {
        const auto at = data.find (key, from);
        return at == std::string::npos ? -1 : std::atoll (data.c_str() + at + key.size());
    };

    // 꼬리말의 startxref가 표의 자리다. 표의 한 줄은 20바이트이고 맨 앞 열 자리가 그 객체의 자리다.
    const auto tableAt = data.rfind ("startxref\n") != std::string::npos ? numberAfter ("startxref\n", data.rfind ("startxref\n")) : -1;
    pdf.wellFormed = isAt (0, "%PDF-") && isAt (static_cast<long long> (data.size()) - 6, "%%EOF\n") && isAt (tableAt, "xref\n0 ");

    if (pdf.wellFormed)
    {
        const auto count = static_cast<int> (numberAfter ("xref\n0 ", static_cast<std::size_t> (tableAt)));
        const auto entries = static_cast<long long> (data.find ('\n', static_cast<std::size_t> (tableAt) + 5)) + 1;
        pdf.numObjects = count - 1;
        pdf.wellFormed = count > 1 && isAt (entries, "0000000000 65535 f \n") && isAt (entries + 20LL * count, "trailer\n");

        for (int object = 1; object < count && pdf.wellFormed; ++object)
        {
            const auto entry = entries + 20LL * object;
            pdf.wellFormed = isAt (entry + 10, " 00000 n \n") && isAt (std::atoll (data.c_str() + entry), std::to_string (object) + " 0 obj\n");
        }
    }

    pdf.numPages = static_cast<int> (numberAfter ("/Type /Pages /Count ", 0));

    for (auto at = data.find ("/Subtype /Image"); at != std::string::npos; at = data.find ("/Subtype /Image", at + 1))
        ++pdf.numImages;

    if (const auto image = data.find ("/Subtype /Image"); image != std::string::npos)
    {
        pdf.width = static_cast<int> (numberAfter ("/Width ", image));
        pdf.height = static_cast<int> (numberAfter ("/Height ", image));

        if (const auto space = data.find ("/ColorSpace ", image); space != std::string::npos)
            pdf.channels = isAt (static_cast<long long> (space) + 12, "/DeviceGray") ? 1 : isAt (static_cast<long long> (space) + 12, "/DeviceRGB") ? 3 : 0;

        const auto length = numberAfter ("/Length ", image);
        const auto streamAt = data.find ("stream\n", image);

        if (length > 0 && streamAt != std::string::npos && isAt (static_cast<long long> (streamAt) + 7 + length, "\nendstream"))
        {
            juce::MemoryInputStream packed (data.data() + streamAt + 7, static_cast<std::size_t> (length), false);
            juce::GZIPDecompressorInputStream unpacker (&packed, false, juce::GZIPDecompressorInputStream::zlibFormat);
            juce::MemoryOutputStream pixels;
            pixels.writeFromInputStream (unpacker, -1);
            pdf.unpacked = static_cast<juce::int64> (pixels.getDataSize());
        }
    }

    return pdf;
}

} // namespace

void checkScorePages (ScoreCheckContext& context)
{
    auto& report = context.report;
    const auto expect = [&context] (bool condition, const juce::String& what) { context.expect (condition, what); };
    const auto& root = context.root;
    const auto& song = context.song;
    const auto& other = context.other;
    auto& session = *context.session;
    const auto& scores = session.getScores();

    //==============================================================================
    // 5. 화면: 악보 화면이 악보를 그리고 박자 고치기 버튼이 악보를 고친다. 연주 화면은 그 곡을 틀면 악보 줄을 보인다.
    {
        session.addScore (makeDemoScore (song), "demo");
        expect (session.loadTrack (song).isEmpty() && scores.getCurrentName() == "demo" && session.isTrackOfScore(),
                "the newest score of a song is the one chosen when the song is opened");

        ScorePage page (session);
        page.setSize (1100, 640);
        page.tick();
        expect (page.findRecentTakes().size() == 1, "the score page finds the takes of the log folder to bring in");
        const auto drawn = page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f);
        expect (drawn.isValid() && page.getScoreView().isVisible(), "the score page draws a score");

        // 조판: 마디마다 박 넷, 음표가 있는 박에는 기둥이 있고 없는 박에는 쉼표가 있다.
        const auto bars = hvd::layoutBars (*scores.getCurrent(), 0, scores.getCurrent()->barCount());
        auto laidOut = bars.size() == 48;
        auto numHeads = 0;

        for (const auto& bar : bars)
        {
            laidOut = laidOut && bar.beats.size() == 4;

            for (const auto& beat : bar.beats)
            {
                laidOut = laidOut && (! beat.chords.empty() || ! beat.rests.empty());

                for (const auto& chord : beat.chords)
                    numHeads += static_cast<int> (chord.heads.size());
            }
        }

        expect (laidOut && numHeads == static_cast<int> (scores.getCurrent()->notes.size()), "every note of the score is laid out, every beat has notes or a rest");

        // 종이 악보 (⋯ 메뉴의 [내보내기]): 보기 악보를 A4 쪽들에 나눠 PDF와 그림으로 내보낸다.
        {
            // 쪽 나누기는 그리지 않고 셈한다. 48마디를 네 마디씩 놓으면 열두 줄이고, 첫 쪽에는 제목만큼 덜 들어가 두 쪽이 된다.
            const auto layout = scoresheet::layoutFor (48, 4);
            const auto paper = scoresheet::pageSize();
            auto onPaper = layout.pages.size() == 2;

            for (int p = 0; p < static_cast<int> (layout.pages.size()); ++p)
            {
                const auto tops = layout.rowTops (p);
                onPaper = onPaper && ! tops.empty() && static_cast<int> (tops.size()) == layout.pages[static_cast<std::size_t> (p)].numRows
                                  && tops.front() > 0.0f && tops.back() + layout.rowHeight < paper.y;

                for (std::size_t i = 1; i < tops.size(); ++i)
                    onPaper = onPaper && tops[i] - tops[i - 1] >= layout.rowHeight;
            }

            expect (layout.numRows == 12 && onPaper && layout.pages[0].numRows == layout.rowsOnFirstPage && layout.rowsOnFirstPage < layout.rowsOnOtherPages
                        && layout.pages[1].firstRow == layout.pages[0].numRows && layout.pages[0].numRows + layout.pages[1].numRows == 12
                        && layout.rowTops (0).front() > layout.rowTops (1).front(),
                    "48 bars at four to a row are twelve rows on two pages of paper: fewer on the first (under the title), no row off the page");

            const auto split = [] (int rows, int onFirst, int onOthers)
            {
                juce::StringArray pages;

                for (const auto& page : scoresheet::splitRows (rows, onFirst, onOthers))
                    pages.add (juce::String (page.firstRow) + "+" + juce::String (page.numRows));

                return pages.joinIntoString (" ");
            };

            expect (split (12, 10, 11) == "0+10 10+2" && split (32, 10, 11) == "0+10 10+11 21+11" && split (10, 10, 11) == "0+10" && split (1, 10, 11) == "0+1",
                    "rows fill the first page and then the others");
            expect (split (11, 10, 11) == "0+9 9+2" && split (22, 10, 11) == "0+10 10+10 20+2" && split (3, 2, 2) == "0+2 2+1",
                    "a last page of one row takes a row from the page before (when that page has three or more)");

            const auto many = scoresheet::layoutFor (48, 8), few = scoresheet::layoutFor (48, 2);
            expect (many.numRows == 6 && many.scale < 1.0f && many.rowHeight < layout.rowHeight && few.numRows == 24 && few.scale == 1.0f
                        && few.rowHeight > layout.rowHeight && few.rowHeight < 1.2f * layout.rowHeight && scoresheet::layoutFor (1, 4).pages.size() == 1,
                    "more bars to a row are drawn smaller; fewer bars get wider bars and notes only a little larger");

            // PDF: 쪽마다 그 쪽의 그림 하나 (A4, 200dpi). 객체의 자리를 적은 표가 맞아야 읽힌다.
            const auto pdfFile = root.getChildFile ("sheet.pdf");
            scoresheet::Result made;
            const auto began = juce::Time::getMillisecondCounterHiRes();
            const auto pdfError = session.exportScoreAsPdf (pdfFile, &made);
            const auto pdfMs = juce::Time::getMillisecondCounterHiRes() - began;
            const auto pdf = readSheetPdf (pdfFile);

            report << "a paper score as a PDF: " << (pdfError.isEmpty() ? juce::String ("written") : pdfError) << ", " << static_cast<int> (pdfFile.getSize() / 1024)
                   << " KB, " << pdf.numPages << " pages, " << pdf.numObjects << " objects, pictures of " << pdf.width << " x " << pdf.height << " x " << pdf.channels
                   << ", in " << juce::roundToInt (pdfMs) << " ms\n";
            expect (pdfError.isEmpty() && made.numPages == 2 && made.numRows == 12 && made.files.size() == 1 && made.files[0] == pdfFile
                        && pdf.wellFormed && pdf.numPages == 2 && pdf.numImages == 2,
                    "the chosen score goes out as a PDF of two pages, its table of objects pointing at every object");
            expect (pdf.width == 1654 && pdf.height == 2339 && pdf.channels == 3 && pdf.unpacked == 1654LL * 2339 * 3,
                    "a page is a picture of A4 at 200 dpi: its pixels unpack to width x height x 3 (coloured heads)");

            // 악보 화면에서 고른 것을 따른다: 한 줄의 마디 수, 음표 색 (색이 없으면 회색 한 채널로 적는다).
            session.setSetting ("scoreColours", false);
            session.setSetting ("scoreBarsPerRow", 2);
            const auto plainError = session.exportScoreAsPdf (pdfFile, &made);
            const auto plain = readSheetPdf (pdfFile);
            session.setSetting ("scoreColours", true);
            session.setSetting ("scoreBarsPerRow", 4);
            expect (plainError.isEmpty() && made.numRows == 24 && made.numPages == static_cast<int> (few.pages.size()) && made.numPages > 2
                        && plain.wellFormed && plain.numPages == made.numPages && plain.channels == 1 && plain.unpacked == 1654LL * 2339,
                    "it follows the score page: two bars to a row make more pages, and with no coloured heads the pictures are grey");

            // 그림: 쪽마다 PNG 한 장. 여러 쪽이면 이름에 쪽 번호가 붙고, 그 이름으로 전에 내보낸 한 장짜리는 치운다.
            const auto pngFile = root.getChildFile ("sheet.png");
            const auto firstPng = root.getChildFile ("sheet-1.png"), secondPng = root.getChildFile ("sheet-2.png");
            pngFile.replaceWithText ("an older picture");
            const auto pngError = session.exportScoreAsImages (pngFile, &made);
            const auto picture = juce::ImageFileFormat::loadFrom (firstPng);
            auto inked = 0;

            for (int y = 0; y < picture.getHeight(); ++y)
                inked += picture.getPixelAt (picture.getWidth() / 2, y).getBrightness() < 0.2f ? 1 : 0;

            report << "a paper score as pictures: " << (pngError.isEmpty() ? juce::String ("written") : pngError) << ", " << made.files.size() << " files, "
                   << picture.getWidth() << " x " << picture.getHeight() << ", " << inked << " dark pixels down the middle of the first page\n";
            expect (pngError.isEmpty() && made.files.size() == 2 && made.files[0] == firstPng && made.files[1] == secondPng && ! pngFile.exists()
                        && picture.isValid() && picture.getWidth() == 1240 && picture.getHeight() == 1754
                        && juce::ImageFileFormat::loadFrom (secondPng).getBounds() == picture.getBounds(),
                    "and as a PNG for each page (A4 at 150 dpi, 1240 x 1754), numbered when there are several");
            expect (picture.isValid() && picture.getPixelAt (4, 4) == juce::Colours::white && inked >= 5 * layout.pages[0].numRows,
                    "white paper, black ink: the five lines of every row cross the middle of the page");

            // 한 마디짜리 악보: 한 쪽. 그림은 고른 이름 그대로 한 장이다.
            hvd::Score oneBar;
            oneBar.tempo = hvd::TempoMap (100.0, 0.0);
            oneBar.numBars = 1;
            oneBar.notes.push_back ({ 0, "kick", 1.0f, 0, {} });

            scoresheet::Options sheetOptions;
            sheetOptions.title = "one bar";
            const auto onePdf = scoresheet::writePdf (oneBar, sheetOptions, root.getChildFile ("one bar.pdf"));
            const auto onePng = scoresheet::writeImages (oneBar, sheetOptions, root.getChildFile ("one bar.png"));
            const auto one = readSheetPdf (root.getChildFile ("one bar.pdf"));
            expect (onePdf.error.isEmpty() && onePdf.numPages == 1 && onePdf.numRows == 1 && one.wellFormed && one.numPages == 1 && one.numImages == 1
                        && onePng.error.isEmpty() && onePng.files.size() == 1 && juce::ImageFileFormat::loadFrom (root.getChildFile ("one bar.png")).getWidth() == 1240
                        && ! root.getChildFile ("one bar-1.png").exists(),
                    "a score of one bar is one page, and its picture keeps the name it was given");

            // 쓸 수 없는 자리 (파일 아래)
            const auto nowhere = pdfFile.getChildFile ("under a file.pdf");
            expect (scoresheet::writePdf (oneBar, sheetOptions, nowhere).error.isNotEmpty()
                        && scoresheet::writeImages (oneBar, sheetOptions, nowhere.withFileExtension ("png")).error.isNotEmpty() && pdfFile.existsAsFile(),
                    "a place that cannot be written says so");
        }

        page.scaleTempo (2.0);
        expect (std::abs (scores.getCurrent()->tempo.bpmAt (0.0) - 240.0) < 1.0e-6, "the double tempo button doubles the tempo of the score");
        page.scaleTempo (0.5);
        page.shiftBarLines (1);
        expect (scores.getCurrent()->barCount() == 49, "the bar line button moves the bar lines");
        page.shiftBarLines (-1);

        // 버튼은 화면 바로 아래에 있지 않을 수 있다 (도구 줄 · 작은 창의 부품 안). 보이는 것만 찾는다.
        const std::function<juce::TextButton* (juce::Component&, const juce::String&)> findButton = [&findButton] (juce::Component& parent, const juce::String& text) -> juce::TextButton*
        {
            for (auto* child : parent.getChildren())
            {
                if (! child->isVisible())
                    continue;

                if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == text)
                    return button;

                if (auto* inside = findButton (*child, text))
                    return inside;
            }

            return nullptr;
        };

        const auto press = [&findButton] (juce::Component& parent, const char* text)
        {
            auto* button = findButton (parent, juce::String::fromUTF8 (text));

            if (button == nullptr || ! button->isEnabled() || button->onClick == nullptr)
                return false;

            button->onClick();
            return true;
        };

        // [박자 고치기] 작은 창: 템포 두 배 · 절반, 마디줄 한 박 늦게 · 일찍, 되돌리기. 누를 때마다 머리 글이 바뀌고 창은 그대로다.
        {
            TempoFixPanel fix (session);
            fix.setSize (fix.getWidth(), fix.getHeight());
            fix.onScaleTempo = [&page] (double factor) { page.scaleTempo (factor); };
            fix.onShiftBarLines = [&page] (int beats) { page.shiftBarLines (beats); };
            fix.onUndo = [&page] { page.undo(); };

            const auto firstSummary = fix.getSummary();
            const auto doubled = press (fix, "두 배") && std::abs (scores.getCurrent()->tempo.bpmAt (0.0) - 240.0) < 1.0e-6 && fix.getSummary().startsWith ("240 BPM");
            const auto undone = press (fix, "되돌리기") && std::abs (scores.getCurrent()->tempo.bpmAt (0.0) - 120.0) < 1.0e-6 && fix.getSummary() == firstSummary;
            const auto firstDownbeat = [&scores]
            {
                // 곡의 처음(0초) 뒤 첫 마디줄의 자리 (작은 창의 "첫 박"과 같은 셈)
                const auto* now = scores.getCurrent();
                const auto bar = std::max (0.0, std::ceil (now->tickOfSeconds (0.0) / now->ticksPerBar() - 1.0e-9));
                return now->secondsOfTick (bar * now->ticksPerBar());
            };
            const auto firstBeat = firstDownbeat();
            const auto barsBefore = scores.getCurrent()->barCount();
            const auto later = press (fix, "한 박 늦게");
            const auto movedLater = firstDownbeat() > firstBeat + 0.4;
            press (fix, "되돌리기");
            report << "the tempo fix panel: " << firstSummary << ", first beat " << juce::String (firstBeat, 2) << " s, doubled " << (int) doubled
                   << ", undone " << (int) undone << ", later " << (int) later << " (" << juce::String (firstDownbeat(), 2) << " s), moved " << (int) movedLater << ", bars "
                   << scores.getCurrent()->barCount() << " \n";
            expect (firstSummary.startsWith ("120 BPM") && firstSummary.contains (juce::String::fromUTF8 ("첫 박")) && doubled && undone && later && movedLater
                        && scores.getCurrent()->barCount() == barsBefore && std::abs (firstDownbeat() - firstBeat) < 1.0e-9,
                    "the tempo fix panel doubles the tempo, moves the bar lines a beat later, and undoes, telling the tempo and the first beat");
        }

        // 악보 화면은 다 보이는 줄만 그린다: 줄 수 × 줄 높이 + 아래 여백이 악보 칸에 들어간다 (잘린 줄이 없다).
        {
            auto& view = page.getScoreView();
            const auto space = view.getStaffSpace();
            const auto rows = view.getNumVisibleRows();
            report << "the score page shows " << rows << " whole rows at a staff space of " << juce::String (space, 2) << " px in " << view.getHeight() << " px\n";
            expect (rows >= 2 && space <= 12.0f && static_cast<float> (rows) * 13.4f * space + space <= static_cast<float> (view.getHeight()) + 0.5f,
                    "the score page draws only rows that fit whole, down to the hairpin lane");

            // 재생선이 마디의 첫머리에 있으면 그 마디 번호는 재생선 오른쪽으로 비킨다.
            view.setPlayhead (3840.0, false);
            const auto dodged = view.getDodgedBar();
            view.setPlayhead (3840.0 + 1920.0, false);
            expect (dodged == 1 && view.getDodgedBar() == -1, "the bar number moves aside while the playhead is on it");
            page.tick();

            // 위치 막대: 넘길 줄이 있으면 보이고, 누른 자리로 넘긴다 (아래 끝 → 마지막 줄들, 위 끝 → 처음).
            const auto firstBefore = view.getFirstRow();
            const auto scrollerShown = page.isRowScrollerShown();
            page.pressRowScroller (1.0e6f);
            const auto atEnd = view.getFirstRow();
            page.pressRowScroller (0.0f);
            const auto atStart = view.getFirstRow();
            view.setFirstRow (firstBefore);
            report << "the row scroller: shown " << (int) scrollerShown << ", " << view.getNumRows() << " rows, pressed at the end " << atEnd << ", at the start " << atStart << "\n";
            expect (scrollerShown && atEnd > 0 && atEnd == view.getNumRows() - view.getNumVisibleRows() && atStart == 0,
                    "the row scroller beside the score shows when not every row fits, and pressing it scrolls there");
        }

        // 박자 고치기 창의 첫 박은 옮긴 마디줄을 따라간다. 보기 악보는 첫 박이 곡의 2초이고 첫 박에 음표가 있어서,
        // 마디줄을 한 박 늦추면 앞에 마디가 하나 생긴다 (그래도 첫 박은 0.5초 늦어진 것으로 보여야 한다).
        {
            session.addScore (makeDemoScore (song), "first beat");
            page.tick();
            auto memory = std::make_shared<FirstBeatMemory>();
            std::unique_ptr<TempoFixPanel> fix;

            const auto open = [&]
            {
                fix = std::make_unique<TempoFixPanel> (session, memory);
                fix->setSize (fix->getWidth(), fix->getHeight());
                fix->onScaleTempo = [&page] (double factor) { page.scaleTempo (factor); };
                fix->onShiftBarLines = [&page] (int beats) { page.shiftBarLines (beats); };
                fix->onUndo = [&page] { page.undo(); };
            };

            const auto at = [&fix] { return fix->getFirstBeat().value_or (-99.0); };
            const auto near = [] (double a, double b) { return std::abs (a - b) < 1.0e-6; };

            open();
            const auto start = at();
            const auto barsBefore = scores.getCurrent()->barCount();
            press (*fix, "한 박 늦게");
            const auto later = at();
            const auto laterSummary = fix->getSummary();
            const auto barsLater = scores.getCurrent()->barCount();
            press (*fix, "한 박 늦게");
            const auto later2 = at();

            for (int i = 0; i < 3; ++i)
                press (*fix, "한 박 일찍");

            const auto earlier = at();
            press (*fix, "두 배");
            const auto doubled = at();
            press (*fix, "되돌리기");
            const auto undoneDouble = at();
            press (*fix, "되돌리기");
            const auto undone = at();
            open();    // 창을 닫았다 다시 열어도 같은 첫 박
            const auto reopened = at();

            report << "the first beat of the tempo fix panel: " << juce::String (start, 2) << " s, later " << juce::String (later, 2) << " (" << laterSummary << ", bars "
                   << barsBefore << " -> " << barsLater << "), later again " << juce::String (later2, 2) << ", three earlier " << juce::String (earlier, 2)
                   << ", doubled " << juce::String (doubled, 2) << ", undone " << juce::String (undoneDouble, 2) << " and " << juce::String (undone, 2)
                   << ", opened again " << juce::String (reopened, 2) << "\n";
            expect (near (start, 2.0) && near (later, 2.5) && laterSummary.contains (juce::String::fromUTF8 ("첫 박 2.50초")) && barsLater == barsBefore + 1
                        && near (later2, 3.0) && near (earlier, 1.5),
                    "a beat later moves the first beat half a second later even when a bar is put in front; a beat earlier, earlier");
            expect (near (doubled, 1.5) && near (undoneDouble, 1.5) && near (undone, 2.0) && near (reopened, 2.0),
                    "doubling the tempo keeps the first beat, undoing goes back to the first beat shown before, and it is the same when opened again");

            // 첫 박이 곡의 0.3초: 한 박 일찍이면 곡의 처음보다 앞 (-0.20초), 다시 늦추면 0.30초.
            session.changeScore ([] (hvd::Score& score) { score.tempo = hvd::TempoMap (120.0, 0.3); });
            memory = std::make_shared<FirstBeatMemory>();
            open();
            const auto nearZero = at();
            press (*fix, "한 박 일찍");
            const auto beforeSong = at();
            const auto beforeSummary = fix->getSummary();
            press (*fix, "한 박 늦게");
            const auto back = at();
            report << "near the start of the song: " << juce::String (nearZero, 2) << " s, earlier " << beforeSummary << ", later again " << juce::String (back, 2) << "\n";
            expect (near (nearZero, 0.3) && near (beforeSong, -0.2) && beforeSummary.contains (juce::String::fromUTF8 ("첫 박 -0.20초")) && near (back, 0.3),
                    "a beat earlier from near the start of the song goes before it, not a bar later");

            fix.reset();
            session.removeScore();
            page.tick();
        }

        // 편집: 악보를 눌러 고친다. 마우스가 하는 일을 그대로 부른다 (어디를 눌렀는지는 그림이 찾고, 고치는 것은 화면이 한다).
        {
            session.addScore (makeDemoScore (song), "edit");
            page.tick();

            auto& view = page.getScoreView();
            const auto has = [&scores] (std::int64_t tick, const char* pad) { return hvd::findNote (*scores.getCurrent(), tick, pad) >= 0; };
            const auto notesBefore = scores.getCurrent()->notes.size();

            page.setEditing (true);
            expect (page.isEditing() && view.isEditing(), "the edit button turns editing on");

            // 그림의 자리: 음표가 그려진 곳은 그 음표, 빈 칸은 그 칸과 오선의 자리.
            std::int64_t tick = -1;
            auto step = 0;
            const auto kick = hvd::findNote (*scores.getCurrent(), 0, "kick");
            expect (kick >= 0 && view.noteAt (view.pointOf (0, -3)) == kick, "a point on a note finds that note");
            expect (view.noteAt (view.pointOf (240, -3)) == -1 && view.spotAt (view.pointOf (240, -3), tick, step) && tick == 240 && step == -3,
                    "a point on an empty cell finds the cell and the staff place");
            view.setGrid (3);
            expect (view.spotAt (view.pointOf (320, 1), tick, step) && tick == 320 && step == 1, "with the triplet grid the cells are thirds of a beat");
            view.setGrid (4);
            expect (view.spotAt (view.pointOf (3840 + 480, 0), tick, step) && tick == 3840 + 480 && std::abs (step) == 1,
                    "the middle line is not a place for a note: the nearest place is taken");

            // 마우스를 올린 자리 곁에 악기 이름이 뜬다: 빈 칸은 거기 놓일 악기, 음표 위는 그 음표의 악기. 세기 띠에서는 안 뜬다.
            view.hoverAt (view.pointOf (240, 1));
            const auto nameOnSpot = view.getHoverName();
            view.hoverAt (view.pointOf (0, -3));
            const auto nameOnNote = view.getHoverName();
            view.hoverAt (view.pointOf (0, -3));
            const auto hintOnNote = view.getHoverHint();
            view.hoverAt (view.lanePoint (3840 + 480));
            expect (nameOnSpot == "Snare" && nameOnNote == "Kick" && view.getHoverName().isEmpty(),
                    "the name of the instrument shows next to the place under the mouse");
            expect (hintOnNote == juce::String::fromUTF8 ("Alt+휠 소리"), "over a note it tells that Alt and the wheel change the sound");

            // 휠은 늘 줄을 넘긴다 (편집 중 음표 위에서도). Alt를 누른 채 돌리면 그 음표의 소리를 바꾼다.
            {
                const auto wheelAt = [&view] (juce::Point<float> at, bool alt, float delta)
                {
                    const auto now = juce::Time::getCurrentTime();
                    const juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(), at,
                                                  alt ? juce::ModifierKeys (juce::ModifierKeys::altModifier) : juce::ModifierKeys(),
                                                  0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &view, &view, now, at, now, 1, false);
                    view.mouseWheelMove (event, juce::MouseWheelDetails { 0.0f, delta, false, false, false });
                };

                const auto hihat = view.pointOf (480, hvd::staffPlaceOf ("hihat_closed").step);
                wheelAt (hihat, false, -0.5f);
                const auto scrolled = view.getFirstRow() == 1 && has (480, "hihat_closed");
                view.setFirstRow (0);
                wheelAt (hihat, true, 0.5f);
                expect (scrolled && view.getFirstRow() == 0 && has (480, "hihat_half") && ! has (480, "hihat_closed"),
                        "while editing the wheel scrolls even over a note, and Alt with the wheel changes the note's sound");
                page.undo();
            }

            // 넣기 → 되돌리기 → 다시 하기
            view.onSpotClicked (240, -3);
            expect (has (240, "kick") && scores.getCurrent()->notes.size() == notesBefore + 1 && scores.canUndo(), "clicking an empty cell puts a note there");
            page.undo();
            expect (! has (240, "kick") && scores.canRedo() && ! scores.canUndo(), "undo takes it out");
            page.shortcutPressed (juce::KeyPress ('y', juce::ModifierKeys::ctrlModifier, 0));
            expect (has (240, "kick") && ! scores.canRedo(), "Ctrl+Y puts it back");

            // 빼기
            view.onNoteClicked (hvd::findNote (*scores.getCurrent(), 240, "kick"));
            expect (! has (240, "kick") && scores.getCurrent()->notes.size() == notesBefore, "clicking a note takes it out");

            // 휠: 같은 자리의 다른 소리로. 오른쪽 단추: 세기 표시. 끌기: 옆 칸으로.
            view.onNoteWheeled (hvd::findNote (*scores.getCurrent(), 480, "hihat_closed"), 1);
            expect (has (480, "hihat_half") && ! has (480, "hihat_closed"), "the wheel over a note changes it to the next sound of its place");

            // 음표 메뉴가 하는 일: 세기 표시, 꾸밈음, 나눠 치기, 같은 자리의 다른 소리 (메뉴는 띄우지 않고 그 일을 부른다)
            const auto snare = hvd::findNote (*scores.getCurrent(), 960, "snare");
            const auto flagsOf = [&scores] (int note) { return static_cast<int> (scores.getCurrent()->notes[static_cast<std::size_t> (note)].flags); };
            constexpr auto marks = hvd::ScoreNote::accent | hvd::ScoreNote::flam | hvd::ScoreNote::roll;
            page.setNoteDynamics (snare, hvd::NoteDynamics::accent);
            expect (snare >= 0 && (flagsOf (snare) & hvd::ScoreNote::accent) != 0, "the note menu marks a note as an accent");
            page.setNoteGrace (snare, hvd::NoteGrace::flam);
            page.setNoteRoll (snare, hvd::NoteRoll::roll);
            expect ((flagsOf (snare) & marks) == marks, "the note menu puts a flam and a roll on a note");

            {
                // 그 음표가 내는 타격: 꾸밈음 하나, 다음 음표까지를 잘게 나눈 롤. 악센트라 1보다 세다.
                auto numStrokes = 0, numGrace = 0;
                auto loudest = 0.0f;

                for (const auto& stroke : hvd::strokesOf (*scores.getCurrent()))
                {
                    if (stroke.note == snare)
                    {
                        ++numStrokes;
                        numGrace += stroke.grace ? 1 : 0;
                        loudest = std::max (loudest, stroke.velocity);
                    }
                }

                report << "a marked note: " << numStrokes << " strokes, " << numGrace << " grace, loudest " << juce::String (loudest, 3) << "\n";
                expect (numStrokes >= 3 && numGrace == 1 && loudest > 1.0f, "a note with an accent, a flam and a roll plays a grace note and the roll, louder");
            }

            page.setNoteRoll (snare, hvd::NoteRoll::none);
            page.setNoteGrace (snare, hvd::NoteGrace::none);
            page.setNoteDynamics (snare, hvd::NoteDynamics::normal);
            expect ((flagsOf (snare) & marks) == 0, "the note menu takes the marks off again");

            page.setNotePad (hvd::findNote (*scores.getCurrent(), 480, "hihat_half"), "hihat_open");
            expect (has (480, "hihat_open") && ! has (480, "hihat_half"), "the note menu picks another sound of the same place");
            page.removeNote (hvd::findNote (*scores.getCurrent(), 480, "hihat_open"));
            expect (! has (480, "hihat_open"), "the note menu deletes a note");
            page.undo();

            // 크레센도: 오선 아래의 세기 띠를 끌면 놓이고, 오른쪽 단추는 뒤집고, 누르면 지운다.
            {
                const auto hairpins = [&scores] { return scores.getCurrent()->hairpins; };
                const auto before = hairpins().size();    // 보기 악보에 이미 놓인 것들 (뒤쪽 마디에 있다)
                expect (view.hairpinAt (view.lanePoint (3840 + 480)) == -1 && view.noteAt (view.lanePoint (3840 + 480)) == -1,
                        "the lane under the staff is not a place for notes");

                view.onHairpinDrawn (3840, 3840 + 1920, true);
                page.tick();
                expect (hairpins().size() == before + 1 && hairpins()[0].from == 3840 && hairpins()[0].to == 5760 && hairpins()[0].louder
                            && view.hairpinAt (view.lanePoint (3840 + 480)) == 0 && view.hairpinAt (view.lanePoint (5760 + 480)) == -1
                            && view.hairpinAt (view.pointOf (3840 + 480, 1)) == -1,
                        "dragging along the lane puts a crescendo there, and the view finds it under the mouse");

                // 그 구간의 타격은 여리게 시작한다
                auto softest = 2.0f;

                for (const auto& stroke : hvd::strokesOf (*scores.getCurrent()))
                    if (const auto at = scores.getCurrent()->notes[static_cast<std::size_t> (stroke.note)].tick; at >= 3840 && at < 5760)
                        softest = std::min (softest, stroke.velocity / std::max (0.01f, scores.getCurrent()->notes[static_cast<std::size_t> (stroke.note)].velocity));

                expect (softest < 0.5f, "notes under a crescendo start softer");

                view.onHairpinRightClicked (0);
                expect (hairpins().size() == before + 1 && ! hairpins()[0].louder, "the right button turns it into a decrescendo");
                page.tick();
                expect (page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid(), "the score page draws a hairpin");
                view.onHairpinClicked (0);
                expect (hairpins().size() == before, "clicking a hairpin takes it away");
            }

            // 여섯잇단 칸
            view.setGrid (6);
            expect (view.spotAt (view.pointOf (160, 1), tick, step) && tick == 160 && step == 1, "with the sextuplet grid the cells are sixths of a beat");
            view.setGrid (4);

            view.onNoteDragged (hvd::findNote (*scores.getCurrent(), 960, "snare"), 1200);
            expect (has (1200, "snare") && ! has (960, "snare"), "dragging a note sideways moves it to that cell");

            // 애매한 음표를 차례로 본다: 보기 악보에는 셋이 있다 (서른두째 마디). 짚은 음표가 차례로 바뀌고 끝에서 처음으로 돈다.
            {
                const auto isUncertain = [&scores] (int note)
                {
                    return note >= 0 && (scores.getCurrent()->notes[static_cast<std::size_t> (note)].flags & hvd::ScoreNote::uncertain) != 0;
                };

                page.tick();
                page.goToNextUncertain();
                const auto one = view.getFocusNote();
                page.goToNextUncertain();
                const auto two = view.getFocusNote();
                page.goToNextUncertain();
                const auto three = view.getFocusNote();
                page.goToNextUncertain();
                expect (isUncertain (one) && isUncertain (two) && isUncertain (three) && one < two && two < three
                            && view.getFocusNote() == one && view.getFirstRow() == 7,
                        "the uncertain notes are visited one after another, and the view goes to their bar");

                // ‹: 앞의 것으로 (처음에서는 끝으로)
                page.goToPreviousUncertain();
                const auto wrapped = view.getFocusNote();
                page.goToPreviousUncertain();
                expect (wrapped == three && view.getFocusNote() == two, "and back the other way, the first going round to the last");
                page.goToNextUncertain();

                // 음표 메뉴: 애매한 음표는 [이 칸이 맞음]이 맨 위다 (머리 줄 다음). 보통 음표에는 없다. 맨 끝은 [삭제].
                const auto itemsOf = [] (const juce::PopupMenu& menu)
                {
                    juce::StringArray texts;

                    for (juce::PopupMenu::MenuItemIterator item (menu); item.next();)
                        if (! item.getItem().isSeparator && ! item.getItem().isSectionHeader)
                            texts.add (item.getItem().text);

                    return texts;
                };

                const auto uncertainItems = itemsOf (page.makeNoteMenu (three));
                const auto plainItems = itemsOf (page.makeNoteMenu (hvd::findNote (*scores.getCurrent(), 0, "kick")));
                expect (uncertainItems[0] == juce::String::fromUTF8 ("이 칸이 맞음") && uncertainItems[uncertainItems.size() - 1] == juce::String::fromUTF8 ("삭제")
                            && ! plainItems.contains (juce::String::fromUTF8 ("이 칸이 맞음")) && plainItems.contains (juce::String::fromUTF8 ("악센트")),
                        "the note menu puts [this cell is right] first for an uncertain note, and delete last");

                // 이 칸이 맞다고 못박으면 애매한 음표가 아니다
                page.confirmNote (one);
                page.tick();
                expect (! isUncertain (one) && view.getFocusNote() == -1, "an uncertain note can be confirmed where it is");
                page.undo();
                page.tick();
            }

            // 마디: 고르기 → 복사 → 붙이기 → 되풀이 → 비우기
            const auto sameBars = [&scores] (int a, int b, int count)
            {
                const auto one = hvd::copyBars (*scores.getCurrent(), a, count), other = hvd::copyBars (*scores.getCurrent(), b, count);
                auto same = one.notes.size() == other.notes.size() && ! one.notes.empty();

                for (std::size_t i = 0; i < one.notes.size() && same; ++i)
                    same = one.notes[i].tick == other.notes[i].tick && one.notes[i].pad == other.notes[i].pad && one.notes[i].flags == other.notes[i].flags;

                return same;
            };

            auto firstBar = -1, lastBar = -1;
            view.selectBars (0, 1);
            page.copyBars();
            view.selectBars (4, 4);
            page.pasteBars();
            expect (sameBars (0, 4, 2) && view.getSelectedBars (firstBar, lastBar) && firstBar == 4 && lastBar == 5,
                    "copied bars are pasted from the chosen bar on, and the pasted bars are chosen");
            page.repeatBars();
            expect (sameBars (4, 6, 2) && view.getSelectedBars (firstBar, lastBar) && firstBar == 6 && lastBar == 7, "repeat puts the chosen bars once more right after them");
            page.clearBars();
            expect (hvd::copyBars (*scores.getCurrent(), 6, 2).notes.empty() && scores.getCurrent()->barCount() == 48, "clear empties the chosen bars");
            page.shortcutPressed (juce::KeyPress ('z', juce::ModifierKeys::ctrlModifier, 0));
            expect (sameBars (4, 6, 2), "Ctrl+Z brings them back");

            // 키 배열이 Ctrl을 연주 키로 써도(사용자 키 배열: 왼쪽 Ctrl이 멈춤) 악보 편집은 Ctrl+Z를 받는다
            // (킷 · 키 배열 화면은 늘 연주하며 고치므로 끄지만, 악보 편집은 [편집]을 켠 동안만이다).
            {
                const auto line = session.getKeymapDocument().addBinding (juce::JSON::parse (R"({"key": "ControlLeft", "action": "choke", "pads": ["crash1"]})"));
                session.saveKeymap();
                session.sendSynchronousChangeMessage();
                const auto controlPlays = session.playsControlKeys();
                page.clearBars();
                page.shortcutPressed (juce::KeyPress ('z', juce::ModifierKeys::ctrlModifier, 0));
                const auto undone = sameBars (4, 6, 2);
                session.getKeymapDocument().removeBinding (line);
                session.saveKeymap();
                session.sendSynchronousChangeMessage();
                expect (controlPlays && undone && ! session.playsControlKeys(), "with Ctrl as a playing key, score editing still takes Ctrl+Z");
            }

            // 마디 넣기: 고른 마디 앞에 그만큼의 빈 마디가 생기고 뒤의 것들이 밀린다. 고른 자리(새 빈 마디)는 그대로다.
            {
                const auto barsBefore = scores.getCurrent()->barCount();
                const auto moved = hvd::copyBars (*scores.getCurrent(), 2, 2);
                const auto sameAs = [&scores, &moved] (int bar)
                {
                    const auto now = hvd::copyBars (*scores.getCurrent(), bar, 2);
                    auto same = now.notes.size() == moved.notes.size() && ! now.notes.empty();

                    for (std::size_t i = 0; i < now.notes.size() && same; ++i)
                        same = now.notes[i].tick == moved.notes[i].tick && now.notes[i].pad == moved.notes[i].pad;

                    return same;
                };

                view.selectBars (2, 3);
                page.insertBars();
                expect (scores.getCurrent()->barCount() == barsBefore + 2 && hvd::copyBars (*scores.getCurrent(), 2, 2).notes.empty() && sameAs (4)
                            && view.getSelectedBars (firstBar, lastBar) && firstBar == 2 && lastBar == 3,
                        "insert puts empty bars before the chosen bars and keeps them chosen");

                page.removeBars();
                expect (scores.getCurrent()->barCount() == barsBefore && sameAs (2) && ! view.getSelectedBars (firstBar, lastBar),
                        "remove takes the chosen bars out and the later bars move up");
                view.selectBars (6, 7);
            }

            // 편집 막대의 고른 마디 칩: [×]는 고른 것을 풀고, 고른 것이 없을 때 누르면 지금 마디를 고른다.
            {
                auto& bar = page.getEditBar();
                bar.onUnselect();
                const auto unselected = ! view.getSelectedBars (firstBar, lastBar);
                bar.onPickBars();
                expect (unselected && view.getSelectedBars (firstBar, lastBar) && firstBar == lastBar, "the chosen-bars chip lets go of the bars, and picks the bar of the playhead");

                // 편집 막대: 넓은 창은 글자, 좁은 창(1200px 아래)은 아이콘만과 칸 목록
                page.setSize (1440 - 32, 640);
                const auto wide = ! bar.isNarrow();
                page.setSize (1000 - 32, 640);
                const auto narrow = bar.isNarrow();
                report << "the edit bar: " << (wide ? "wide" : "narrow") << " at 1440, " << (narrow ? "narrow" : "wide") << " at 1000, " << bar.getWidth() << " px\n";
                expect (wide && narrow, "the edit bar folds to icons and a cell list in a narrow window");
                page.setSize (1100, 640);
                view.selectBars (6, 7);
            }

            // 아무것도 바꾸지 않는 고치기는 저장하지 않는다
            const auto serial = scores.getSerial();
            session.changeScore ([] (hvd::Score&) {});
            view.onSpotClicked (240, 0);    // 찍을 수 없는 자리
            expect (scores.getSerial() == serial, "an edit that changes nothing is not saved");

            // 편집 중의 그림 (고른 마디의 바탕, 테두리)
            expect (page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid(), "the score page draws while editing");

            // Esc: 고른 마디를 풀고, 한 번 더 누르면 편집을 마친다
            expect (page.escapePressed() && ! view.getSelectedBars (firstBar, lastBar) && page.isEditing(), "Esc lets go of the chosen bars");
            expect (page.escapePressed() && ! page.isEditing() && ! page.escapePressed(), "Esc again ends editing");

            // 템포가 중간에 바뀌는 곡: 고른 마디부터의 템포를 정한다. 그 앞은 그대로다. 구간 이름표도 고른 마디에 단다.
            {
                const auto barSeconds = [&scores] (int bar) { return scores.getCurrent()->secondsOfTick (static_cast<double> (bar) * 3840.0); };
                const auto markAt = [&scores] (int bar)
                {
                    for (const auto& mark : scores.getCurrent()->marks)
                        if (mark.bar == bar)
                            return juce::String::fromUTF8 (mark.text.c_str());

                    return juce::String();
                };

                view.selectBars (10, 11);
                const auto eleventh = barSeconds (10);
                page.setTempoFromSelection (90.0);
                expect (scores.getCurrent()->tempo.getAnchors().size() == 2 && std::abs (barSeconds (10) - eleventh) < 1.0e-9
                            && std::abs (barSeconds (11) - (eleventh + 4.0 * 60.0 / 90.0)) < 1.0e-9,
                        "a tempo set from the chosen bar changes the tempo from there on and leaves the bars before it alone");

                const auto bridge = juce::String::fromUTF8 ("다리");
                page.setMarkOfSelection (bridge);
                page.tick();
                expect (markAt (10) == bridge && page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid(),
                        "a section name is put on the chosen bar, and the page draws it with the tempo change");

                page.setTempoFromSelection (0.0);
                page.setMarkOfSelection ({});
                expect (scores.getCurrent()->tempo.getAnchors().size() == 1 && markAt (10).isEmpty() && std::abs (barSeconds (11) - (eleventh + 2.0)) < 1.0e-9,
                        "an empty tempo or name takes it away again");

                // 박자표: 마디만 다시 센다 (48마디 × 4박 = 192박 → 3박씩 64마디).
                page.setBeatsPerBar (3);
                page.tick();
                auto a = -1, b = -1;
                const auto regrouped = scores.getCurrent()->beatsPerBar() == 3 && scores.getCurrent()->barCount() == 64 && ! view.getSelectedBars (a, b);
                page.setBeatsPerBar (4);
                page.tick();
                expect (regrouped && scores.getCurrent()->beatsPerBar() == 4 && scores.getCurrent()->barCount() == 48,
                        "the time signature regroups the bars, the notes stay where they sound");

                // 겹박자: 6/8로 바꾸면 한 마디가 두 박(점4분음표)이고, 찍는 칸의 8분은 박의 3분의 1, 16분은 6분의 1이 된다.
                page.setTimeSignature (2, true);
                page.tick();
                const auto sixEight = scores.getCurrent()->compound && scores.getCurrent()->beatsPerBar() == 2 && scores.getCurrent()->barCount() == 96
                                   && view.getGrid() == 6 && page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid();
                page.setTimeSignature (4, false);
                page.tick();
                expect (sixEight && ! scores.getCurrent()->compound && scores.getCurrent()->barCount() == 48 && view.getGrid() == 4,
                        "a compound time signature (6/8) regroups the bars and changes the cells to write in");

                // 한 줄의 마디 수: 줄이면 한 줄에 그만큼만 놓인다 (설정에 남는다). 한 줄 밖의 마디는 그 줄에서 찾아지지 않는다.
                page.setBarsPerRow (2);
                const auto twoBars = view.getBarsPerRow() == 2 && static_cast<int> (session.getSetting ("scoreBarsPerRow", 4)) == 2
                                  && view.pointOf (2 * 3840, 1).y > view.pointOf (3840, 1).y + 20.0f
                                  && page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid();
                page.setBarsPerRow (4);
                expect (twoBars && view.getBarsPerRow() == 4 && std::abs (view.pointOf (2 * 3840, 1).y - view.pointOf (3840, 1).y) < 0.5f,
                        "the number of bars in a row can be changed");
            }

            // 보기 중의 마디 메뉴: 듣기 · 되풀이 · 영상 · 복사 (고치기는 편집에서)
            {
                view.selectBars (2, 3);
                juce::StringArray texts;
                const auto barMenu = page.makeBarMenu();

                for (juce::PopupMenu::MenuItemIterator item (barMenu); item.next();)
                    texts.add (item.getItem().text);

                report << "the bar menu out of editing: " << texts.joinIntoString (", ") << "\n";
                expect (texts.contains (juce::String::fromUTF8 ("여기부터 자동연주")) && texts.contains (juce::String::fromUTF8 ("구간 반복"))
                            && ! texts.contains (juce::String::fromUTF8 ("마디 빼기")),
                        "out of editing, the bar menu plays, loops, makes a video of or copies the chosen bars");
                view.selectBars (-1, -1);
            }

            // 새 악보: 곡 없는 빈 악보, 프로그램 템포, 여덟 마디
            session.getEngine().setTempo (97.0f);
            expect (session.newScore ("blank").isEmpty() && scores.getCurrentName() == "blank" && ! scores.getCurrent()->hasSong()
                        && scores.getCurrent()->notes.empty() && scores.getCurrent()->barCount() == 8
                        && std::abs (scores.getCurrent()->tempo.bpmAt (0.0) - 97.0) < 0.01 && ! session.isTrackOfScore(),
                    "a new score is empty, has no song, and takes the program tempo");

            // 빈 화면 · ⋯의 [새 악보]: 이름을 묻지 않고 만들어 편집을 켠다. 같은 이름이 있으면 번호를 붙인다.
            {
                const auto before = scores.getNames().size();
                page.createNewScore();
                const auto firstLabel = scores.labelOf (scores.getCurrentName());
                const auto firstEditing = page.isEditing();
                page.createNewScore();
                const auto secondLabel = scores.labelOf (scores.getCurrentName());
                expect (scores.getNames().size() == before + 2 && firstLabel == juce::String::fromUTF8 ("새 악보") && firstEditing
                            && secondLabel == juce::String::fromUTF8 ("새 악보 2") && page.isEditing(),
                        "a new score is made without asking for a name, numbered when the name is taken, and editing starts");
                page.setEditing (false);
                session.selectScore ("blank");
                page.tick();
            }

            // 좌우 방향키: 악보의 곡이 열려 있지 않으면 [자동연주]가 시작할 자리만 옮겨 간다 (그 마디가 보이게 줄도 넘어간다)
            page.tick();
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::rightKey));
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::rightKey));
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::leftKey));
            page.tick();
            expect (view.getFirstRow() == 0 && session.stepScoreBar (1) == -1 && std::abs (page.getStartTick() - 3840.0) < 0.5,
                    "the arrow keys move a bar at a time (with no song: the place to play from)");

            // PageDown / PageUp: 구간 하나씩. 이름표가 없는 악보에서는 네 마디씩 간다.
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::pageDownKey));
            const auto fifthBar = std::abs (page.getStartTick() - 4.0 * 3840.0) < 0.5;
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::pageUpKey));
            expect (fifthBar && std::abs (page.getStartTick()) < 0.5 && session.stepScoreSection (1) == -1,
                    "Page Down and Page Up move a section at a time (four bars with no section names)");

            // Enter: 자동연주를 켜고 끈다 (스페이스는 드럼 키다).
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::returnKey));
            const auto startedByEnter = session.isScoreAutoplaying();
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::returnKey));
            expect (startedByEnter && ! session.isScoreAutoplaying(), "Enter starts and stops autoplay");
        }

        session.selectScore ({});
        page.tick();
        expect (page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid() && ! page.getScoreView().isVisible(),
                "the score page draws with no score chosen");

        // 빈 화면: [새 악보] · [연주 가져오기]가 가운데에. 곡도 없으면 도구 줄 띠에 놓을 것이 없어 접힌다.
        {
            const auto openSong = session.getSongFile();
            const auto emptyShown = page.isEmptyShown();
            const auto headWithSong = page.getStandHeadHeight();
            session.unloadTrack();
            page.updateButtonsForCheck();
            const auto headWithout = page.getStandHeadHeight();
            const auto stillEmpty = page.isEmptyShown();

            if (openSong.existsAsFile())
                session.loadTrack (openSong);

            session.selectScore ({});
            page.updateButtonsForCheck();
            report << "the empty score page: buttons " << (int) emptyShown << ", toolbar band " << headWithSong << " px with a song, " << headWithout << " px without\n";
            expect (emptyShown && stillEmpty && headWithSong > 0 && headWithout == 0,
                    "with no score the page offers a new score and importing a take; with no song either, the empty toolbar band folds away");
        }

        expect (session.exportScoreAsPdf (root.getChildFile ("none.pdf")).isNotEmpty() && session.exportScoreAsImages (root.getChildFile ("none.png")).isNotEmpty()
                    && ! root.getChildFile ("none.pdf").exists() && ! root.getChildFile ("none.png").exists(),
                "with no score chosen there is nothing to put on paper, and it says so");
        session.selectScore ("demo");

        PlayPage play (session);
        play.setSize (1100, 700);
        play.tick();
        expect (play.isScoreStripShown() && play.createComponentSnapshot (play.getLocalBounds(), true, 1.0f).isValid(),
                "the play page shows two lines of the score while its song is open");
        session.loadTrack (other);
        play.tick();
        expect (! play.isScoreStripShown(), "and hides them for another song");

        // 받아 적기 버튼: 두 화면에 있다. 열린 곡이 고른 악보의 곡이 아니면 그 곡의 새 악보를 받아 적고,
        // 그동안 악보 화면은 고른 악보(다른 곡의 것)를 감춘다. 어느 화면에서 눌러도 같은 받아 적기다.
        const auto recordText = juce::String::fromUTF8 ("받아 적기"), finishText = juce::String::fromUTF8 ("마치기");

        // 받아 적는 곳: 고른 악보의 곡이 열려 있으면 "이 악보에 더하기 · n마디부터". 덮어쓰기를 켜면 꼬리표.
        {
            session.loadTrack (song);
            page.tick();
            const auto& target = page.getToolbar().getRecordTarget();
            const auto adds = target.getText();
            session.setSetting ("recordReplace", true);
            page.updateButtonsForCheck();
            const auto overwriting = target.isOverwriting();
            session.setSetting ("recordReplace", false);
            page.updateButtonsForCheck();
            report << "where it writes down: " << adds << "\n";
            expect (adds.startsWith (juce::String::fromUTF8 ("이 악보에 더하기")) && adds.contains (juce::String::fromUTF8 ("마디부터")) && overwriting && ! target.isOverwriting(),
                    "the toolbar tells where playing is written down, and shows when overwriting is on");

            // 메뉴 항목 하나: 있으면 켜졌는지(1, 0), 없으면 -1. invoke면 그 항목을 누른다.
            const auto menuItem = [] (const juce::PopupMenu& menu, const char* text, bool invoke)
            {
                for (juce::PopupMenu::MenuItemIterator item (menu); item.next();)
                {
                    if (const auto& found = item.getItem(); found.text.startsWith (juce::String::fromUTF8 (text)))
                    {
                        if (invoke && found.action != nullptr)
                            found.action();

                        return found.isTicked ? 1 : 0;
                    }
                }

                return -1;
            };

            // [받아 적기 ▾]: 카운트인 · 덮어쓰기를 켜고 끈다. 덮어쓰기를 켜면 받아 적는 곳에 꼬리표.
            {
                const auto countInBefore = static_cast<bool> (session.getSetting ("countIn", true));
                const auto shownBefore = menuItem (scorecontrols::makeRecordMenu (session), "카운트인", false);
                menuItem (scorecontrols::makeRecordMenu (session), "카운트인", true);
                const auto countToggled = static_cast<bool> (session.getSetting ("countIn", true)) != countInBefore;
                menuItem (scorecontrols::makeRecordMenu (session), "카운트인", true);
                menuItem (scorecontrols::makeRecordMenu (session), "덮어쓰기", true);
                page.updateButtonsForCheck();
                const auto replacing = static_cast<bool> (session.getSetting ("recordReplace", false)) && target.isOverwriting()
                                    && menuItem (scorecontrols::makeRecordMenu (session), "덮어쓰기", false) == 1;
                menuItem (scorecontrols::makeRecordMenu (session), "덮어쓰기", true);
                page.updateButtonsForCheck();
                expect (shownBefore == (countInBefore ? 1 : 0) && countToggled && static_cast<bool> (session.getSetting ("countIn", true)) == countInBefore
                            && replacing && ! static_cast<bool> (session.getSetting ("recordReplace", false)) && ! target.isOverwriting(),
                        "the menu of [write down] turns the count-in and overwriting on and off, ticked as they are");
            }

            // [영상 만들기 | ▾]: 방향을 고른다 (설정의 videoPortrait). 고른 쪽에 표시.
            {
                const auto portraitBefore = static_cast<bool> (session.getSetting ("videoPortrait", false));
                menuItem (page.makeVideoMenu(), "세로", true);
                const auto portrait = static_cast<bool> (session.getSetting ("videoPortrait", false)) && menuItem (page.makeVideoMenu(), "세로", false) == 1
                                   && menuItem (page.makeVideoMenu(), "가로", false) == 0;
                menuItem (page.makeVideoMenu(), "가로", true);
                const auto landscape = ! static_cast<bool> (session.getSetting ("videoPortrait", false)) && menuItem (page.makeVideoMenu(), "가로", false) == 1;
                session.setSetting ("videoPortrait", portraitBefore);
                page.updateButtonsForCheck();
                expect (portrait && landscape, "the menu beside [make a video] chooses portrait or landscape");

                // 같은 메뉴에서 2D · 3D도 고른다 (설정의 video3d).
                const auto viewBefore = static_cast<bool> (session.getSetting ("video3d", false));
                menuItem (page.makeVideoMenu(), "3D", true);
                const auto deep = static_cast<bool> (session.getSetting ("video3d", false)) && menuItem (page.makeVideoMenu(), "3D", false) == 1
                               && menuItem (page.makeVideoMenu(), "2D", false) == 0;
                menuItem (page.makeVideoMenu(), "2D", true);
                const auto flat = ! static_cast<bool> (session.getSetting ("video3d", false)) && menuItem (page.makeVideoMenu(), "2D", false) == 1;
                session.setSetting ("video3d", viewBefore);
                page.updateButtonsForCheck();
                expect (deep && flat, "and the flat or the 3D drums");

                // 악보를 보일지도 (설정의 videoScore, 처음에는 보인다).
                const auto scoreBefore = static_cast<bool> (session.getSetting ("videoScore", true));
                session.setSetting ("videoScore", true);
                const auto shown = menuItem (page.makeVideoMenu(), "악보 보이기", true) == 1;
                const auto hidden = ! static_cast<bool> (session.getSetting ("videoScore", true)) && menuItem (page.makeVideoMenu(), "악보 보이기", true) == 0;
                const auto again = static_cast<bool> (session.getSetting ("videoScore", true)) && menuItem (page.makeVideoMenu(), "악보 보이기", false) == 1;
                session.setSetting ("videoScore", scoreBefore);
                page.updateButtonsForCheck();
                expect (shown && hidden && again, "and whether the score is shown");
            }

            // 악보에 더하며 받아 적는 동안: [자동연주 | 악기]는 ▶ 없이 켜진 목록 한 덩어리.
            // 받아 적는 곳은 Session이 시작한 마디를 적는다 (고른 셋째 마디부터).
            {
                auto& lit = page.getAutoplayButton();
                page.getScoreView().selectBars (2, 2);
                page.toggleRecording();
                page.updateButtonsForCheck();
                const auto recordingOverdub = session.getScoreRecordingKind() == Session::ScoreRecording::overdub;
                const auto started = session.getScoreRecordingStartTick().value_or (-1.0);
                const auto writes = target.getText();
                const auto oneLitPiece = lit.getListButton().isVisible() && lit.getListButton().getToggleState() && ! lit.getMainButton().isVisible()
                                      && lit.getListButton().getButtonText().endsWith (scorecontrols::voicesText (session.getAutoplayVoices()));
                page.toggleRecording();
                page.getScoreView().selectBars (-1, -1);
                page.updateButtonsForCheck();
                report << "writing down from the third bar: start tick " << juce::String (started, 1) << ", " << writes << "\n";
                expect (recordingOverdub && std::abs (started - 2.0 * scores.getCurrent()->ticksPerBar()) < 1.0 && writes.contains (juce::String::fromUTF8 ("3마디부터")),
                        "while writing down, where it writes tells the bar the recording started from");
                expect (oneLitPiece && lit.getMainButton().isVisible() && ! lit.getListButton().isVisible() && ! session.isScoreRecording(),
                        "and the autoplay button is one lit list of instruments, back to play and its menu when finished");
            }

            // [자동연주 | 악기 ▾]: 누르면 [멈춤]이 된다. 오른쪽에는 대신 칠 악기 ("악기 전부")
            auto& autoplay = page.getAutoplayButton();
            page.togglePlay();
            page.updateButtonsForCheck();
            const auto stopping = autoplay.getMainButton().getButtonText() == juce::String::fromUTF8 ("멈춤");
            page.togglePlay();
            page.updateButtonsForCheck();
            expect (stopping && autoplay.getMainButton().getButtonText() == juce::String::fromUTF8 ("자동연주"), "the score page's autoplay button turns into stop while playing");
            session.loadTrack (other);
            session.selectScore ("demo");    // 곡을 열면 그 곡의 가장 최근 악보("edit")가 골라졌다
            page.tick();
        }
        auto* onPlay = findButton (play, recordText);
        expect (onPlay != nullptr && onPlay->isEnabled() && findButton (page, recordText) != nullptr, "the play page and the score page have the button to write down");

        if (onPlay != nullptr)
        {
            onPlay->onClick();
            play.tick();

            for (int i = 0; i < 12; ++i)
                page.tick();

            expect (session.getScoreRecordingKind() == Session::ScoreRecording::newForSong && session.getTrack().isPlaying()
                        && findButton (play, finishText) != nullptr && findButton (play, recordText) == nullptr    // 연주 화면: 빨간 [마치기]가 따로 있다
                        && findButton (page, finishText) != nullptr && ! page.getScoreView().isVisible()
                        && page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid(),
                    "pressed on the play page with another song open, it writes down a new score of that song; the score page hides the other score");
            expect (! page.getAutoplayButton().isVisible(), "while writing down a new score there is nothing for autoplay, so its button hides");

            page.toggleRecording();
            play.tick();
            report << "finished: recording " << (int) session.isScoreRecording() << ", playing " << (int) session.getTrack().isPlaying()
                   << ", play button " << (int) (findButton (play, recordText) == onPlay) << ", view " << (int) page.getScoreView().isVisible()
                   << ", score " << scores.getCurrentName() << "\n";
            expect (! session.isScoreRecording() && ! session.getTrack().isPlaying() && findButton (play, recordText) == onPlay
                        && page.getScoreView().isVisible() && scores.getCurrentName() == "demo",
                    "pressed again on the score page it finishes; with nothing played no score is made");
        }

        session.loadTrack (song);

        // 연주 화면의 [자동연주]: 악보의 곡이 열려 있으면 켜지고, 누르면 지금 자리부터 친다. 다른 곡이 열려 있으면 꺼진다.
        play.tick();
        const auto autoplayText = juce::String::fromUTF8 ("자동연주"), stopText = juce::String::fromUTF8 ("멈춤");
        auto* autoplay = findButton (play, autoplayText);
        expect (autoplay != nullptr && autoplay->isEnabled() && session.isTrackOfScore(),
                "the play page has the autoplay button, enabled while the song of the score is open");

        if (autoplay != nullptr)
        {
            autoplay->onClick();
            play.tick();
            const auto started = session.isScoreAutoplaying() && autoplay->getButtonText() == stopText;
            autoplay->onClick();
            play.tick();
            expect (started && ! session.isScoreAutoplaying() && autoplay->getButtonText() == autoplayText, "it starts and stops autoplay");

            session.loadTrack (other);
            play.tick();
            expect (! autoplay->isEnabled(), "and is disabled while another song is open");
            session.loadTrack (song);
        }

        // 대신 칠 악기: 처음에는 전부. 화면에는 짧은 이름으로 보인다.
        const auto kickAndSnare = hvd::voiceBit (hvd::ScoreVoice::kick) | hvd::voiceBit (hvd::ScoreVoice::snare);
        expect (session.getAutoplayVoices() == hvd::allVoices
                    && scorecontrols::voicesText (hvd::allVoices) == juce::String::fromUTF8 ("전부")
                    && scorecontrols::voicesText (hvd::feetVoices) == juce::String::fromUTF8 ("발만")
                    && scorecontrols::voicesText (hvd::handVoices) == juce::String::fromUTF8 ("손만")
                    && scorecontrols::voicesText (hvd::voiceBit (hvd::ScoreVoice::kick)) == juce::String::fromUTF8 ("킥")
                    && scorecontrols::voicesText (kickAndSnare) == juce::String::fromUTF8 ("악기 2")
                    && scorecontrols::voicesText (0) == juce::String::fromUTF8 ("없음"),
                "the instruments autoplay plays for you are all of them to begin with, and are named shortly");
    }
}
