#include "PluginEditor.h"
#include "AbCompare.h"
#include "Parameters.h"
#include "Presets.h"

using namespace dnaorbit;
using dnaorbit::ui::DnaLookAndFeel;
using dnaorbit::ui::jp;

namespace
{
    juce::Path chevron (bool pointsRight)
    {
        juce::Path p;
        const float tip = pointsRight ? 10.5f : 5.5f, back = pointsRight ? 6.0f : 10.0f;
        p.startNewSubPath (back, 3.5f);
        p.lineTo (tip, 8.0f);
        p.lineTo (back, 12.5f);
        return p;
    }

    /** A hooked arrow: leftwards for undo, mirrored for redo. */
    juce::Path undoArrow (bool mirrored)
    {
        juce::Path p;
        p.startNewSubPath (6.0f, 2.5f);
        p.lineTo (2.5f, 6.0f);
        p.lineTo (6.0f, 9.5f);
        p.startNewSubPath (2.5f, 6.0f);
        p.lineTo (9.5f, 6.0f);
        p.cubicTo (12.2f, 6.0f, 13.5f, 7.8f, 13.5f, 9.7f);
        p.cubicTo (13.5f, 11.8f, 12.0f, 13.5f, 9.5f, 13.5f);
        p.lineTo (6.5f, 13.5f);
        if (mirrored)
            p.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f).translated (16.0f, 0.0f));
        return p;
    }
}

// --- Small header buttons --------------------------------------------------------

void DNAOrbitAudioProcessorEditor::IconButton::paintButton (juce::Graphics& g, bool isHighlighted, bool isDown)
{
    getLookAndFeel().drawButtonBackground (g, *this, DnaLookAndFeel::controlColour(), isHighlighted, isDown);
    g.setColour (DnaLookAndFeel::textColour().withAlpha (isEnabled() ? 1.0f : 0.35f));
    g.strokePath (icon, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                  juce::AffineTransform::translation ((float) getWidth() * 0.5f - 8.0f, (float) getHeight() * 0.5f - 8.0f));
}

void DNAOrbitAudioProcessorEditor::AbButton::paintButton (juce::Graphics& g, bool isHighlighted, bool isDown)
{
    getLookAndFeel().drawButtonBackground (g, *this, DnaLookAndFeel::controlColour(), isHighlighted, isDown);

    auto area = getLocalBounds().toFloat().reduced (3.0f);
    for (int slot = 0; slot < 2; ++slot)
    {
        const auto cell = slot == 0 ? area.removeFromLeft (area.getWidth() * 0.5f) : area;
        const bool active = slot == activeSlot;
        if (active)
        {
            g.setColour (DnaLookAndFeel::strandAColour());
            g.fillRoundedRectangle (cell, 3.5f);
        }
        g.setColour (active ? DnaLookAndFeel::backgroundColour() : DnaLookAndFeel::dimTextColour());
        g.setFont (DnaLookAndFeel::uiFont (13.0f, true));
        g.drawText (slot == 0 ? "A" : "B", cell, juce::Justification::centred);
    }
}

void DNAOrbitAudioProcessorEditor::FoldButton::paintButton (juce::Graphics& g, bool isHighlighted, bool isDown)
{
    getLookAndFeel().drawButtonBackground (g, *this, DnaLookAndFeel::controlColour(), isHighlighted, isDown);

    const auto area = getLocalBounds().toFloat();
    juce::Path triangle;
    triangle.addTriangle (-4.0f, -2.5f, 4.0f, -2.5f, 0.0f, 3.5f); // points down: open
    if (! getToggleState())
        triangle.applyTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi));
    g.setColour (DnaLookAndFeel::strandAColour());
    g.fillPath (triangle, juce::AffineTransform::translation (15.0f, area.getCentreY()));

    g.setColour (DnaLookAndFeel::textColour());
    g.setFont (DnaLookAndFeel::uiFont (13.0f, true));
    g.drawText (getButtonText(), area.withTrimmedLeft (27.0f), juce::Justification::centredLeft);
}

// --- Construction --------------------------------------------------------------------

