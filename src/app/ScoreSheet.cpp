#include "ScoreSheet.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include "Format.h"
#include "ScoreView.h"
#include "Text.h"
#include "Theme.h"

namespace
{

// 종이의 치수. 길이는 모두 1/100인치(0.254mm)로 센다: 150dpi 그림은 1.5배, 200dpi 그림은 2배로 그린다.
constexpr float unitsPerMm = 100.0f / 25.4f;
constexpr float pageWidth = 210.0f * unitsPerMm;     // A4
constexpr float pageHeight = 297.0f * unitsPerMm;
constexpr int pageWidthPoints = 595, pageHeightPoints = 842;    // PDF에 적는 A4의 크기 (1/72인치)

// 종이에서 악보 한 줄의 폭. 그 줄을 그리는 화면 악보(ScoreView)가 오선 좌우에 두는 여백 12씩이 들어 있어,
// 오선은 700(178mm)이고 종이의 가운데에 놓인다.
constexpr int sheetWidth = 724;
constexpr float staffInset = 12.0f;

// 한 줄에 다섯 마디부터는 화면 악보를 이 폭까지 넓게 그려 종이의 폭으로 줄여 찍는다.
constexpr int widestView = 924;

// 화면 악보 한 줄의 높이는 여기까지 (오선의 줄 사이로는 8, 2mm쯤). 두세 마디씩 놓아도 음표가 이보다 커지지 않는다.
constexpr int maxViewHeight = 107;

constexpr float marginTop = 52.0f;           // 종이의 위에서 첫 줄까지 (첫 쪽은 제목까지)
constexpr float marginBottom = 66.0f;        // 마지막 줄 아래. 쪽 번호가 이 안에 놓인다
constexpr float titleHeight = 44.0f;         // 제목 한 줄
constexpr float infoHeight = 22.0f;          // 박자표와 템포 한 줄
constexpr float headerGap = 10.0f;           // 그 아래에서 첫 줄까지
constexpr float headerHeight = titleHeight + infoHeight + headerGap;
constexpr float pageNumberFromBottom = 40.0f;    // 쪽 번호의 가운데 (종이의 아래에서)

constexpr float titleSize = 34.0f, smallestTitleSize = 20.0f;    // 글자 크기. 긴 제목은 줄인다
constexpr float infoSize = 17.0f;
constexpr float pageNumberSize = 15.0f;

/** 한 줄을 그리는 화면 악보의 폭.
    네 마디까지는 종이의 폭 그대로다. 네 마디면 오선의 줄 사이가 7이라, 200dpi에서 14화소가 되어 오선의 줄 다섯이 화소에 딱 맞는다.
    다섯 마디부터는 줄 사이가 6이 되는 폭으로 그린다. 종이의 폭 그대로 그리면 화면 악보가 가장 작은 크기(줄 사이 5)에 묶여
    선과 글자만 굵고 커진다. 넓게 그려 줄여 찍으면 음표, 글자, 선의 굵기가 함께 줄어 네 마디 때의 비례가 지켜진다. */
int viewWidthFor (int barsPerRow)
{
    return juce::jlimit (sheetWidth, widestView, 150 * barsPerRow + 24);
}

/** 줄들을 놓을 수 있는 높이: 첫 쪽은 제목만큼 적다. */
float roomFor (bool firstPage)
{
    return pageHeight - marginTop - marginBottom - (firstPage ? headerHeight : 0.0f);
}

juce::Point<int> pixelSizeAt (int dotsPerInch)
{
    return { juce::roundToInt (210.0 / 25.4 * dotsPerInch), juce::roundToInt (297.0 / 25.4 * dotsPerInch) };
}

/** 종이에 그리는 색: 검은 잉크. 악기 색은 밝은 테마의 것이다 (흰 바탕에서 읽힌다). */
ui::Theme makePaperPalette()
{
    auto palette = ui::makeTheme ("light");
    palette.text = palette.textMuted = palette.textFaint = juce::Colours::black;
    return palette;
}

juce::String formatBpm (double bpm)
{
    const auto rounded = std::round (bpm);
    return (std::abs (bpm - rounded) < 0.05 ? juce::String (static_cast<int> (rounded)) : juce::String (bpm, 1)) + " BPM";
}

/** 박자표 ("3/4"). 4/4면 적지 않는다. */
juce::String timeSignatureOf (const hvd::Score& score)
{
    // 4/4는 적지 않는다. 겹박자는 6/8, 9/8, 12/8.
    return score.beatsPerBar() != 4 || score.compound ? juce::String (score.signatureTop()) + "/" + juce::String (score.signatureBottom())
                                                       : juce::String();
}

/** 제목 아래에 적는 줄: "120 BPM", 템포가 바뀌는 악보는 "90 ~ 120 BPM", 4/4가 아니면 앞에 박자표.
    악보 화면의 윗줄 오른쪽에 나오는 것과 같은 글이다 (ScorePage::refresh). */
juce::String infoTextOf (const hvd::Score& score)
{
    auto slowest = score.tempo.bpmAt (0.0), fastest = slowest;

    for (const auto& anchor : score.tempo.getAnchors())
    {
        slowest = std::min (slowest, anchor.bpm);
        fastest = std::max (fastest, anchor.bpm);
    }

    const auto tempo = fastest - slowest < 0.05 ? formatBpm (slowest)
                                                : formatBpm (slowest).upToLastOccurrenceOf (" BPM", false, false) + " ~ " + formatBpm (fastest);
    const auto signature = timeSignatureOf (score);
    return signature.isNotEmpty() ? signature + ui::separator() + tempo : tempo;
}

//==============================================================================
/** 악보 하나를 쪽마다 그림으로 그린다. 화면 스레드에서만 쓴다 (ScoreView가 화면 부품이다). */
class Sheet
{
public:
    Sheet (const hvd::Score& score, const scoresheet::Options& options)
        : title (options.title.trim()),
          info (infoTextOf (score)),
          layout (scoresheet::layoutFor (score.barCount(), options.barsPerRow)),
          paper (makePaperPalette())
    {
        // 한 줄씩 그린다: 줄 하나만 한 크기로 두고, 그릴 줄을 맨 위로 넘겨 가며 종이의 제자리에 찍는다.
        view.setBufferedToImage (false);
        view.setPalette (&paper);
        view.setColoured (options.coloured);
        view.setBarsPerRow (layout.barsPerRow);
        view.setFixedRows (1);
        view.setSize (layout.viewWidth, layout.viewHeight);
        view.setScore (&score, 1);
        staffMiddle = view.pointOf (0, 0).y * layout.scale;
    }

