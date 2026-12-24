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

// --- Construction --------------------------------------------------------------------

DNAOrbitAudioProcessorEditor::DNAOrbitAudioProcessorEditor (DNAOrbitAudioProcessor& p)
    : AudioProcessorEditor (&p),
      processorRef (p),
      helixView (p.getEngine()),
      previousPresetButton (jp ("前のプリセット"), chevron (false)),
      nextPresetButton (jp ("次のプリセット"), chevron (true)),
      undoButton (jp ("元に戻す"), undoArrow (false)),
      redoButton (jp ("やり直す"), undoArrow (true))
{
    setLookAndFeel (&lookAndFeel);

    setUpHeader();

    helixView.setTitle (jp ("軌道の3D表示"));
    helixView.setTooltip (jp ("2つの音像がたどった軌跡です。上端がいま、下へ行くほど過去。中央の線は2つの中点です。\n")
                          + jp ("左右ドラッグで広がり、上下ドラッグで立体感、ホイールで速さが変わります。")
                          + jp ("Shiftで微調整、ダブルクリックで広がりと立体感が初期値に戻ります。"));
    helixView.setControlledParameters (p.apvts.getParameter (params::radiusID), p.apvts.getParameter (params::depthID),
                                       p.apvts.getParameter (params::rateID), &p.edits);
    addAndMakeVisible (helixView);

    readouts.setTitle (jp ("いまの状態"));
    readouts.setTooltip (jp ("中心軸: 2つの音像の中点。固定なら常に0です。\n")
                         + jp ("左右の相関: +1でモノラル、0で左右が無関係、マイナスはモノラルにすると音が痩せる状態です。\n")
                         + jp ("出力: ピーク値。0dBを超えると、書き出しや後段で歪むことがあります。"));
    addAndMakeVisible (readouts);

    basicTabButton.setButtonText (jp ("基本"));
    detailTabButton.setButtonText (jp ("詳細"));
    basicTabButton.onClick  = [this] { showPage (0); };
    detailTabButton.onClick = [this] { showPage (1); };
    for (auto* button : { &basicTabButton, &detailTabButton })
        addAndMakeVisible (*button);

    transportStatusLabel.setFont (DnaLookAndFeel::uiFont (12.0f));
    transportStatusLabel.setJustificationType (juce::Justification::centredRight);
    transportStatusLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (transportStatusLabel);

    setUpBasicPage();
    setUpDetailPage();

    warningLabel.setText (jp ("NULL CORE — モノラルにするとエフェクト音が消えます"), juce::dontSendNotification);
    warningLabel.setFont (DnaLookAndFeel::uiFont (12.0f, true));
    warningLabel.setColour (juce::Label::textColourId, DnaLookAndFeel::warningColour());
    warningLabel.setColour (juce::Label::backgroundColourId, DnaLookAndFeel::panelColour().withAlpha (0.9f));
    warningLabel.setColour (juce::Label::outlineColourId, DnaLookAndFeel::warningColour().withAlpha (0.6f));
    warningLabel.setJustificationType (juce::Justification::centred);
    warningLabel.setInterceptsMouseClicks (false, false);
    addChildComponent (warningLabel);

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

    showPage (uiStateTree().getProperty (params::editorPagePropertyID, 0));

    setResizable (true, true);
    setResizeLimits (minWidth, minHeight, maxWidth, maxHeight);
    setSize (juce::jlimit (minWidth, maxWidth, savedWidth), juce::jlimit (minHeight, maxHeight, savedHeight));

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
                           + jp ("\n2つの音像が、中心軸の反対側を回り続けます。"));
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