DNAOrbitAudioProcessorEditor::DNAOrbitAudioProcessorEditor (DNAOrbitAudioProcessor& p)
    : AudioProcessorEditor (&p),
      processorRef (p),
      helixView (p.getEngine(), [&p] { return p.currentGeometry(); }),
      previousPresetButton (jp ("前のプリセット"), chevron (false)),
      nextPresetButton (jp ("次のプリセット"), chevron (true)),
      undoButton (jp ("元に戻す"), undoArrow (false)),
      redoButton (jp ("やり直す"), undoArrow (true))
{
    setLookAndFeel (&lookAndFeel);

    setUpHeader();

    helixView.setTitle (jp ("DNAの3D表示"));
    helixView.setTooltip (jp ("いま音が通っているDNAです。音の計算と同じ寸法で描いています。\n")
                          + jp ("中央の丸があなたの頭。左の音と右の音が、それぞれの鎖に乗って反対向きに走り、")
                          + jp ("光っている粒(リン酸)から音が出ています。右下は、頭の位置での断面です。\n")
                          + jp ("上下ドラッグで大きさ、左右ドラッグで鎖での残り、ホイールで速さが変わります。")
                          + jp ("Shiftで微調整、ダブルクリックで初期値に戻ります。"));
    helixView.setControlledParameters (p.apvts.getParameter (params::sizeID), p.apvts.getParameter (params::trailID),
                                       p.apvts.getParameter (params::rateID), &p.edits);
    addAndMakeVisible (helixView);

    readouts.setTitle (jp ("いまの状態"));
    readouts.setTooltip (jp ("2本の開き: 頭の位置で、2本の鎖が左右にどれだけ離れているかです。らせんなので、1周で2回開きます。\n")
                         + jp ("左右の相関: +1でモノラル、0で左右が無関係、マイナスはモノラルにすると音が痩せる状態です。\n")
                         + jp ("出力: ピーク値。0dBを超えると、書き出しや後段で歪むことがあります。"));
    addAndMakeVisible (readouts);

    transportStatusLabel.setFont (DnaLookAndFeel::uiFont (12.0f));
    transportStatusLabel.setJustificationType (juce::Justification::centredRight);
    transportStatusLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (transportStatusLabel);

    setUpMainControls();
    setUpFoldout();

    // Clicks must not take the keyboard away from the host, whose space bar
    // would otherwise press whichever button was clicked last. Tab still works.
    for (auto* child : getChildren())
        if (dynamic_cast<juce::Button*> (child) != nullptr || dynamic_cast<juce::ComboBox*> (child) != nullptr)
            child->setMouseClickGrabsKeyboardFocus (false);

    // Read before anything below lays the editor out, since resized() saves
    // the size it is given.
    const juce::ScopedLock lock (p.stateLock);
    const int savedWidth  = uiStateTree().getProperty (params::editorWidthPropertyID, defaultWidth);
    const int savedHeight = uiStateTree().getProperty (params::editorHeightPropertyID, defaultHeight);

    showFoldout ((int) uiStateTree().getProperty (params::editorPagePropertyID, 0) == 1);

    setResizable (true, true);
    setSize (juce::jlimit (minWidth, maxWidth, savedWidth),
             juce::jlimit (unfolded ? minHeightUnfolded : minHeight, maxHeight, savedHeight));

    // For the undo shortcuts: unhandled key presses bubble up to here.
    setWantsKeyboardFocus (true);
    addMouseListener (this, true); // see mouseDown()

    // Whatever peaked while no editor was open is old news.
    p.getEngine().takeOutputPeaks();
    timerCallback();
    startTimerHz (24);
}

DNAOrbitAudioProcessorEditor::~DNAOrbitAudioProcessorEditor()
{
    stopTimer();
    removeMouseListener (this);
    setLookAndFeel (nullptr);
}