    const scoresheet::Layout& getLayout() const noexcept    { return layout; }
    int getNumPages() const noexcept                        { return static_cast<int> (layout.pages.size()); }

    juce::Image render (int page, int dotsPerInch)
    {
        const auto size = pixelSizeAt (dotsPerInch);
        const auto scale = static_cast<float> (dotsPerInch) / 100.0f;

        // 화면 그림(그래픽 카드)이 아니라 메모리의 그림에 그린다: 어느 PC에서나 같은 그림이 나오고 화소를 바로 읽는다.
        juce::Image image (juce::Image::RGB, size.x, size.y, false, juce::SoftwareImageType());
        juce::Graphics g (image);
        g.fillAll (juce::Colours::white);
        g.addTransform (juce::AffineTransform::scale (scale));
        g.setColour (juce::Colours::black);

        const auto left = (pageWidth - static_cast<float> (sheetWidth)) * 0.5f;

        if (page == 0)
        {
            // 제목과 그 아래 줄은 오선의 폭 안에 적는다. 긴 제목은 글자를 줄이고, 그래도 넘치면 두 줄로 나눈다.
            const auto area = juce::Rectangle<float> (left, marginTop, static_cast<float> (sheetWidth), titleHeight).reduced (staffInset, 0.0f);
            auto font = juce::FontOptions (titleSize, juce::Font::bold);

            if (const auto width = juce::GlyphArrangement::getStringWidth (juce::Font (font), title); width > area.getWidth())
                font = font.withHeight (juce::jmax (smallestTitleSize, titleSize * area.getWidth() / width));

            g.setFont (font);
            g.drawFittedText (title, area.toNearestInt(), juce::Justification::centred, 2, 0.9f);

            g.setFont (juce::FontOptions (infoSize));
            g.drawText (info, area.translated (0.0f, titleHeight).withHeight (infoHeight), juce::Justification::centred, true);
        }

        if (juce::isPositiveAndBelow (page, getNumPages()))
        {
            const auto tops = layout.rowTops (page);

            // 오선의 줄이 화소에 맞게 줄을 반 화소 안에서 옮긴다: 어느 줄에서나 오선이 같은 굵기로 또렷하게 나온다.
            // (오선의 가운데 줄은 굵기 1로 긋는다: 그 위쪽 끝을 화소의 경계에 놓는다.)
            const auto snapped = [scale] (float position, float line)
            {
                const auto pixel = (position + line) * scale;
                return position + (std::round (pixel) - pixel) / scale;
            };

            for (std::size_t i = 0; i < tops.size(); ++i)
            {
                const juce::Graphics::ScopedSaveState state (g);
                g.addTransform (juce::AffineTransform::scale (layout.scale)
                                    .translated (snapped (left, 0.0f), snapped (tops[i], staffMiddle - 0.5f * layout.scale)));
                view.setFirstRow (layout.pages[static_cast<std::size_t> (page)].firstRow + static_cast<int> (i));
                view.paint (g);
            }
        }

        if (getNumPages() > 1)
        {
            g.setColour (juce::Colours::black);
            g.setFont (juce::FontOptions (pageNumberSize));
            g.drawText (juce::String (page + 1) + " / " + juce::String (getNumPages()),
                        juce::Rectangle<float> (0.0f, pageHeight - pageNumberFromBottom - pageNumberSize, pageWidth, 2.0f * pageNumberSize),
                        juce::Justification::centred, false);
        }

        return image;
    }

private:
    juce::String title, info;
    scoresheet::Layout layout;
    ui::Theme paper;
    ScoreView view;
    float staffMiddle = 0.0f;    // 종이에서, 줄의 위에서 오선 가운데 줄까지