void DNAOrbitAudioProcessorEditor::setUpBasicPage()
{
    setUpKnob (rateKnob, params::rateID, jp ("速さ"), jp ("1周する時間"),
               jp ("音像が中心軸を1周するのにかかる時間です。ゆっくりだと自然、速いと目立ちます。"));
    setUpKnob (radiusKnob, params::radiusID, jp ("広がり"), jp ("左右の幅"),
               jp ("2つの音像が左右へどれだけ離れるかです。0%で中央、100%で最大の広がり。"));
    setUpKnob (depthKnob, params::depthID, jp ("立体感"), jp ("前後の奥行き"),
               jp ("前後方向の奥行き感です。0%だと左右の往復だけ、上げると円を描くように聞こえます。"));
    setUpKnob (mixKnob, params::mixID, jp ("効果量"), jp ("原音とのブレンド"),
               jp ("エフェクト音の量です。0%で原音そのまま。30〜60%が使いやすい範囲です。"));
}

void DNAOrbitAudioProcessorEditor::setUpDetailPage()
{
    const auto setUpHeading = [this] (juce::Label& label, const juce::String& text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (DnaLookAndFeel::uiFont (12.0f, true));
        label.setColour (juce::Label::textColourId, DnaLookAndFeel::strandAColour());
        label.setBorderSize ({});
        addAndMakeVisible (label);
    };
    setUpHeading (motionHeading, jp ("動き"));
    setUpHeading (spaceHeading, jp ("空間と音色"));
    setUpHeading (mixHeading, jp ("ミックス"));

    // --- Motion --------------------------------------------------------------------------
    setUpToggle (syncButton, syncAttachment, params::syncID, jp ("テンポ同期"),
                 jp ("ホストのテンポに合わせて回ります。テンポが取得できない場合は「速さ」の値で動きます。"));
    setUpChoice (division, params::divisionID, jp ("1周"),
                 { jp ("4小節"), jp ("2小節"), jp ("1小節"), jp ("1/2小節"), jp ("1/4小節"), jp ("1/8小節") },
                 jp ("テンポ同期・ホスト同期のとき、どれだけの長さで1周するかです。"));
    setUpChoice (phaseMode, params::phaseModeID, jp ("位相"),
                 { jp ("フリー"), jp ("リトリガー"), jp ("ホスト同期") },
                 jp ("フリー: 自由に回り続けます。\nリトリガー: 再生を始めるたびに開始位相へ戻ります。\n")
                 + jp ("ホスト同期: 曲の再生位置から位置が決まるので、何度再生しても、書き出しても同じ動きになります。"));
    setUpChoice (direction, params::directionID, jp ("方向"), { jp ("時計回り"), jp ("反時計回り") },
                 jp ("上から見た回転の向きです。"));
    setUpKnob (symmetryKnob, params::symmetryID, jp ("対称性"), jp ("中心の固定"),
               jp ("100%で2つの音像が正確に反対側を保ち、中心が完全に固定されます。")
               + jp ("下げるとBの速度がわずかに変わり、中心が生き物のように漂い始めます。"));
    setUpKnob (startPhaseKnob, params::startPhaseID, jp ("開始位相"), jp ("基準の角度"),
               jp ("リトリガーで戻る角度、およびホスト同期の基準となる角度です。フリーのときは音に影響しません。"));

    // --- Space ---------------------------------------------------------------------------
    setUpKnob (stereoPreserveKnob, params::stereoPreserveID, jp ("ステレオ保持"), jp ("元の広がり"),
               jp ("エフェクト音に元のステレオ感をどれだけ残すかです。0%は中央成分のみ、")
               + jp ("100%で元の左右の広がりがそのまま加わります。逆位相の素材でも音が消えにくくなります。"));
    setUpKnob (twistKnob, params::twistID, jp ("ねじれ"), jp ("2本の時間差"),
               jp ("2本の音像に与える微小な時間差です。2本を区別しやすくします。極性反転ではありません。"));
    setUpKnob (bassAnchorKnob, params::bassAnchorHzID, jp ("低音アンカー"), jp ("低域を固定"),
               jp ("設定した周波数より下の低音は回さず、元の定位のまま残します。Offで無効。")
               + jp ("キックやベースの中心が動いて不安定に感じるときに上げてください。"));
    setUpChoice (character, params::characterID, jp ("音色"),
                 { jp ("ナチュラル"), jp ("ビビッド"), jp ("ディープ") },
                 jp ("背後に回ったときの音の変化の強さです。ビビッド、ディープと進むほど、背後で暗く、揺れが大きくなります。"));

    // --- Mix ------------------------------------------------------------------------------
    setUpKnob (coreKnob, params::coreID, jp ("中心の芯"), jp ("中央に残す音"),
               jp ("中心軸に元の音をどれだけ残すかです。0%で中心が空洞、上げると中央に芯が現れます。"));
    setUpKnob (outputKnob, params::outputID, jp ("出力"), jp ("最終音量"), jp ("最終的な出力音量です。"));
    if (const auto* output = processorRef.apvts.getParameter (params::outputID))
        outputKnob.slider.getProperties().set (DnaLookAndFeel::arcOriginProperty, output->convertTo0to1 (0.0f));

    setUpToggle (autoGainButton, autoGainAttachment, params::autoGainID, jp ("音量補正"),
                 jp ("エフェクト音の音量を原音に自動で合わせます。")
                 + jp ("オンなら「効果量」を動かしても体感音量がほとんど変わらず、公平に比較できます。"));
    setUpToggle (nullCoreButton, nullCoreAttachment, params::nullCoreID, "NULL CORE",
                 jp ("実験モード。エフェクト音の中央成分を取り除きます。")
                 + jp ("モノラルにまとめるとエフェクト音が消えます。通常は切っておいてください。"));
    nullCoreButton.setColour (juce::ToggleButton::tickColourId, DnaLookAndFeel::warningColour());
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

void DNAOrbitAudioProcessorEditor::showPage (int page)
{
    currentPage = juce::jlimit (0, 1, page);
    const juce::ScopedLock lock (processorRef.stateLock);
    uiStateTree().setProperty (params::editorPagePropertyID, currentPage, nullptr);

    const bool basic = currentPage == 0;

    const auto showKnobs = [] (std::initializer_list<Knob*> knobs, bool visible)
    {
        for (auto* knob : knobs)
        {
            knob->slider.setVisible (visible);
            knob->nameLabel.setVisible (visible);
            knob->hintLabel.setVisible (visible);
        }
    };
    showKnobs ({ &rateKnob, &radiusKnob, &depthKnob, &mixKnob }, basic);
    showKnobs ({ &symmetryKnob, &startPhaseKnob, &stereoPreserveKnob, &twistKnob, &bassAnchorKnob, &coreKnob, &outputKnob }, ! basic);

    for (auto* choice : { &division, &phaseMode, &direction, &character })
    {
        choice->label.setVisible (! basic);
        choice->box.setVisible (! basic);
    }
    for (auto* component : std::initializer_list<juce::Component*> { &syncButton, &autoGainButton, &nullCoreButton,
                                                                      &motionHeading, &spaceHeading, &mixHeading })
        component->setVisible (! basic);

    basicTabButton.setToggleState (basic, juce::dontSendNotification);
    detailTabButton.setToggleState (! basic, juce::dontSendNotification);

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
    data.axisLocked = helixView.isAxisLocked();
    data.secondsPerTurn = rate > 0.0f ? 1.0f / rate : 0.0f;
    data.panA = helixView.getPanA();
    data.panB = helixView.getPanB();
    data.centre = helixView.getCentroidX();
    data.phaseErrorDegrees = helixView.getPhaseErrorDegrees();
    data.correlation = helixView.getCorrelation();
    data.peakLeft = peaks.left;
    data.peakRight = peaks.right;
    readouts.update (data);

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

        const auto modeText = mode == 1 ? jp ("リトリガー — 再生開始で開始位相へ")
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
    const bool nullCore = parameterValue (params::nullCoreID) > 0.5f;
    const bool rateIsInert = source == Source::syncedToHost || source == Source::lockedToHost;

    setInert (rateKnob, rateIsInert, jp ("同期中は無効"));
    helixView.setRateIsInert (rateIsInert);
    // NULL CORE removes exactly the Mid content that Core adds.
    setInert (coreKnob, nullCore, jp ("いまは無効"));
    setInert (startPhaseKnob, mode == 0, jp ("いまは無効"));
    setInert (division, mode != 2 && parameterValue (params::syncID) < 0.5f);

    warningLabel.setVisible (nullCore);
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
    if (currentPage == 1)
        for (const int x : groupDividers)
            g.fillRect (x, panelBounds.getY() + 44, 1, panelBounds.getHeight() - 56);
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

    panelBounds = area.removeFromBottom (juce::jlimit (206, 290, juce::roundToInt ((float) getHeight() * 0.33f)));
    area.removeFromBottom (10);

    // --- Centre: read-outs | helix ------------------------------------------------------
    readouts.setBounds (area.removeFromLeft (juce::jlimit (164, 210, getWidth() / 5)));
    area.removeFromLeft (10);
    helixView.setBounds (area);
    warningLabel.setBounds (area.reduced (8).removeFromTop (24).withSizeKeepingCentre (juce::jmin (330, area.getWidth() - 16), 24));

    // --- Control panel ---------------------------------------------------------------------
    auto panel = panelBounds.reduced (10, 8);
    auto tabRow = panel.removeFromTop (26);
    basicTabButton.setBounds (tabRow.removeFromLeft (72));
    tabRow.removeFromLeft (4);
    detailTabButton.setBounds (tabRow.removeFromLeft (72));
    transportStatusLabel.setBounds (tabRow.withTrimmedLeft (12));
    panel.removeFromTop (6);

    if (currentPage == 0)
        layOutKnobs (panel, { &rateKnob, &radiusKnob, &depthKnob, &mixKnob });
    else
        layOutDetailPage (panel);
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

void DNAOrbitAudioProcessorEditor::layOutDetailPage (juce::Rectangle<int> area)
{
    constexpr int gutter = 20;
    const int usable = area.getWidth() - 2 * gutter;
    auto motion = area.removeFromLeft (usable * 40 / 100);
    groupDividers[0] = area.getX() + gutter / 2;
    area.removeFromLeft (gutter);
    auto space = area.removeFromLeft (usable * 32 / 100);
    groupDividers[1] = area.getX() + gutter / 2;
    area.removeFromLeft (gutter);
    auto mix = area;

    motionHeading.setBounds (motion.removeFromTop (16));
    spaceHeading.setBounds (space.removeFromTop (16));
    mixHeading.setBounds (mix.removeFromTop (16));

    constexpr int rowHeight = 25;

    const auto layOutChoice = [] (Choice& choice, juce::Rectangle<int> row)
    {
        choice.label.setBounds (row.removeFromLeft (32));
        choice.box.setBounds (row);
    };

    // --- Motion: a column of switches, then two knobs -------------------------------------
    {
        auto column = motion.removeFromLeft (juce::jlimit (136, 200, motion.getWidth() / 2)).withTrimmedTop (4);
        motion.removeFromLeft (6);
        const int gap = juce::jlimit (3, 12, (column.getHeight() - 4 * rowHeight) / 4);

        syncButton.setBounds (column.removeFromTop (rowHeight));
        for (auto* choice : { &division, &phaseMode, &direction })
        {
            column.removeFromTop (gap);
            layOutChoice (*choice, column.removeFromTop (rowHeight));
        }
        layOutKnobs (motion, { &symmetryKnob, &startPhaseKnob });
    }

    // --- Space: three knobs over the character menu ------------------------------------------
    layOutChoice (character, space.removeFromBottom (rowHeight));
    space.removeFromBottom (4);
    layOutKnobs (space, { &stereoPreserveKnob, &twistKnob, &bassAnchorKnob });

    // --- Mix: two knobs over the two switches ---------------------------------------------------
    auto switches = mix.removeFromBottom (rowHeight);
    mix.removeFromBottom (4);
    autoGainButton.setBounds (switches.removeFromLeft (switches.getWidth() * 46 / 100));
    nullCoreButton.setBounds (switches);
    layOutKnobs (mix, { &coreKnob, &outputKnob });
}