void DNAOrbitAudioProcessorEditor::setUpHeader()
{
    titleLabel.setText ("DNA ORBIT", juce::dontSendNotification);
    titleLabel.setFont (DnaLookAndFeel::uiFont (19.0f, true));
    titleLabel.setBorderSize ({});
    titleLabel.setTooltip (jp ("DNA Orbit ") + juce::String (JucePlugin_VersionString)
                           + jp ("\n音がDNAの中を通ると、どう聴こえるか。本物の寸法比から計算しています。\n")
                           + jp ("頭部の測定データ: B. Gardner, K. Martin, MIT Media Lab (1994)"));
    addAndMakeVisible (titleLabel);

    // --- Presets ---------------------------------------------------------------------
    const char* category = nullptr;
    for (int i = 0; i < presets::numPresets; ++i)
    {
        const auto& preset = presets::presets[i];
        if (category == nullptr || jp (category) != jp (preset.category))
        {
            category = preset.category;
            presetBox.addSectionHeading (jp (category));
        }
        presetBox.addItem (jp (preset.name), i + 1);
    }
    presetBox.setTextWhenNothingSelected (jp ("プリセットを選ぶ"));
    presetBox.setTitle (jp ("プリセット"));
    presetBox.setTooltip (jp ("まずここから選ぶのがおすすめです。つまみは後から微調整できます。"));
    presetBox.onChange = [this]
    {
        if (const int index = presetBox.getSelectedId() - 1; index >= 0)
            applyPreset (index);
    };
    addAndMakeVisible (presetBox);

    previousPresetButton.onClick = [this] { stepPreset (-1); };
    nextPresetButton.onClick     = [this] { stepPreset (+1); };

    revertButton.setButtonText (jp ("戻す"));
    revertButton.setTooltip (jp ("動かしたつまみを、選んでいるプリセットの値に戻します。"));
    revertButton.onClick = [this]
    {
        if (currentPresetIndex >= 0)
            applyPreset (currentPresetIndex);
    };
    addAndMakeVisible (revertButton);

    // --- Undo, A/B ----------------------------------------------------------------------
    undoButton.onClick = [this] { undo(); };
    redoButton.onClick = [this] { redo(); };
   #if JUCE_MAC
    const juce::String modifier = "Cmd";
   #else
    const juce::String modifier = "Ctrl";
   #endif
    undoButton.setTooltip (jp ("元に戻す (") + modifier + "+Z)");
    redoButton.setTooltip (jp ("やり直す (") + modifier + "+Shift+Z)");
    previousPresetButton.setTooltip (jp ("前のプリセット"));
    nextPresetButton.setTooltip (jp ("次のプリセット"));
    for (auto* button : { &previousPresetButton, &nextPresetButton, &undoButton, &redoButton })
        addAndMakeVisible (*button);

    abButton.setTooltip (jp ("2つの設定(AとB)を切り替えて聴き比べます。どちらもプロジェクトに保存されます。\n")
                         + jp ("切り替えると、元に戻す履歴は消えます。"));
    abButton.onClick = [this]
    {
        const juce::ScopedLock lock (processorRef.stateLock);
        ab::toggle (processorRef.apvts, &processorRef.edits);
        timerCallback();
    };
    addAndMakeVisible (abButton);

    copyButton.onClick = [this]
    {
        const juce::ScopedLock lock (processorRef.stateLock);
        ab::copyActiveToOther (processorRef.apvts);
    };
    addAndMakeVisible (copyButton);

    // --- Monitoring ------------------------------------------------------------------------
    const auto setUpLatch = [this] (juce::TextButton& button, std::unique_ptr<ButtonAttachment>& attachment,
                                    const char* paramID, const juce::String& off, const juce::String& on, juce::Colour colour)
    {
        button.setClickingTogglesState (true);
        button.setColour (juce::TextButton::buttonOnColourId, colour);
        // The wording changes along with the colour, so the state never
        // depends on being able to tell the colours apart.
        button.onStateChange = [&button, off, on]
        {
            button.setButtonText (button.getToggleState() ? on : off);
        };
        button.setButtonText (off);
        attachment = std::make_unique<ButtonAttachment> (processorRef.apvts, paramID, button);
        addAndMakeVisible (button);
    };

    setUpLatch (monoPreviewButton, monoPreviewAttachment, params::monoPreviewID,
                jp ("モノ確認"), jp ("モノ確認中"), DnaLookAndFeel::centreDriftColour());
    monoPreviewButton.setTooltip (jp ("出力をモノラルにまとめて試聴し、打ち消し合いがないか確かめます。\n")
                                  + jp ("試聴専用です。オフラインの書き出しには反映されません。"));

    setUpLatch (bypassButton, bypassAttachment, params::softBypassID,
                jp ("バイパス"), jp ("バイパス中"), DnaLookAndFeel::warningColour());
    bypassButton.setTooltip (jp ("原音と聴き比べます。約30msでなめらかに切り替わり、クリックは出ません。\n")
                             + jp ("対応ホストでは、ホスト側のバイパスボタンと連動します。"));
}

void DNAOrbitAudioProcessorEditor::setUpMainControls()
{
    setUpKnob (rateKnob, params::rateID, jp ("速さ"), jp ("1巻きを通り抜ける時間"),
               jp ("DNAの1巻き分を通り抜けるのにかかる時間です。その間に、2本の鎖は2回開いて2回閉じます。"));
    setUpKnob (sizeKnob, params::sizeID, jp ("DNAの大きさ"), jp ("鎖までの距離"),
               jp ("DNAを何メートルの大きさに拡大するかです。本物の半径は約1ナノメートルで、そのままでは音と関わりません。\n")
               + jp ("小さいと鎖が耳元に近づき、大きいと遠くから包まれます。2本の太さの比や巻き方は変わりません。"));
    setUpKnob (trailKnob, params::trailID, jp ("鎖での残り"), jp ("音が消えるまでの長さ"),
               jp ("音が鎖を何巻き分走ったら消えるか(60dB下がるか)です。短いと2本がくっきりし、開閉が分かりやすくなります。")
               + jp ("長いと、離れた場所からの音が重なって響きが増えます。\n実測値がないため、耳で決めるつまみです。"));
    setUpKnob (outputKnob, params::outputID, jp ("出力"), jp ("最終音量"), jp ("最終的な出力音量です。"));
    if (const auto* output = processorRef.apvts.getParameter (params::outputID))
        outputKnob.slider.getProperties().set (DnaLookAndFeel::arcOriginProperty, output->convertTo0to1 (0.0f));
}