    JUCE_DECLARE_NON_COPYABLE (Sheet)
};

//==============================================================================
/** 그림의 화소를 PDF에 넣을 꼴로 눌러 적는다 (위에서 아래로, 화소마다 R G B. zlib 형식: PDF의 FlateDecode).
    색이 하나도 없는 그림은 화소마다 밝기 하나만 적고 true를 돌려준다. */
bool packPixels (const juce::Image& source, juce::OutputStream& destination)
{
    const auto image = source.getFormat() == juce::Image::RGB ? source : source.convertedToFormat (juce::Image::RGB);
    const juce::Image::BitmapData pixels (image, juce::Image::BitmapData::readOnly);

    const auto pixelAt = [&pixels] (const juce::uint8* line, int x)
    {
        return reinterpret_cast<const juce::PixelRGB*> (line + x * pixels.pixelStride);
    };

    auto grey = true;

    for (int y = 0; y < pixels.height && grey; ++y)
    {
        const auto* line = pixels.getLinePointer (y);

        for (int x = 0; x < pixels.width && grey; ++x)
        {
            const auto* pixel = pixelAt (line, x);
            grey = pixel->getRed() == pixel->getGreen() && pixel->getGreen() == pixel->getBlue();
        }
    }

    const auto channels = grey ? 1 : 3;
    std::vector<juce::uint8> row (static_cast<std::size_t> (pixels.width * channels));
    juce::GZIPCompressorOutputStream packed (destination);

    for (int y = 0; y < pixels.height; ++y)
    {
        const auto* line = pixels.getLinePointer (y);
        auto* out = row.data();

        for (int x = 0; x < pixels.width; ++x)
        {
            const auto* pixel = pixelAt (line, x);
            *out++ = pixel->getRed();

            if (! grey)
            {
                *out++ = pixel->getGreen();
                *out++ = pixel->getBlue();
            }
        }

        packed.write (row.data(), row.size());
    }

    packed.flush();
    return grey;
}

/** 쪽마다 그림 하나로 된 PDF를 적는다 (JUCE에는 PDF를 쓰는 기능이 없다).
    적는 차례: 머리말, 쪽마다 [그림, 그 그림을 종이에 가득 놓는 내용, 쪽], 목록과 쪽 묶음, 객체마다의 자리를 적은 표(xref), 꼬리말. */
class PdfWriter
{
public:
    explicit PdfWriter (juce::OutputStream& streamToUse)
        : out (streamToUse), start (streamToUse.getPosition())
    {
        // 둘째 줄의 바이트 넷(128 이상)은 글이 아닌 파일이라는 표시다.
        static constexpr unsigned char header[] = { '%', 'P', 'D', 'F', '-', '1', '.', '4', '\n', '%', 0xe2, 0xe3, 0xcf, 0xd3, '\n' };
        out.write (header, sizeof (header));
    }

