#include "MasterGainSlider.h"

namespace
{

constexpr int valueBoxWidth = 50;
constexpr int valueBoxHeight = 22;

} // namespace

MasterGainSlider::MasterGainSlider (Session& sessionToUse)
    : session (sessionToUse)
{
    setSliderStyle (juce::Slider::LinearHorizontal);
    setTextBoxStyle (juce::Slider::TextBoxRight, false, valueBoxWidth, valueBoxHeight);
    setRange (0.0, AudioHost::maxMasterGain, 0.01);
    setNumDecimalPlacesToDisplay (2);

    // 배율은 화면마다 같은 꼴로: ×1.60 (패드 음량 ×1.00, 반주 음량 ×0.70과 같다)
    textFromValueFunction = [] (double value) { return ko ("×") + juce::String (value, 2); };
    valueFromTextFunction = [] (const juce::String& text) { return text.retainCharacters ("0123456789.").getDoubleValue(); };
    setDoubleClickReturnValue (true, AudioHost::defaultMasterGain);
    setScrollWheelEnabled (false);
    setTooltip (ko ("전체 음량: 드럼과 메트로놈. 두 번 누르면 ") + juce::String (AudioHost::defaultMasterGain, 1));
    ui::noFocus (*this);

    setValue (session.getMasterGain(), juce::dontSendNotification);
    updateText();

    onValueChange = [this] { session.setMasterGain (static_cast<float> (getValue())); };

    // 다른 슬라이더나 키로 바꾼 값을 따라간다.
    startTimerHz (10);
}

MasterGainSlider::~MasterGainSlider()
{
    stopTimer();
}

void MasterGainSlider::setValueBoxShown (bool shouldShow)
{
    if (shouldShow != (getTextBoxPosition() != juce::Slider::NoTextBox))
        setTextBoxStyle (shouldShow ? juce::Slider::TextBoxRight : juce::Slider::NoTextBox, false, valueBoxWidth, valueBoxHeight);
}

juce::String MasterGainSlider::getTextFromValue (double value)
{
    return juce::String::fromUTF8 ("\xc3\x97") + juce::String (value, 2);
}

double MasterGainSlider::getValueFromText (const juce::String& text)
{
    return text.retainCharacters ("0123456789.").getDoubleValue();
}

void MasterGainSlider::timerCallback()
{
    if (! isMouseButtonDown() && std::abs (getValue() - session.getMasterGain()) > 0.001)
        setValue (session.getMasterGain(), juce::dontSendNotification);
    updateText();
}