void DNAOrbitAudioProcessorEditor::setUpFoldout()
{
    foldButton.setButtonText (jp ("くわしく調整"));
    foldButton.setTooltip (jp ("DNAの形、音の通り道、聴き方、動き方を細かく変えられます。"));
    foldButton.onClick = [this] { setUnfolded (! unfolded); };
    addAndMakeVisible (foldButton);

    realShapeButton.setButtonText (jp ("本物の値に戻す"));
    realShapeButton.setTooltip (jp ("開き角、塩基対の数と間隔、巻く向き、鎖の中の速さを、本物のDNAで測られた値に戻します。\n")
                                + jp ("速さや大きさなど、本物に答えがないものは変わりません。"));
    realShapeButton.onClick = [this]
    {
        const juce::ScopedLock lock (processorRef.stateLock);
        realdna::restore (processorRef.apvts, &processorRef.edits);
        timerCallback();
    };
    addAndMakeVisible (realShapeButton);

    const char* names[] = { "DNAの形", "音の通り道", "聴き方", "動き" };
    for (std::size_t i = 0; i < headings.size(); ++i)
    {
        headings[i].setText (jp (names[i]), juce::dontSendNotification);
        headings[i].setFont (DnaLookAndFeel::uiFont (12.0f, true));
        headings[i].setColour (juce::Label::textColourId, DnaLookAndFeel::strandAColour());
        headings[i].setBorderSize ({});
        addAndMakeVisible (headings[i]);
    }

    // --- Shape -----------------------------------------------------------------------------
    setUpKnob (strandAngleKnob, params::strandAngleID, jp ("2本の開き角"), jp ("本物は144°"),
               jp ("向かい合う2本の鎖が、軸のまわりで何度離れているかです。本物は真向かい(180°)ではなく、")
               + jp ("このずれが広い溝と狭い溝を作ります。180°にすると左右対称のらせんになります。"));
    setUpKnob (pairsPerTurnKnob, params::pairsPerTurnID, jp ("1巻きの塩基対"), jp ("本物は10.5"),
               jp ("1周するあいだに並ぶ塩基対の数です。少ないほど急に巻きます。"));
    setUpKnob (riseKnob, params::riseID, jp ("塩基対の間隔"), jp ("本物は3.32Å"),
               jp ("塩基対1つごとの、軸方向の間隔です。大きいほど、らせんが縦に伸びます。(Å = 0.1ナノメートル)"));
    setUpChoice (handedness, params::handednessID, jp ("巻く向き"), { jp ("右巻き(本物)"), jp ("左巻き") },
                 jp ("らせんの巻く向きです。生き物のDNAのほとんどは右巻きです。"));

    // --- Path ----------------------------------------------------------------------------------
    setUpKnob (strandSpeedKnob, params::strandSpeedID, jp ("鎖の中の速さ"), jp ("本物は約1.27倍"),
               jp ("音が鎖の中を伝わる速さが、周りの何倍かです。DNA繊維での測定値(約1.9km/秒)と水中の音速の比を使っています。\n")
               + jp ("遅くすると、離れた場所の音ほど遅れて届き、響きがばらけます。"));
    setUpKnob (entryKnob, params::entryID, jp ("音の入口"), jp ("頭からの距離"),
               jp ("音が鎖に乗る場所です。0で頭の真横。増やすと離れた場所から乗り、鎖を走って頭のそばを通り過ぎます。"));
    setUpChoice (readDirection, params::readDirectionID, jp ("走る向き"), { jp ("3'→5'(読む向き)"), jp ("5'→3'") },
                 jp ("音が鎖を走る向きです。2本は逆向きに並んでいるので、どちらを選んでも、2本の音は反対へ走ります。\n")
                 + jp ("3'→5'は、生き物の酵素が鎖を読むときの向きです。"));

    // --- Listener --------------------------------------------------------------------------------
    setUpKnob (headAmountKnob, params::headAmountID, jp ("頭の影響"), jp ("耳での音色の変化"),
               jp ("方向によって変わる、頭と耳の音色をどれだけ加えるかです。実際の頭部模型の測定値を使っています。\n")
               + jp ("ヘッドホンでは100%が自然です。スピーカーで聴くときは下げてください。"));
    setUpKnob (headSizeKnob, params::headSizeID, jp ("頭の大きさ"), jp ("両耳の時間差"),
               jp ("頭の直径です。左右の耳に届く時間の差が変わります。自分に合うと、方向がはっきりします。"));
    setUpChoice (orientation, params::orientationID, jp ("姿勢"), { jp ("DNAに沿って立つ"), jp ("進む方向を向く") },
                 jp ("DNAに対する頭の向きです。「立つ」では鎖が頭のまわりを回り、")
                 + jp ("「進む方向を向く」では、トンネルのように前から後ろへ抜けていきます。"));
    setUpToggle (autoGainButton, autoGainAttachment, params::autoGainID, jp ("音量をそろえる"),
                 jp ("DNAの形や大きさを変えても、入力とほぼ同じ音量になるように合わせます。オフにすると、計算どおりの音量になります。"));

    // --- Motion ----------------------------------------------------------------------------------
    setUpToggle (syncButton, syncAttachment, params::syncID, jp ("テンポ同期"),
                 jp ("ホストのテンポに合わせて進みます。テンポが取得できない場合は「速さ」の値で動きます。"));
    setUpChoice (division, params::divisionID, jp ("1巻き"),
                 { jp ("4小節"), jp ("2小節"), jp ("1小節"), jp ("1/2小節"), jp ("1/4小節"), jp ("1/8小節") },
                 jp ("テンポ同期・ホスト同期のとき、どれだけの長さで1巻き分進むかです。"));
    setUpChoice (phaseMode, params::phaseModeID, jp ("位置"),
                 { jp ("フリー"), jp ("リトリガー"), jp ("ホスト同期") },
                 jp ("フリー: 自由に進み続けます。\nリトリガー: 再生を始めるたびに開始位置へ戻ります。\n")
                 + jp ("ホスト同期: 曲の再生位置から場所が決まるので、何度再生しても、書き出しても同じ動きになります。"));
    setUpChoice (direction, params::directionID, jp ("進む向き"), { jp ("上へ"), jp ("下へ") },
                 jp ("DNAの中をどちらへ進むかです。鎖が回って聴こえる向きも逆になります。"));
    setUpKnob (startPhaseKnob, params::startPhaseID, jp ("開始位置"), jp ("らせんの角度"),
               jp ("リトリガーで戻る位置、およびホスト同期の基準となる位置を、らせんの角度で決めます。フリーのときは音に影響しません。"));
}