    void addPage (const juce::Image& image)
    {
        const auto imageObject = reserve(), contentObject = reserve(), pageObject = reserve();

        juce::MemoryOutputStream packed;
        const auto grey = packPixels (image, packed);

        begin (imageObject);
        out << "<< /Type /XObject /Subtype /Image /Width " << image.getWidth() << " /Height " << image.getHeight()
            << " /ColorSpace " << (grey ? "/DeviceGray" : "/DeviceRGB") << " /BitsPerComponent 8 /Interpolate true"
            << " /Filter /FlateDecode /Length " << static_cast<juce::int64> (packed.getDataSize()) << " >>\nstream\n";
        out.write (packed.getData(), packed.getDataSize());
        out << "\nendstream\nendobj\n";

        // 그림은 가로세로 1인 네모에 놓인다. 그것을 종이 크기로 늘린다.
        const auto content = "q " + juce::String (pageWidthPoints) + " 0 0 " + juce::String (pageHeightPoints) + " 0 0 cm /Im0 Do Q\n";
        begin (contentObject);
        out << "<< /Length " << content.length() << " >>\nstream\n" << content << "endstream\nendobj\n";

        // ProcSet은 옛 프로그램(와 프린터)이 읽는 항목이다. 요즘 것은 보지 않지만 적어 두라는 것이 규격의 권고다.
        begin (pageObject);
        out << "<< /Type /Page /Parent " << pagesObject << " 0 R /MediaBox [0 0 " << pageWidthPoints << " " << pageHeightPoints << "]"
            << " /Resources << /ProcSet [/PDF /ImageB /ImageC] /XObject << /Im0 " << imageObject << " 0 R >> >>"
            << " /Contents " << contentObject << " 0 R >>\nendobj\n";
        pageObjects.push_back (pageObject);
    }

    void finish()
    {
        begin (catalogObject);
        out << "<< /Type /Catalog /Pages " << pagesObject << " 0 R >>\nendobj\n";

        begin (pagesObject);
        out << "<< /Type /Pages /Count " << static_cast<int> (pageObjects.size()) << " /Kids [";

        for (std::size_t i = 0; i < pageObjects.size(); ++i)
            out << (i > 0 ? " " : "") << pageObjects[i] << " 0 R";

        out << "] >>\nendobj\n";

        // 표의 한 줄은 꼭 20바이트다: 열 자리 숫자, 빈칸, 다섯 자리 숫자, 빈칸, 글자 하나, 빈칸, 줄바꿈.
        const auto table = out.getPosition() - start;
        out << "xref\n0 " << static_cast<int> (offsets.size()) << "\n0000000000 65535 f \n";

        for (std::size_t i = 1; i < offsets.size(); ++i)
            out << juce::String (offsets[i]).paddedLeft ('0', 10) << " 00000 n \n";

        out << "trailer\n<< /Size " << static_cast<int> (offsets.size()) << " /Root " << catalogObject << " 0 R >>\nstartxref\n" << table << "\n%%EOF\n";
    }

private:
    static constexpr int catalogObject = 1, pagesObject = 2;

    int reserve()
    {
        offsets.push_back (0);
        return static_cast<int> (offsets.size()) - 1;
    }

    void begin (int object)
    {
        offsets[static_cast<std::size_t> (object)] = out.getPosition() - start;
        out << object << " 0 obj\n";
    }

    juce::OutputStream& out;
    juce::int64 start = 0;
    std::vector<juce::int64> offsets { 0, 0, 0 };    // 객체 번호 → 파일 안의 자리. 0번은 쓰지 않는다
    std::vector<int> pageObjects;
};

juce::String cannotWrite (const juce::File& file)
{
    return ko ("파일을 쓰지 못했습니다: ") + file.getFileName();
}

/** 임시 파일에 다 적은 뒤 제자리로 옮긴다 (쓰다 만 파일이 남지 않는다). */
bool writeThroughTemporary (const juce::File& file, const std::function<bool (juce::OutputStream&)>& write)
{
    file.getParentDirectory().createDirectory();
    juce::TemporaryFile temporary (file);

    {
        juce::FileOutputStream stream (temporary.getFile());

        if (! stream.openedOk() || ! write (stream))
            return false;

        stream.flush();

        if (stream.getStatus().failed())
            return false;
    }

    return temporary.overwriteTargetFileWithTemporary();
}

} // namespace