void DNAOrbitAudioProcessorEditor::setUpKnob (Knob& knob, const char* paramID, const juce::String& name,
                                              const juce::String& hint, const juce::String& tooltip)
{
    const auto fullTooltip = tooltip + jp ("\nShift+ドラッグで微調整、ダブルクリックで初期値。");

    knob.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 19);
    knob.slider.setTooltip (fullTooltip);
    knob.slider.setTitle (name);
    knob.slider.attachTo (processorRef.apvts, paramID);
    addAndMakeVisible (knob.slider);
    // The text box was built before the slider had this look-and-feel.
    knob.slider.sendLookAndFeelChange();

    knob.hint = hint;
    for (auto* label : { &knob.nameLabel, &knob.hintLabel })
    {
        label->setJustificationType (juce::Justification::centred);
        label->setBorderSize ({});
        label->setTooltip (fullTooltip);
        label->setAccessible (false); // the slider itself carries the name
        addAndMakeVisible (*label);
    }
    knob.nameLabel.setText (name, juce::dontSendNotification);
    knob.hintLabel.setText (hint, juce::dontSendNotification);
    knob.hintLabel.setColour (juce::Label::textColourId, DnaLookAndFeel::dimTextColour());
}

void DNAOrbitAudioProcessorEditor::setUpChoice (Choice& choice, const char* paramID, const juce::String& name,
                                                const juce::StringArray& items, const juce::String& tooltip)
{
    choice.label.setText (name, juce::dontSendNotification);
    choice.label.setFont (DnaLookAndFeel::uiFont (12.0f));
    choice.label.setColour (juce::Label::textColourId, DnaLookAndFeel::dimTextColour());
    choice.label.setBorderSize ({});
    choice.label.setTooltip (tooltip);
    choice.label.setAccessible (false);
    addAndMakeVisible (choice.label);

    choice.box.addItemList (items, 1);
    choice.box.setTitle (name);
    choice.box.setTooltip (tooltip);
    addAndMakeVisible (choice.box);
    choice.attachment = std::make_unique<ComboAttachment> (processorRef.apvts, paramID, choice.box);
}

void DNAOrbitAudioProcessorEditor::setUpToggle (juce::ToggleButton& button, std::unique_ptr<ButtonAttachment>& attachment,
                                                const char* paramID, const juce::String& name, const juce::String& tooltip)
{
    button.setButtonText (name);
    button.setTooltip (tooltip);
    addAndMakeVisible (button);
    attachment = std::make_unique<ButtonAttachment> (processorRef.apvts, paramID, button);
}

// --- Actions -------------------------------------------------------------------------------

juce::ValueTree DNAOrbitAudioProcessorEditor::uiStateTree() const
{
    return processorRef.apvts.state.getOrCreateChildWithName (params::uiStateNodeID, nullptr);
}

float DNAOrbitAudioProcessorEditor::parameterValue (const char* paramID) const
{
    return processorRef.apvts.getRawParameterValue (paramID)->load();
}

void DNAOrbitAudioProcessorEditor::applyPreset (int presetIndex)
{
    const juce::ScopedLock lock (processorRef.stateLock);
    presets::apply (processorRef.apvts, presets::presets[presetIndex], &processorRef.edits);
    timerCallback();
}

void DNAOrbitAudioProcessorEditor::stepPreset (int step)
{
    const int count = presets::numPresets;
    applyPreset (currentPresetIndex < 0 ? (step > 0 ? 0 : count - 1)
                                        : (currentPresetIndex + step + count) % count);
}

void DNAOrbitAudioProcessorEditor::undo()
{
    const juce::ScopedLock lock (processorRef.stateLock);
    processorRef.edits.undo();
    timerCallback();
}

void DNAOrbitAudioProcessorEditor::redo()
{
    const juce::ScopedLock lock (processorRef.stateLock);
    processorRef.edits.redo();
    timerCallback();
}

// Also called for every child (see the constructor). A click
// anywhere brings the undo shortcuts to life without leaving a button focused.
void DNAOrbitAudioProcessorEditor::mouseDown (const juce::MouseEvent& event)
{
    if (dynamic_cast<juce::TextEditor*> (event.eventComponent) == nullptr)
        grabKeyboardFocus();
}

bool DNAOrbitAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0))
    {
        undo();
        return true;
    }

    if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)
        || key == juce::KeyPress ('y', juce::ModifierKeys::commandModifier, 0))
    {
        redo();
        return true;
    }

    return false;
}

void DNAOrbitAudioProcessorEditor::setUnfolded (bool shouldBeUnfolded)
{
    if (shouldBeUnfolded == unfolded)
        return;

    const int before = getHeight(); // the new size limits may already change it
    showFoldout (shouldBeUnfolded);

    // Make room below rather than squeezing the picture, as far as the screen
    // allows, and give back exactly that much later.
    int wanted = before - heightAddedByFoldout;
    if (unfolded)
    {
        wanted = before + foldoutHeight;
        if (const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
            wanted = juce::jmin (wanted, juce::jmax (before, juce::roundToInt (display->userBounds.getHeight()) - 90));
        wanted = juce::jlimit (minHeightUnfolded, maxHeight, wanted);
        heightAddedByFoldout = wanted - before;
    }
    setSize (getWidth(), juce::jlimit (unfolded ? minHeightUnfolded : minHeight, maxHeight, wanted));
}

void DNAOrbitAudioProcessorEditor::showFoldout (bool shouldBeUnfolded)
{
    unfolded = shouldBeUnfolded;
    {
        const juce::ScopedLock lock (processorRef.stateLock);
        uiStateTree().setProperty (params::editorPagePropertyID, unfolded ? 1 : 0, nullptr);
    }

    for (auto* knob : { &strandAngleKnob, &pairsPerTurnKnob, &riseKnob, &strandSpeedKnob, &entryKnob,
                        &headAmountKnob, &headSizeKnob, &startPhaseKnob })
    {
        knob->slider.setVisible (unfolded);
        knob->nameLabel.setVisible (unfolded);
        knob->hintLabel.setVisible (unfolded);
    }
    for (auto* choice : { &handedness, &readDirection, &orientation, &division, &phaseMode, &direction })
    {
        choice->label.setVisible (unfolded);
        choice->box.setVisible (unfolded);
    }
    for (auto& heading : headings)
        heading.setVisible (unfolded);
    syncButton.setVisible (unfolded);
    autoGainButton.setVisible (unfolded);

    foldButton.setToggleState (unfolded, juce::dontSendNotification);
    foldButton.setTitle (unfolded ? jp ("くわしく調整: 開いています") : jp ("くわしく調整: 閉じています"));

    setResizeLimits (minWidth, unfolded ? minHeightUnfolded : minHeight, maxWidth, maxHeight);
    resized();
    repaint();
}

// --- Periodic refresh --------------------------------------------------------------------------
//
// Everything that can change behind the editor's back - automation, undo, state
// loads, the transport - is simply re-read here, rather than tracked through a
// listener per source. The setters below do nothing when nothing changed.

void DNAOrbitAudioProcessorEditor::timerCallback()
{
    // Never wait here: if the host is busy loading or saving state on another
    // thread, the next tick is soon enough.
    const juce::ScopedTryLock lock (processorRef.stateLock);
    if (! lock.isLocked())
        return;

    refreshHeader();
    refreshTransport();
    refreshInertControls();

    const auto peaks = processorRef.getEngine().takeOutputPeaks();
    const float rate = processorRef.getEffectiveRateHzForUi();

    ui::ReadoutPanel::Data data;
    const auto geometry = processorRef.currentGeometry();
    data.isRealShape = realdna::isReal (processorRef.apvts);
    data.secondsPerTurn = rate > 0.0f ? 1.0f / rate : 0.0f;
    data.pitchMetres = (float) (geometry.shape.pitch() * geometry.radius);
    data.opening = helixView.getOpening();
    data.correlation = helixView.getCorrelation();
    data.peakLeft = peaks.left;
    data.peakRight = peaks.right;
    readouts.update (data);

    realShapeButton.setVisible (unfolded || ! data.isRealShape);
    realShapeButton.setEnabled (! data.isRealShape);

    helixView.setBypassed (parameterValue (params::softBypassID) > 0.5f);
}

void DNAOrbitAudioProcessorEditor::refreshHeader()
{
    currentPresetIndex = presets::indexOf (uiStateTree().getProperty (params::presetNamePropertyID).toString());
    presetBox.setSelectedId (currentPresetIndex + 1, juce::dontSendNotification);

    revertButton.setEnabled (currentPresetIndex >= 0
                             && ! presets::matchesCurrentState (processorRef.apvts, presets::presets[currentPresetIndex]));

    undoButton.setEnabled (processorRef.edits.canUndo());
    redoButton.setEnabled (processorRef.edits.canRedo());

    const int slot = ab::activeSlot (processorRef.apvts);
    if (slot != abButton.activeSlot || copyButton.getButtonText().isEmpty())
    {
        abButton.activeSlot = slot;
        abButton.setTitle (slot == 0 ? jp ("聴き比べ: いまはA") : jp ("聴き比べ: いまはB"));
        abButton.repaint();
        copyButton.setButtonText (slot == 0 ? jp ("A→B") : jp ("B→A"));
        copyButton.setTooltip (slot == 0 ? jp ("いま聴いているAの設定を、Bへコピーします。")
                                         : jp ("いま聴いているBの設定を、Aへコピーします。"));
    }
}

void DNAOrbitAudioProcessorEditor::refreshTransport()
{
    using Source = DNAOrbitAudioProcessor::RateSource;

    juce::String text;
    auto colour = DnaLookAndFeel::dimTextColour();
    const auto source = processorRef.getRateSourceForUi();
    const int mode = phaseMode.box.getSelectedItemIndex();

    if (source == Source::lockedToHost)
    {
        text = jp ("ホスト同期 — 曲の位置に追従中");
        colour = DnaLookAndFeel::strandAColour();
    }
    else if (source == Source::syncFallbackNoTempo)
    {
        // Sync is on but has nothing to sync to: a plain "SYNC" would be a lie.
        text = jp ("ホストのテンポが不明 — 「速さ」の値で動作中");
        colour = DnaLookAndFeel::warningColour();
    }
    else
    {
        if (source == Source::syncedToHost)
        {
            text = jp ("テンポ同期中");
            colour = DnaLookAndFeel::strandAColour();
        }

        const auto modeText = mode == 1 ? jp ("リトリガー — 再生開始で開始位置へ")
                            : mode == 2 ? (processorRef.isHostPlayingForUi() ? jp ("ホスト同期 — 曲の位置が取得できません")
                                                                             : jp ("ホスト同期 — 再生待ち"))
                                        : juce::String();
        if (modeText.isNotEmpty())
            text = text.isEmpty() ? modeText : text + " / " + modeText;
    }

    transportStatusLabel.setText (text, juce::dontSendNotification);
    transportStatusLabel.setColour (juce::Label::textColourId, colour);
}

void DNAOrbitAudioProcessorEditor::refreshInertControls()
{
    using Source = DNAOrbitAudioProcessor::RateSource;
    const auto source = processorRef.getRateSourceForUi();
    const int mode = juce::roundToInt (parameterValue (params::phaseModeID));
    const bool rateIsInert = source == Source::syncedToHost || source == Source::lockedToHost;

    setInert (rateKnob, rateIsInert, jp ("同期中は無効"));
    helixView.setRateIsInert (rateIsInert);
    setInert (startPhaseKnob, mode == 0, jp ("いまは無効"));
    setInert (division, mode != 2 && parameterValue (params::syncID) < 0.5f);
}

void DNAOrbitAudioProcessorEditor::setInert (Knob& knob, bool isInert, const juce::String& reason)
{
    knob.slider.setAlpha (isInert ? 0.4f : 1.0f);
    knob.nameLabel.setAlpha (isInert ? 0.6f : 1.0f);
    knob.hintLabel.setText (isInert ? reason : knob.hint, juce::dontSendNotification);
    knob.hintLabel.setColour (juce::Label::textColourId,
                              isInert ? DnaLookAndFeel::centreDriftColour() : DnaLookAndFeel::dimTextColour());
}

void DNAOrbitAudioProcessorEditor::setInert (Choice& choice, bool isInert)
{
    choice.box.setAlpha (isInert ? 0.45f : 1.0f);
    choice.label.setAlpha (isInert ? 0.6f : 1.0f);
}

// --- Layout ----------------------------------------------------------------------------------------

void DNAOrbitAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (DnaLookAndFeel::backgroundColour());

    g.setColour (DnaLookAndFeel::panelColour());
    g.fillRoundedRectangle (panelBounds.toFloat(), 6.0f);

    g.setColour (DnaLookAndFeel::outlineColour().withAlpha (0.5f));
    if (unfolded)
        for (const int x : groupDividers)
            g.fillRect (x, foldoutTop + 4, 1, panelBounds.getBottom() - foldoutTop - 16);
}