//==============================================================================
namespace scoresheet
{

std::vector<Page> splitRows (int numRows, int rowsOnFirstPage, int rowsOnOtherPages)
{
    std::vector<Page> pages;

    for (int row = 0; row < numRows;)
    {
        const auto count = std::min (numRows - row, std::max (1, pages.empty() ? rowsOnFirstPage : rowsOnOtherPages));
        pages.push_back ({ row, count });
        row += count;
    }

    // 마지막 쪽에 한 줄만 덩그러니 남지 않게 앞 쪽의 마지막 줄을 넘긴다.
    if (pages.size() > 1 && pages.back().numRows == 1 && pages[pages.size() - 2].numRows >= 3)
    {
        --pages[pages.size() - 2].numRows;
        --pages.back().firstRow;
        ++pages.back().numRows;
    }

    return pages;
}

Layout layoutFor (int numBars, int barsPerRow)
{
    Layout layout;
    layout.barsPerRow = juce::jlimit (1, 8, barsPerRow);
    layout.numRows = (std::max (1, numBars) + layout.barsPerRow - 1) / layout.barsPerRow;

    // 화면 악보가 그 폭에서 쓰는 줄 높이 그대로 (한 화소의 여유를 둔다). 너무 크면 묶는다: 그림이 그 높이에 맞춰 줄어든다.
    layout.viewWidth = viewWidthFor (layout.barsPerRow);
    layout.viewHeight = std::min (maxViewHeight, ScoreView::rowHeightFor (layout.viewWidth, layout.barsPerRow) + 1);
    layout.scale = static_cast<float> (sheetWidth) / static_cast<float> (layout.viewWidth);
    layout.rowHeight = static_cast<float> (layout.viewHeight) * layout.scale;

    const auto rowsIn = [&layout] (float room) { return std::max (1, static_cast<int> (std::floor (room / layout.rowHeight))); };
    layout.rowsOnFirstPage = rowsIn (roomFor (true));
    layout.rowsOnOtherPages = rowsIn (roomFor (false));
    layout.pages = splitRows (layout.numRows, layout.rowsOnFirstPage, layout.rowsOnOtherPages);
    return layout;
}

std::vector<float> Layout::rowTops (int page) const
{
    std::vector<float> tops;

    if (! juce::isPositiveAndBelow (page, static_cast<int> (pages.size())))
        return tops;

    const auto count = pages[static_cast<std::size_t> (page)].numRows;
    const auto room = roomFor (page == 0);

    // 줄 사이의 틈: 그 줄 수를 쪽의 높이에 고르게 펼 때의 틈. 마지막 쪽은 꽉 찬 쪽의 틈을 쓴다 (줄이 적어도 벌어지지 않는다).
    const auto isLast = page + 1 == static_cast<int> (pages.size());
    const auto spread = isLast ? std::max (count, page == 0 ? rowsOnFirstPage : rowsOnOtherPages) : count;
    const auto gap = spread > 1 ? juce::jlimit (0.0f, 0.5f * rowHeight, (room - static_cast<float> (spread) * rowHeight) / static_cast<float> (spread - 1)) : 0.0f;
    const auto top = marginTop + (page == 0 ? headerHeight : 0.0f);

    for (int i = 0; i < count; ++i)
        tops.push_back (top + static_cast<float> (i) * (rowHeight + gap));

    return tops;
}

juce::Point<float> pageSize()
{
    return { pageWidth, pageHeight };
}

//==============================================================================
Result writePdf (const hvd::Score& score, const Options& options, const juce::File& file)
{
    Sheet sheet (score, options);

    Result result;
    result.numPages = sheet.getNumPages();
    result.numRows = sheet.getLayout().numRows;

    const auto written = writeThroughTemporary (file, [&sheet] (juce::OutputStream& stream)
    {
        PdfWriter pdf (stream);

        for (int page = 0; page < sheet.getNumPages(); ++page)
            pdf.addPage (sheet.render (page, pdfDotsPerInch));

        pdf.finish();
        return true;
    });

    if (written)
        result.files.add (file);
    else
        result.error = cannotWrite (file);

    return result;
}

Result writeImages (const hvd::Score& score, const Options& options, const juce::File& file)
{
    Sheet sheet (score, options);

    Result result;
    result.numPages = sheet.getNumPages();
    result.numRows = sheet.getLayout().numRows;

    for (int page = 0; page < sheet.getNumPages(); ++page)
    {
        const auto target = sheet.getNumPages() == 1 ? file
                                                     : file.getSiblingFile (file.getFileNameWithoutExtension() + "-" + juce::String (page + 1) + file.getFileExtension());
        const auto image = sheet.render (page, imageDotsPerInch);

        if (! writeThroughTemporary (target, [&image] (juce::OutputStream& stream) { return juce::PNGImageFormat().writeImageToStream (image, stream); }))
        {
            result.error = cannotWrite (target);
            return result;
        }

        result.files.add (target);
    }

    // 여러 장으로 나뉘었으면 고른 이름의 파일은 쓰이지 않는다. 전에 한 쪽으로 내보낸 것이 남아 있으면 지운다.
    if (sheet.getNumPages() > 1)
        file.deleteFile();

    return result;
}

} // namespace scoresheet