void DNAOrbitAudioProcessorEditor::resized()
{
    if (getLocalBounds().isEmpty())
        return;

    const juce::ScopedLock lock (processorRef.stateLock);
    uiStateTree().setProperty (params::editorWidthPropertyID, getWidth(), nullptr);
    uiStateTree().setProperty (params::editorHeightPropertyID, getHeight(), nullptr);

    auto area = getLocalBounds().reduced (12);
    layOutHeader (area.removeFromTop (30));
    area.removeFromTop (10);

    const int mainHeight = juce::jlimit (166, 236, juce::roundToInt ((float) (getHeight() - (unfolded ? foldoutHeight : 0)) * 0.28f));
    panelBounds = area.removeFromBottom (mainHeight + (unfolded ? foldoutHeight : 0));
    area.removeFromBottom (10);

    // --- Centre: read-outs | helix ------------------------------------------------------
    readouts.setBounds (area.removeFromLeft (juce::jlimit (164, 210, getWidth() / 5)));
    area.removeFromLeft (10);
    helixView.setBounds (area);

    // --- Main controls, and the bar that unfolds the rest -------------------------------------
    auto panel = panelBounds.reduced (10, 8);
    auto foldout = panel.removeFromBottom (unfolded ? foldoutHeight : 0);
    auto bar = panel.removeFromBottom (28);
    panel.removeFromBottom (6);
    layOutKnobs (panel, { &rateKnob, &sizeKnob, &trailKnob, &outputKnob });

    foldButton.setBounds (bar.removeFromLeft (130));
    bar.removeFromLeft (8);
    realShapeButton.setBounds (bar.removeFromLeft (130));
    transportStatusLabel.setBounds (bar.withTrimmedLeft (12));

    if (unfolded)
    {
        foldout.removeFromTop (10);
        foldoutTop = foldout.getY();
        layOutFoldout (foldout);
    }
}

void DNAOrbitAudioProcessorEditor::layOutHeader (juce::Rectangle<int> bar)
{
    // The fixed-size controls come first; the preset box takes what is left,
    // since its menu opens at full width however narrow the box is.
    titleLabel.setBounds (bar.removeFromLeft (112));

    bypassButton.setBounds (bar.removeFromRight (80));
    bar.removeFromRight (6);
    monoPreviewButton.setBounds (bar.removeFromRight (80));
    bar.removeFromRight (14);
    copyButton.setBounds (bar.removeFromRight (48));
    bar.removeFromRight (4);
    abButton.setBounds (bar.removeFromRight (58));
    bar.removeFromRight (14);
    redoButton.setBounds (bar.removeFromRight (30));
    bar.removeFromRight (4);
    undoButton.setBounds (bar.removeFromRight (30));
    bar.removeFromRight (14);

    auto preset = bar.withSizeKeepingCentre (juce::jmin (bar.getWidth(), 420), bar.getHeight());
    previousPresetButton.setBounds (preset.removeFromLeft (26));
    preset.removeFromLeft (4);
    revertButton.setBounds (preset.removeFromRight (44));
    preset.removeFromRight (4);
    nextPresetButton.setBounds (preset.removeFromRight (26));
    preset.removeFromRight (4);
    presetBox.setBounds (preset);
}

void DNAOrbitAudioProcessorEditor::layOutKnobs (juce::Rectangle<int> row, std::initializer_list<Knob*> knobs)
{
    int remaining = (int) knobs.size();
    for (auto* knob : knobs)
    {
        auto slot = row.removeFromLeft (row.getWidth() / remaining--);
        const bool roomy = slot.getWidth() > 110;
        knob->nameLabel.setFont (DnaLookAndFeel::uiFont (roomy ? 14.0f : 12.0f, true));
        knob->hintLabel.setFont (DnaLookAndFeel::uiFont (roomy ? 12.0f : 11.0f));
        knob->nameLabel.setBounds (slot.removeFromTop (18));
        knob->hintLabel.setBounds (slot.removeFromBottom (15));
        knob->slider.setBounds (slot.reduced (1, 0));
    }
}

void DNAOrbitAudioProcessorEditor::layOutFoldout (juce::Rectangle<int> area)
{
    constexpr int gutter = 18, rowHeight = 25;

    // Four groups, as wide as the number of knobs in them asks for.
    constexpr std::array<int, 4> shares { 29, 22, 22, 27 };
    const int usable = area.getWidth() - 3 * gutter;
    std::array<juce::Rectangle<int>, 4> groups;
    for (std::size_t i = 0; i < groups.size(); ++i)
    {
        groups[i] = i == 3 ? area : area.removeFromLeft (usable * shares[i] / 100);
        if (i < 3)
        {
            groupDividers[i] = area.getX() + gutter / 2;
            area.removeFromLeft (gutter);
        }
        headings[i].setBounds (groups[i].removeFromTop (16));
        groups[i].removeFromTop (4);
    }

    const auto layOutChoice = [] (Choice& choice, juce::Rectangle<int> row)
    {
        choice.label.setBounds (row.removeFromLeft (52));
        choice.box.setBounds (row);
    };

    // --- The first three: knobs, with a menu below and room for a switch ---------------------
    std::array<juce::Rectangle<int>, 3> menus, switches;
    for (std::size_t i = 0; i < 3; ++i)
    {
        switches[i] = groups[i].removeFromBottom (rowHeight);
        groups[i].removeFromBottom (4);
        menus[i] = groups[i].removeFromBottom (rowHeight);
        groups[i].removeFromBottom (6);
    }
    layOutKnobs (groups[0], { &strandAngleKnob, &pairsPerTurnKnob, &riseKnob });
    layOutKnobs (groups[1], { &strandSpeedKnob, &entryKnob });
    layOutKnobs (groups[2], { &headAmountKnob, &headSizeKnob });
    layOutChoice (handedness, menus[0]);
    layOutChoice (readDirection, menus[1]);
    layOutChoice (orientation, menus[2]);
    autoGainButton.setBounds (switches[2]);

    // --- Motion: a column of switches, then one knob --------------------------------------------
    auto column = groups[3].removeFromLeft (groups[3].getWidth() * 62 / 100);
    groups[3].removeFromLeft (6);
    const int gap = juce::jlimit (3, 14, (column.getHeight() - 4 * rowHeight) / 4);
    syncButton.setBounds (column.removeFromTop (rowHeight));
    for (auto* choice : { &division, &phaseMode, &direction })
    {
        column.removeFromTop (gap);
        layOutChoice (*choice, column.removeFromTop (rowHeight));
    }
    layOutKnobs (groups[3].withTrimmedBottom (2 * rowHeight + 10), { &startPhaseKnob });
}
