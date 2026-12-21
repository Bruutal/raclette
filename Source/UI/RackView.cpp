#include "RackView.h"
#include "../App/AppInfo.h"
#include "../App/CrashReport.h"
#include "Commands.h"
#include "ParametersView.h"
#include "SnapshotsPanel.h"
#include "../Engine/Modules.h"
#include "MacroEditor.h"
#include "RecorderEditor.h"
#include "SampleLauncherEditor.h"
#include "NodeColours.h"
#include "../Engine/SampleLauncher.h"
#include "Strings.h"
#include "Theme.h"
#include "Icons.h"
#include "WindowLayering.h"
#include "Dialogs.h"
#include <optional>

using namespace rc;

namespace
{
    const juce::Colour missingColour (0xffc0392b);   // = ui::nodeColours::missing
    const juce::Colour audioCable    (0xff4dd0e1);
    const juce::Colour midiCable     (0xffffb74d);

    constexpr float nodeWidth   = 190.0f;
    constexpr float headerHeight = 26.0f;
    constexpr float pinSpacing  = 18.0f;
    constexpr float pinRadius   = 5.0f;

    // Menu « ajouter » : identifiants des entrées blueprints (modules : 1…, plugins : bien plus grands)
    constexpr int noBlueprintId = 899, saveBlueprintId = 900, firstBlueprintId = 1000;
}

//==============================================================================
// Fenêtre d'édition d'un plugin
//==============================================================================
class RackView::PluginWindow : public juce::DocumentWindow
{
public:
    PluginWindow (RackView& o, const juce::String& id, const juce::String& title, juce::AudioProcessor& p)
        : DocumentWindow (title, ui::theme::palette().window, DocumentWindow::closeButton),
          owner (o), nodeId (id), processor (p)
    {
        setUsingNativeTitleBar (true);
        setLookAndFeel (&pluginLook.get());   // style « plugin » (potards, faders) pour nos modules

        // Protocole JUCE : createEditorIfNeeded à l'ouverture, editorBeingDeleted à la fermeture
        // (voir le destructeur).
        juce::AudioProcessorEditor* editor = processor.hasEditor() ? processor.createEditorIfNeeded() : nullptr;

        if (editor == nullptr)   // pas d'interface : éditeur générique (curseurs)
            editor = new juce::GenericAudioProcessorEditor (processor);

        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        centreWithSize (getWidth(), getHeight());
        ui::commands::attachTo (*this);   // raccourcis de jeu (si le plugin laisse passer les touches)
        setVisible (true);
        ui::layering::attachNodeWindow (*this, o);   // au-dessus de la fenêtre principale, ordre figé
        ui::layering::raise (*this);
    }

    ~PluginWindow() override
    {
        ui::layering::detachNodeWindow (*this);
        ui::commands::detachFrom (*this);

        // Prévenir le processeur avant de détruire son éditeur : sans cela, JUCE garde une
        // référence vers l'éditeur détruit et la réouverture suivante tombe sur l'éditeur générique.
        if (auto* editor = dynamic_cast<juce::AudioProcessorEditor*> (getContentComponent()))
            processor.editorBeingDeleted (editor);

        clearContentComponent();
        setLookAndFeel (nullptr);
    }

    void closeButtonPressed() override   { owner.closeEditor (nodeId); }

    juce::SharedResourcePointer<ui::theme::PluginLookAndFeel> pluginLook;   // avant le contenu, détruit après
    RackView& owner;
    const juce::String nodeId;
    juce::AudioProcessor& processor;
};

namespace   // classes internes à ce fichier
{
//==============================================================================
// Activité d'un plugin par chanson
//==============================================================================
class ActivityView : public juce::Component
{
public:
    ActivityView (ShowEngine& e, juce::String id) : engine (e), nodeId (std::move (id))
    {
        auto node = show().getRackNodeById (nodeId);
        auto activeIds = node.getActiveSongIds();

        title.setText (ui::text ("Activité : ") + node.getName(), juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (16.0f).withStyle ("Bold")));

        alwaysToggle.setButtonText (ui::text ("Toujours actif"));
        alwaysToggle.setToggleState (node.isAlwaysActive(), juce::dontSendNotification);
        alwaysToggle.onClick = [this] { apply(); };

        hint.setText (ui::text ("Sinon, actif uniquement dans les chansons cochées. "
                                "Ailleurs, il est éteint : il ne consomme plus de CPU."),
                      juce::dontSendNotification);
        hint.setJustificationType (juce::Justification::topLeft);
        hint.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.7f));

        for (int i = 0; i < show().getNumSongs(); ++i)
        {
            auto song = show().getSong (i);
            auto* toggle = toggles.add (new juce::ToggleButton (song.getName()));
            toggle->getProperties().set ("songId", song.getId());
            toggle->setToggleState (activeIds.contains (song.getId()), juce::dontSendNotification);
            toggle->onClick = [this] { apply(); };
            content.addAndMakeVisible (toggle);
        }

        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (true, false);

        addAndMakeVisible (title);
        addAndMakeVisible (alwaysToggle);
        addAndMakeVisible (hint);
        addAndMakeVisible (viewport);

        refreshEnabled();
        setSize (380, juce::jmin (520, 130 + toggles.size() * 26));
    }

    ~ActivityView() override
    {
        viewport.setViewedComponent (nullptr, false);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        title.setBounds (r.removeFromTop (24));
        r.removeFromTop (4);
        alwaysToggle.setBounds (r.removeFromTop (24));
        hint.setBounds (r.removeFromTop (40));
        viewport.setBounds (r);

        content.setSize (r.getWidth() - viewport.getScrollBarThickness(), toggles.size() * 26);
        for (int i = 0; i < toggles.size(); ++i)
            toggles[i]->setBounds (16, i * 26, content.getWidth() - 16, 24);
    }

private:
    rc::Show& show()   { return engine.getShow(); }

    void apply()
    {
        auto node = show().getRackNodeById (nodeId);
        if (! node.isValid())
            return;

        juce::StringArray songIds;
        for (auto* toggle : toggles)
            if (toggle->getToggleState())
                songIds.add (toggle->getProperties()["songId"].toString());

        show().getUndoManager().beginNewTransaction();
        node.setActivity (alwaysToggle.getToggleState(), songIds);
        refreshEnabled();
    }

    void refreshEnabled()
    {
        for (auto* toggle : toggles)
            toggle->setEnabled (! alwaysToggle.getToggleState());
    }

    ShowEngine& engine;
    const juce::String nodeId;
    juce::Label title, hint;
    juce::ToggleButton alwaysToggle;
    juce::Component content;
    juce::Viewport viewport;
    juce::OwnedArray<juce::ToggleButton> toggles;
};

//==============================================================================
// Configuration d'un module (entrées, sorties, mono / stéréo)
//==============================================================================
class ModuleConfigView : public juce::Component
{
public:
    ModuleConfigView (ShowEngine& e, juce::String id) : engine (e), nodeId (std::move (id))
    {
        auto node = engine.getShow().getRackNodeById (nodeId);
        auto type = node.getModuleType();

        title.setText (ui::text ("Configurer : ") + node.getName(), juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (16.0f).withStyle ("Bold")));

        for (auto* slider : { &inputs, &outputs, &midiInputs })
        {
            slider->setSliderStyle (juce::Slider::IncDecButtons);
            slider->setRange (1, 32, 1);
        }

        auto isRecorder = type == rc::modules::recorder;
        if (isRecorder)
            inputs.setRange (0, 32, 1);   // un enregistreur peut n'enregistrer que du MIDI
        midiInputs.setRange (0, rc::modules::RecorderModule::maxMidiInputs, 1);

        inputs.setValue (node.getModuleInputs(), juce::dontSendNotification);
        outputs.setValue (node.getModuleOutputs(), juce::dontSendNotification);
        midiInputs.setValue (node.getModuleMidiInputs(), juce::dontSendNotification);
        midiInputs.setEnabled (isRecorder);
        midiInputsLabel.setText (ui::text ("Entrées MIDI"), juce::dontSendNotification);
        stereo.setButtonText (ui::text ("Stéréo (2 broches par entrée / sortie)"));
        stereo.setToggleState (node.isModuleStereo(), juce::dontSendNotification);

        inputsLabel.setText (ui::text ("Entrées"), juce::dontSendNotification);
        outputsLabel.setText (ui::text ("Sorties"), juce::dontSendNotification);

        // Seuls les réglages qui ont un sens pour ce module sont affichés : nombre d'entrées (mixer,
        // enregistreur), de sorties (mixer, router, cercles de l'euclidien), stéréo (modules audio ;
        // l'euclidien ne fait que produire du MIDI).
        inputs.setVisible (type == rc::modules::mixer || type == rc::modules::recorder);
        outputs.setVisible (type == rc::modules::mixer || type == rc::modules::router || type == rc::modules::euclidean);
        stereo.setVisible (type != rc::modules::euclidean);

        if (type == rc::modules::euclidean)
            outputsLabel.setText (ui::text ("Cercles"), juce::dontSendNotification);

        apply.setButtonText (ui::text ("Appliquer"));
        apply.onClick = [this]
        {
            if (auto n = engine.getShow().getRackNodeById (nodeId); n.isValid())
            {
                engine.getShow().getUndoManager().beginNewTransaction();
                n.setModuleConfig ((int) inputs.getValue(), (int) outputs.getValue(), stereo.getToggleState(),
                                   (int) midiInputs.getValue());
            }

            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                box->dismiss();
        };

        note.setText (ui::text (isRecorder ? "Chaque entrée MIDI enregistre une piste MIDI (fichier .mid) et a sa sortie MIDI, "
                                             "qui la rejoue pendant la relecture. Les câbles vers des broches qui disparaissent "
                                             "restent mémorisés."
                                           : "Les réglages sont conservés. Les câbles vers des broches "
                                             "qui disparaissent restent mémorisés et reviennent si elles réapparaissent."),
                      juce::dontSendNotification);
        note.setJustificationType (juce::Justification::topLeft);
        note.setFont (juce::Font (juce::FontOptions (12.0f)));
        note.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.6f));

        title.setVisible (true);
        note.setVisible (true);
        apply.setVisible (true);
        midiInputs.setVisible (isRecorder);
        inputsLabel.setVisible (inputs.isVisible());
        outputsLabel.setVisible (outputs.isVisible());
        midiInputsLabel.setVisible (midiInputs.isVisible());

        auto height = 180;
        for (auto* c : std::initializer_list<juce::Component*> { &title, &inputsLabel, &inputs, &outputsLabel, &outputs,
                                                                  &midiInputsLabel, &midiInputs, &stereo, &note, &apply })
        {
            if (c->isVisible() && (c == &inputs || c == &outputs || c == &midiInputs))   height += 32;
            if (c->isVisible() && c == &stereo)                                           height += 30;

            addChildComponent (c);
        }

        setSize (360, height);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        title.setBounds (r.removeFromTop (24));
        r.removeFromTop (8);

        auto row = [&r] (juce::Label& label, juce::Component& control)
        {
            auto line = r.removeFromTop (26);
            r.removeFromTop (6);
            label.setBounds (line.removeFromLeft (100));
            control.setBounds (line.removeFromLeft (130));
        };

        if (inputs.isVisible())       row (inputsLabel, inputs);
        if (outputs.isVisible())      row (outputsLabel, outputs);
        if (midiInputs.isVisible())   row (midiInputsLabel, midiInputs);

        if (stereo.isVisible())
        {
            stereo.setBounds (r.removeFromTop (24));
            r.removeFromTop (6);
        }

        apply.setBounds (r.removeFromBottom (28).removeFromRight (110));
        note.setBounds (r);
    }

private:
    ShowEngine& engine;
    const juce::String nodeId;
    juce::Label title, inputsLabel, outputsLabel, midiInputsLabel, note;
    juce::Slider inputs, outputs, midiInputs;
    juce::ToggleButton stereo;
    juce::TextButton apply;
};

//==============================================================================
// Modules hardware : ports montés (Engine/HardwareModules.h)
//==============================================================================
/** Ports qu'un module hardware peut monter : canaux de l'interface (même désactivés), ou
    appareils MIDI du show et de l'ordinateur. Second tableau : actif en ce moment. */
std::pair<juce::StringArray, juce::Array<bool>> hardwarePortChoices (ShowEngine& engine, const juce::String& type)
{
    juce::StringArray names;
    juce::Array<bool> active;
    auto add = [&] (const juce::String& name, bool on)
    {
        if (auto i = names.indexOf (name); i >= 0)
            active.set (i, active[i] || on);
        else if (name.isNotEmpty())
        {
            names.add (name);
            active.add (on);
        }
    };

    if (rc::modules::isHardwareMidi (type))
    {
        auto input = type == rc::modules::hwMidiIn;
        auto& devices = engine.getAudioEngine().getDeviceManager();
        juce::StringArray present;

        if (input)
        {
            for (auto& d : juce::MidiInput::getAvailableDevices())
                if (devices.isMidiInputDeviceEnabled (d.identifier))
                    present.add (d.name);
        }
        else
        {
            present = engine.getAudioEngine().getEnabledMidiOutputs();
        }

        for (auto& name : engine.getShow().getRackNodeById (input ? rc::rack::midiIn : rc::rack::midiOut).getMidiPorts())
            add (name, present.contains (name));

        for (auto& name : present)
            add (name, true);
    }
    else if (auto* device = engine.getAudioEngine().getDeviceManager().getCurrentAudioDevice())
    {
        auto input = type == rc::modules::hwAudioIn;
        auto channelNames = input ? device->getInputChannelNames() : device->getOutputChannelNames();
        auto on = input ? device->getActiveInputChannels() : device->getActiveOutputChannels();

        for (int i = 0; i < channelNames.size(); ++i)
            add (channelNames[i], on[i]);
    }

    return { names, active };
}

class HardwarePortsView : public juce::Component
{
public:
    HardwarePortsView (ShowEngine& e, juce::String id) : engine (e), nodeId (std::move (id))
    {
        auto node = engine.getShow().getRackNodeById (nodeId);
        type = node.getModuleType();
        ports = node.getHardwarePorts();

        auto [names, active] = hardwarePortChoices (engine, type);
        choices = names;
        for (auto& port : ports)
            if (! choices.contains (port))
            {
                choices.add (port);   // port absent en ce moment : gardé
                active.add (false);
            }
        choiceActive = active;

        title.setText (ui::text ("Ports : ") + node.getName(), juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (16.0f).withStyle ("Bold")));
        addAndMakeVisible (title);

        addButton.setButtonText (ui::text ("Ajouter un port"));
        ui::icons::set (addButton, "plus");
        addButton.onClick = [this]
        {
            if (ports.size() >= maxPorts || choices.isEmpty())
                return;

            // Par défaut : le port qui suit le dernier (entrées 1, 2, 3… en quelques clics)
            auto next = ports.isEmpty() ? 0 : (choices.indexOf (ports[ports.size() - 1]) + 1) % choices.size();
            ports.add (choices[next]);
            rebuildRows();
        };
        addAndMakeVisible (addButton);

        apply.setButtonText (ui::text ("Appliquer"));
        apply.onClick = [this]
        {
            if (auto n = engine.getShow().getRackNodeById (nodeId); n.isValid() && n.getHardwarePorts() != ports)
            {
                engine.getShow().getUndoManager().beginNewTransaction();
                n.setHardwarePorts (ports);
            }

            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                box->dismiss();
        };
        addAndMakeVisible (apply);

        note.setText (ui::text ("Une broche par port, dans cet ordre ; un même port peut servir plusieurs fois. "
                                "Port désactivé ou débranché : broche muette, ses câbles restent."),
                      juce::dontSendNotification);
        note.setJustificationType (juce::Justification::topLeft);
        note.setFont (juce::Font (juce::FontOptions (12.0f)));
        note.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.6f));
        addAndMakeVisible (note);

        if (choices.isEmpty())
            empty.setText (rc::modules::isHardwareMidi (type) ? ui::text ("Aucun appareil MIDI : voir l'onglet Audio / MIDI")
                                                               : ui::text ("Aucune interface audio : voir l'onglet Audio / MIDI"),
                           juce::dontSendNotification);
        addAndMakeVisible (empty);

        rebuildRows();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        title.setBounds (r.removeFromTop (24));
        r.removeFromTop (8);

        if (choices.isEmpty())
            empty.setBounds (r.removeFromTop (24));

        for (auto* row : rows)
        {
            auto line = r.removeFromTop (26);
            r.removeFromTop (4);
            row->number.setBounds (line.removeFromLeft (28));
            row->remove.setBounds (line.removeFromRight (26));
            line.removeFromRight (4);
            row->box.setBounds (line);
        }

        r.removeFromTop (4);
        addButton.setBounds (r.removeFromTop (26).removeFromLeft (160));
        r.removeFromTop (8);

        apply.setBounds (r.removeFromBottom (28).removeFromRight (110));
        note.setBounds (r);
    }

private:
    static constexpr int maxPorts = 32;

    struct Row
    {
        juce::Label number;
        juce::ComboBox box;
        juce::TextButton remove;
    };

    void rebuildRows()
    {
        rows.clear();

        for (int k = 0; k < ports.size(); ++k)
        {
            auto* row = rows.add (new Row());
            row->number.setText (juce::String (k + 1), juce::dontSendNotification);

            for (int i = 0; i < choices.size(); ++i)
                row->box.addItem (choiceActive[i] ? choices[i] : choices[i] + ui::text (" (inactif)"), i + 1);

            row->box.setSelectedId (choices.indexOf (ports[k]) + 1, juce::dontSendNotification);
            row->box.onChange = [this, k, row] { ports.set (k, choices[row->box.getSelectedId() - 1]); };

            ui::icons::set (row->remove, "x");
            row->remove.setTooltip (ui::text ("Retirer"));
            row->remove.onClick = [this, k]
            {
                ports.remove (k);
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<HardwarePortsView> (this)]
                {
                    if (safe != nullptr)
                        safe->rebuildRows();   // pas pendant le clic : le bouton serait détruit sous lui
                });
            };

            for (auto* c : std::initializer_list<juce::Component*> { &row->number, &row->box, &row->remove })
                addAndMakeVisible (c);
        }

        addButton.setEnabled (ports.size() < maxPorts && ! choices.isEmpty());
        setSize (380, 210 + (choices.isEmpty() ? 24 : 0) + ports.size() * 30);
        resized();
    }

    ShowEngine& engine;
    const juce::String nodeId;
    juce::String type;
    juce::StringArray ports, choices;
    juce::Array<bool> choiceActive;
    juce::Label title, note, empty;
    juce::TextButton addButton, apply;
    juce::OwnedArray<Row> rows;
};

} // namespace

//==============================================================================
// Canevas : nodes, broches et câbles
//==============================================================================
class RackView::Canvas : public juce::Component,
                         public juce::FileDragAndDropTarget,
                         private juce::Timer
{
public:
    explicit Canvas (RackView& o) : owner (o), engine (o.engine)
    {
        setWantsKeyboardFocus (true);
        setAnimated (! app::performanceMode());   // animation des câbles
    }

    ~Canvas() override   { stopTimer(); }

    Show& show()   { return engine.getShow(); }

    //==========================================================================
    // Caméra : écran = monde × zoom + décalage. Le modèle garde les positions « monde ».
    static constexpr float minZoom = 0.2f, maxZoom = 2.5f;

    juce::Point<float> toWorld (juce::Point<float> screen) const    { return (screen - offset) / zoom; }
    juce::AffineTransform worldToScreen() const                     { return juce::AffineTransform::scale (zoom).translated (offset); }

    /** Centre de la vue, en coordonnées du rack (ajout d'une node au centre). */
    juce::Point<float> getViewCentre() const    { return toWorld (getLocalBounds().toFloat().getCentre()); }

    void zoomAround (juce::Point<float> screen, float factor)
    {
        auto world = toWorld (screen);
        zoom = juce::jlimit (minZoom, maxZoom, zoom * factor);
        offset = screen - world * zoom;
        repaint();
    }

    /** Cadre toutes les nodes affichées (sans grossir au-delà de 100 %). */
    void frameAll()
    {
        if (views.empty() || getWidth() <= 0 || getHeight() <= 0)
            return;

        auto area = views.front().bounds;
        for (auto& v : views)
            area = area.getUnion (v.bounds);

        area = area.expanded (60.0f);
        auto screen = getLocalBounds().toFloat();
        zoom = juce::jlimit (minZoom, 1.0f, juce::jmin (screen.getWidth() / area.getWidth(), screen.getHeight() / area.getHeight()));
        offset = screen.getCentre() - area.getCentre() * zoom;
        repaint();
    }

    void requestFraming()   { needsFraming = true; }

    //==========================================================================
    // Sélection (plusieurs nodes)
    const juce::StringArray& getSelection() const    { return selection; }

    void setSelection (const juce::StringArray& ids)
    {
        selection = ids;
        selectedCable = {};
        repaint();
    }

    /** Nodes sélectionnées qu'on peut copier ou supprimer (plugins et modules). */
    juce::StringArray getRemovableSelection()
    {
        juce::StringArray result;
        for (auto& id : selection)
            if (show().getRackNodeById (id).isRemovable())
                result.add (id);

        return result;
    }

    //==========================================================================
    struct Pin
    {
        juce::String nodeId;
        int channel = 0;            // rack::midiChannel pour une broche MIDI
        bool isInput = false;
        juce::Point<float> position;
        juce::String key, label;    // clé de renommage (vide : non renommable), nom affiché

        bool isMidi() const   { return channel <= rack::midiChannel; }
    };

    struct NodeView
    {
        RackNode node;
        ShowEngine::PinInfo pins;
        juce::Rectangle<float> bounds;
        juce::String title;
        juce::Colour colour;
    };

    struct Cable
    {
        RackConnection connection;
        Pin from, to;
        juce::Path path;
        juce::Rectangle<float> area;   // emprise du trait, halo compris (redessins partiels)
    };

    /** Reconstruit la vue d'après le modèle et le moteur. */
    void rebuild()
    {
        views.clear();

        for (int i = 0; i < show().getNumRackNodes(); ++i)
        {
            NodeView v;
            v.node = show().getRackNode (i);

            // Pistes d'autres chansons, plugins éteints ici : masqués (leurs câbles aussi,
            // puisqu'un câble n'est dessiné qu'entre deux broches affichées).
            if (! owner.isNodeShown (v.node))
                continue;

            v.pins = engine.getPinInfo (v.node);

            auto rows = juce::jmax (1, v.pins.numInputs + (v.pins.midiIn ? 1 + v.pins.extraMidiInputs.size() : 0),
                                       v.pins.numOutputs + (v.pins.midiOut ? 1 + v.pins.extraMidiOutputs.size() : 0));
            auto position = v.node.getPosition();
            v.bounds = { position.x, position.y, nodeWidth, headerHeight + (float) rows * pinSpacing + 10.0f };

            if (isSamplePad (v.node))   // une touche de pad sous les broches
                v.bounds = { position.x, position.y, padNodeWidth,
                             headerHeight + (float) rows * pinSpacing + 4.0f + padSize + padMargin };
            v.title = titleOf (v.node);
            v.colour = colourOf (v);
            views.push_back (v);
        }

        // La sélection ne garde que des nodes affichées
        for (int i = selection.size(); --i >= 0;)
            if (findView (selection[i]) == nullptr)
                selection.remove (i);

        // Câbles entre deux broches affichées
        cables.clear();
        cableLevels.clear();

        for (int i = 0; i < show().getNumConnections(); ++i)
        {
            auto c = show().getConnection (i);
            auto from = findPin (c.getSourceNode(), c.getSourceChannel(), false);
            auto to   = findPin (c.getDestNode(), c.getDestChannel(), true);

            if (from.has_value() && to.has_value())   // canal désactivé dans l'onglet Audio / MIDI : réapparaîtra
            {
                auto path = cablePath (from->position, to->position);
                auto area = path.getBounds().expanded (8.0f);
                cables.push_back ({ c, *from, *to, std::move (path), area });
            }
        }

        if (selectedCable.isValid() && ! selectedCable.getParent().isValid())
            selectedCable = {};

        if (needsFraming && ! views.empty() && getWidth() > 0)
        {
            needsFraming = false;
            frameAll();
        }

        repaint();
    }

    //==========================================================================
    void paint (juce::Graphics& g) override
    {
        auto bg = findColour (juce::ResizableWindow::backgroundColourId).darker (0.25f);
        g.fillAll (bg);

        {
            // Zone à redessiner, en coordonnées du rack : l'animation des câbles ne redessine que
            // les câbles actifs, on ne dessine donc que ce qui la touche.
            auto dirty = g.getClipBounds().toFloat().transformedBy (worldToScreen().inverted());

            juce::Graphics::ScopedSaveState save (g);
            g.addTransform (worldToScreen());

            paintGrid (g, bg, dirty);
            paintCables (g, dirty);

            for (auto& v : views)
                if (v.bounds.expanded (24.0f).intersects (dirty))   // ombre et cadre de sélection compris
                    paintNode (g, v);

            // Câble en cours de création
            if (dragFrom.has_value())
            {
                auto colour = dragFrom->isMidi() ? midiCable : audioCable;
                auto from = dragFrom->position;
                auto to = dragPosition;

                if (dragFrom->isInput)
                    std::swap (from, to);

                g.setColour (colour.withAlpha (0.8f));
                g.strokePath (cablePath (from, to), juce::PathStrokeType (2.5f));
            }

            // Rectangle de sélection
            if (lassoActive)
            {
                g.setColour (juce::Colours::white.withAlpha (0.08f));
                g.fillRect (lasso);
                g.setColour (juce::Colours::white.withAlpha (0.6f));
                g.drawRect (lasso, 1.0f / zoom);
            }
        }

        // Zoom, en bas à gauche (repère écran)
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawText (juce::String (juce::roundToInt (zoom * 100.0f)) + " %", getLocalBounds().removeFromBottom (22).removeFromLeft (80).reduced (8, 0),
                    juce::Justification::centredLeft, false);
    }

    //==========================================================================
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        auto delta = wheel.deltaY != 0.0f ? wheel.deltaY : wheel.deltaX;
        if (delta != 0.0f)
            zoomAround (e.position, std::exp (delta * 0.6f));
    }

    void mouseMagnify (const juce::MouseEvent& e, float scaleFactor) override
    {
        zoomAround (e.position, scaleFactor);   // pincement sur un trackpad
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();

        // Clic molette : déplacer la caméra
        if (e.mods.isMiddleButtonDown())
        {
            panning = true;
            panStart = offset;
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            return;
        }

        auto p = toWorld (e.position);
        auto adding = e.mods.isShiftDown() || e.mods.isCommandDown();

        if (e.mods.isPopupMenu())
        {
            if (auto pin = pinAt (p); pin.has_value() && pin->key.isNotEmpty())
            {
                showPinMenu (*pin);
            }
            else if (auto* v = nodeAt (p))
            {
                if (! selection.contains (v->node.getId()))
                    setSelection (juce::StringArray (v->node.getId()));

                showNodeMenu (v->node);
            }
            else if (auto c = cableAt (p); c.isValid())
            {
                showCableMenu (c);
            }
            else
            {
                owner.showAddPluginMenu (p, true);
            }
            return;
        }

        selectedCable = {};
        clickedNodeId = {};

        if (auto pin = pinAt (p))
        {
            dragFrom = pin;
            dragPosition = p;
            return;
        }

        if (auto* v = nodeAt (p))
        {
            auto id = v->node.getId();
            clickedNodeId = id;

            if (adding && selection.contains (id))
                selection.removeString (id);
            else if (adding)
                selection.add (id);
            else if (! selection.contains (id))
                selection = juce::StringArray (id);

            if (selection.contains (id))
                startMove (p);
        }
        else if (auto c = cableAt (p); c.isValid())
        {
            if (! adding)
                selection.clear();

            selectedCable = c.state;
        }
        else
        {
            // Fond : rectangle de sélection
            if (! adding)
                selection.clear();

            lassoActive = true;
            lassoStart = p;
            lasso = {};
            lassoBase = selection;
        }

        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (panning)
        {
            offset = panStart + (e.position - e.mouseDownPosition);
            repaint();
            return;
        }

        auto p = toWorld (e.position);

        if (dragFrom.has_value())
        {
            dragPosition = p;
            repaint();
            return;
        }

        if (moving)
        {
            // Déplacement de groupe : un même pas (grille de 8) pour toutes, la disposition est gardée.
            auto delta = p - moveStart;
            juce::Point<float> snapped (std::round (delta.x / 8.0f) * 8.0f, std::round (delta.y / 8.0f) * 8.0f);

            if (snapped == lastMoveDelta)
                return;

            lastMoveDelta = snapped;
            moved = true;

            for (auto& [id, origin] : moveOrigins)
                if (auto node = show().getRackNodeById (id); node.isValid())
                    node.setPosition (origin + snapped);

            rebuild();
            return;
        }

        if (lassoActive)
        {
            lasso = juce::Rectangle<float> (lassoStart, p);
            selection = lassoBase;

            for (auto& v : views)
                if (v.bounds.intersects (lasso))
                    selection.addIfNotAlreadyThere (v.node.getId());

            repaint();
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (panning)
        {
            panning = false;
            setMouseCursor (juce::MouseCursor::NormalCursor);
            return;
        }

        // Simple clic (sans glisser) sur une node d'une sélection multiple : elle seule reste choisie.
        if (moving && ! moved && clickedNodeId.isNotEmpty() && selection.size() > 1
             && ! e.mods.isShiftDown() && ! e.mods.isCommandDown())
            selection = juce::StringArray (clickedNodeId);

        moving = false;
        moveOrigins.clear();

        if (lassoActive)
        {
            lassoActive = false;
            repaint();
        }

        if (! dragFrom.has_value())
        {
            repaint();
            return;
        }

        auto from = *dragFrom;
        dragFrom.reset();

        if (auto to = pinAt (toWorld (e.position)); to.has_value() && to->isInput != from.isInput && to->isMidi() == from.isMidi())
        {
            auto& source = from.isInput ? *to : from;
            auto& dest   = from.isInput ? from : *to;

            show().getUndoManager().beginNewTransaction();
            show().addConnection (source.nodeId, source.channel, dest.nodeId, dest.channel);
        }

        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.mods.isMiddleButtonDown())
            return;

        if (auto* v = nodeAt (toWorld (e.position)); v != nullptr && (v->node.isPlugin() || v->node.isModule())
                                                        && ! v->node.isForcedStop())
            owner.openEditor (v->node.getId());
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        {
            if (selectedCable.isValid())
            {
                show().getUndoManager().beginNewTransaction();
                show().removeConnection (RackConnection (selectedCable));
                selectedCable = {};
                return true;
            }

            return deleteNodes (getRemovableSelection());
        }

        if (key == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0))
        {
            juce::StringArray all;
            for (auto& v : views)
                all.add (v.node.getId());

            setSelection (all);
            return true;
        }

        if (key == juce::KeyPress ('d', juce::ModifierKeys::commandModifier, 0))
            return duplicateSelection();

        if (key == juce::KeyPress::escapeKey && (selection.size() > 0 || selectedCable.isValid()))
        {
            setSelection ({});
            return true;
        }

        return false;   // Espace & co remontent à la fenêtre
    }

    //==========================================================================
    // Samples glissés depuis l'explorateur : sur une touche de Sample launcher, ils s'y
    // ajoutent ; sur le fond, un nouveau Sample launcher est créé avec eux.
    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        for (auto& f : files)
            if (engine.isAudioFile (juce::File (f)))
                return true;

        return false;
    }

    void fileDragMove (const juce::StringArray&, int x, int y) override
    {
        auto* v = nodeAt (toWorld ({ (float) x, (float) y }));
        auto id = v != nullptr && isSamplePad (v->node) ? v->node.getId() : juce::String();

        if (id != dropTargetId)
        {
            dropTargetId = id;
            repaint();
        }
    }

    void fileDragExit (const juce::StringArray&) override
    {
        dropTargetId = {};
        repaint();
    }

    void filesDropped (const juce::StringArray& files, int x, int y) override
    {
        dropTargetId = {};
        repaint();

        auto p = toWorld ({ (float) x, (float) y });
        auto* v = nodeAt (p);

        if (v != nullptr && ! isSamplePad (v->node))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, app::name(),
                                                    ui::text ("Déposez les samples sur la touche d'un Sample launcher, "
                                                              "ou sur le fond du rack pour en créer un."));
            return;
        }

        juce::Array<juce::File> imported;
        juce::StringArray failed;

        for (auto& path : files)
        {
            juce::File file (path);
            if (! engine.isAudioFile (file))
                continue;

            if (auto copy = engine.importSample (file); copy != juce::File())
                imported.add (copy);
            else
                failed.add (file.getFileName());
        }

        if (! failed.isEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, app::name(),
                                                    ui::text ("Copie impossible dans le dossier des samples (")
                                                      + engine.getSamplesFolder().getFullPathName() + ") :\n"
                                                      + failed.joinIntoString ("\n"));

        if (imported.isEmpty())
            return;

        show().getUndoManager().beginNewTransaction();

        auto target = v != nullptr ? v->node
                                   : show().addModuleNode (rc::modules::sampleLauncher,
                                                           rc::modules::displayName (rc::modules::sampleLauncher),
                                                           p - juce::Point<float> (padNodeWidth / 2.0f, 40.0f));

        for (auto& file : imported)
            target.addSample (file, 1, 127);

        setSelection (juce::StringArray (target.getId()));
    }

    //==========================================================================
    /** Supprime des nodes en une seule étape d'annulation. */
    bool deleteNodes (const juce::StringArray& ids)
    {
        juce::Array<RackNode> nodes;
        for (auto& id : ids)
            if (auto node = show().getRackNodeById (id); node.isRemovable())
                nodes.add (node);

        if (nodes.isEmpty())
            return false;

        for (auto& node : nodes)
        {
            owner.closeEditor (node.getId());
            engine.capturePluginState (node.getId());   // l'annulation restaurera les plugins avec leurs réglages
        }

        show().getUndoManager().beginNewTransaction();

        for (auto& node : nodes)
            show().removeRackNode (node);

        selection.clear();
        return true;
    }

    /** Copie des nodes sélectionnées (réglages compris), un peu décalée. */
    bool duplicateSelection()
    {
        auto ids = getRemovableSelection();
        if (ids.isEmpty())
            return false;

        for (auto& id : ids)
            engine.capturePluginState (id);

        auto copy = show().copyRackNodes (ids);
        auto topLeft = selectionBounds (ids).getTopLeft() + juce::Point<float> (32.0f, 32.0f);

        show().getUndoManager().beginNewTransaction();
        setSelection (show().pasteRackNodes (copy, topLeft));
        return true;
    }

    void saveSelectionAsBlueprint()
    {
        auto ids = getRemovableSelection();
        if (ids.isEmpty())
            return;

        auto initial = ids.size() == 1 ? show().getRackNodeById (ids[0]).getName() : juce::String ("Blueprint");

        ui::askForText (nameDialog, ui::text ("Enregistrer comme blueprint"), initial, [this, ids] (const juce::String& name)
        {
            for (auto& id : ids)
                engine.capturePluginState (id);   // réglages actuels des plugins et modules

            if (! owner.blueprints->save (name, show().copyRackNodes (ids)))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, app::name(),
                                                        ui::text ("Impossible d'enregistrer le blueprint dans\n")
                                                          + BlueprintLibrary::getFolder().getFullPathName());
        });
    }

private:
    //==========================================================================
    juce::String titleOf (const RackNode& node)
    {
        if (node.getType() == rack::track)
        {
            auto track = show().getTrackById (node.getTrackId());
            return ui::text (track.isMidi() ? "Piste MIDI · " : "Piste · ") + (track.isValid() ? track.getName() : juce::String ("?"));
        }

        return node.getName();
    }

    static juce::Colour colourOf (const NodeView& v)
    {
        // Introuvable : toujours en rouge vif ; sinon la couleur choisie, ou celle du type
        // (modules MIDI : rouges par défaut).
        return v.pins.missing ? missingColour : ui::nodeColours::of (v.node);
    }

    static bool isSamplePad (const RackNode& node)
    {
        return node.isModule() && node.getModuleType() == rc::modules::sampleLauncher;
    }

    // Dimensions de la touche d'un Sample launcher, dessinée sous les broches
    static constexpr float padNodeWidth = 170.0f, padSize = 136.0f, padMargin = 17.0f;

    juce::Rectangle<float> padArea (const NodeView& v) const
    {
        return { v.bounds.getX() + padMargin, v.bounds.getBottom() - padSize - padMargin + 4.0f, padSize, padSize };
    }

    /** Texte de la touche : celui choisi, sinon la note (« C1 · 36 »). */
    juce::String padText (const RackNode& node)
    {
        if (auto label = node.getPadLabel(); label.isNotEmpty())
            return label;

        if (auto* launcher = dynamic_cast<rc::modules::SampleLauncherModule*> (engine.getProcessor (node.getId())))
            return rc::midi::noteName (launcher->getNote()) + juce::String::fromUTF8 (" · ") + juce::String (launcher->getNote());

        return juce::String::fromUTF8 ("—");
    }

    const NodeView* findView (const juce::String& nodeId) const
    {
        for (auto& v : views)
            if (v.node.getId() == nodeId)
                return &v;

        return nullptr;
    }

    juce::Rectangle<float> selectionBounds (const juce::StringArray& ids) const
    {
        juce::Rectangle<float> area;
        auto first = true;

        for (auto& id : ids)
            if (auto* v = findView (id))
            {
                area = first ? v->bounds : area.getUnion (v->bounds);
                first = false;
            }

        return area;
    }

    void startMove (juce::Point<float> p)
    {
        moving = true;
        moved = false;
        moveStart = p;
        lastMoveDelta = {};
        moveOrigins.clear();

        for (auto& id : selection)
            if (auto node = show().getRackNodeById (id); node.isValid())
                moveOrigins[id] = node.getPosition();

        show().getUndoManager().beginNewTransaction();   // tout le déplacement = une étape
    }

    juce::Point<float> pinPosition (const NodeView& v, bool isInput, int index) const
    {
        return { isInput ? v.bounds.getX() : v.bounds.getRight(),
                 v.bounds.getY() + headerHeight + pinSpacing * ((float) index + 0.5f) + 4.0f };
    }

    /** Toutes les broches d'une node : audio d'abord, puis MIDI. */
    std::vector<Pin> pinsOf (const NodeView& v) const
    {
        std::vector<Pin> result;
        auto id = v.node.getId();

        for (int i = 0; i < v.pins.numInputs; ++i)
            result.push_back ({ id, i, true, pinPosition (v, true, i), v.pins.inputKeys[i], v.pins.inputNames[i] });

        if (v.pins.midiIn)
        {
            result.push_back ({ id, rack::midiChannel, true, pinPosition (v, true, v.pins.numInputs), {}, v.pins.midiInName });

            for (int k = 0; k < v.pins.extraMidiInputs.size(); ++k)
                result.push_back ({ id, k < (int) v.pins.extraMidiInputChannels.size() ? v.pins.extraMidiInputChannels[(size_t) k] : rack::extraMidiChannel (k), true, pinPosition (v, true, v.pins.numInputs + 1 + k), {},
                                    v.pins.extraMidiInputs[k] });
        }

        for (int i = 0; i < v.pins.numOutputs; ++i)
            result.push_back ({ id, i, false, pinPosition (v, false, i), v.pins.outputKeys[i], v.pins.outputNames[i] });

        if (v.pins.midiOut)
        {
            auto extras = v.pins.extraMidiOutputs.size();
            result.push_back ({ id, rack::midiChannel, false, pinPosition (v, false, v.pins.numOutputs), {}, v.pins.midiOutName });

            for (int k = 0; k < extras; ++k)
                result.push_back ({ id, k < (int) v.pins.extraMidiOutputChannels.size() ? v.pins.extraMidiOutputChannels[(size_t) k] : rack::extraMidiChannel (k), false, pinPosition (v, false, v.pins.numOutputs + 1 + k), {},
                                    v.pins.extraMidiOutputs[k] });
        }

        return result;
    }

    std::optional<Pin> findPin (const juce::String& nodeId, int channel, bool isInput) const
    {
        if (auto* v = findView (nodeId))
            for (auto& pin : pinsOf (*v))
                if (pin.channel == channel && pin.isInput == isInput)
                    return pin;

        return std::nullopt;
    }

    std::optional<Pin> pinAt (juce::Point<float> p) const
    {
        auto tolerance = pinRadius + 4.0f / zoom;   // même marge à l'écran, quel que soit le zoom

        for (auto& v : views)
            if (v.bounds.expanded (tolerance).contains (p))
                for (auto& pin : pinsOf (v))
                    if (pin.position.getDistanceFrom (p) <= tolerance)
                        return pin;

        return std::nullopt;
    }

    NodeView* nodeAt (juce::Point<float> p)
    {
        // Du dernier dessiné (au-dessus) au premier
        for (auto it = views.rbegin(); it != views.rend(); ++it)
            if (it->bounds.contains (p))
                return &*it;

        return nullptr;
    }

    static juce::Path cablePath (juce::Point<float> from, juce::Point<float> to)
    {
        auto dx = juce::jmax (40.0f, std::abs (to.x - from.x) * 0.5f);
        juce::Path path;
        path.startNewSubPath (from);
        path.cubicTo (from.translated (dx, 0.0f), to.translated (-dx, 0.0f), to);
        return path;
    }

    RackConnection cableAt (juce::Point<float> p)
    {
        for (auto it = cables.rbegin(); it != cables.rend(); ++it)
        {
            if (! it->path.getBounds().expanded (8.0f / zoom).contains (p))
                continue;

            juce::Path stroked;
            juce::PathStrokeType (10.0f / zoom).createStrokedPath (stroked, it->path);

            if (stroked.contains (p))
                return it->connection;
        }

        return {};
    }

    //==========================================================================
    // Activité des câbles : relevée sur les sorties des nodes, ~30 fois par seconde.
    struct NodeActivity
    {
        float audio[metering::OutputMeter::maxChannels] {};
        float extraMidi[metering::OutputMeter::maxExtraMidi] {};
        float midi = 0.0f;
    };

    static float levelFromPeak (float peak)
    {
        // -60 dB → 0, 0 dB → 1
        auto db = juce::Decibels::gainToDecibels (peak, -100.0f);
        return db < -60.0f ? 0.0f : juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
    }

    float cableActivity (const Cable& cable) const
    {
        auto it = activity.find (cable.from.nodeId);
        if (it == activity.end())
            return 0.0f;

        auto& a = it->second;
        auto channel = cable.from.channel;

        if (! cable.from.isMidi())
            return juce::isPositiveAndBelow (channel, (int) metering::OutputMeter::maxChannels) ? a.audio[channel] : 0.0f;

        if (channel == rack::midiChannel)
            return a.midi;

        auto extra = rack::midiChannel - channel - 1;
        return juce::isPositiveAndBelow (extra, (int) metering::OutputMeter::maxExtraMidi) ? a.extraMidi[extra] : 0.0f;
    }

    void timerCallback() override
    {
        if (! isShowing())
            return;

        constexpr float decay = 0.82f;   // ~0,2 s pour retomber de moitié

        // Ce qu'il faut relever pour chaque node source : audio, MIDI, ou les deux
        std::map<juce::String, std::pair<bool, bool>> wanted;
        for (auto& cable : cables)
        {
            auto& w = wanted[cable.from.nodeId];
            (cable.from.isMidi() ? w.second : w.first) = true;
        }

        juce::RectangleList<int> dirty;   // zones à redessiner (écran)

        for (auto& [nodeId, kinds] : wanted)
        {
            auto& a = activity[nodeId];
            auto* meter = engine.getOutputMeter (nodeId);

            if (kinds.first)
                for (int ch = 0; ch < metering::OutputMeter::maxChannels; ++ch)
                {
                    a.audio[ch] = juce::jmax (meter != nullptr ? levelFromPeak (meter->takePeak (ch)) : 0.0f, a.audio[ch] * decay);
                }

            if (kinds.second)
            {
                a.midi = (meter != nullptr && meter->takeMidi()) ? 1.0f : a.midi * decay;

                auto bits = meter != nullptr ? meter->takeExtraMidi() : 0u;

                for (int k = 0; k < metering::OutputMeter::maxExtraMidi; ++k)
                {
                    a.extraMidi[k] = (bits & (1u << (unsigned) k)) != 0 ? 1.0f : a.extraMidi[k] * decay;
                }
            }
        }

        // Touches de pad : s'allument à chaque coup, puis s'éteignent doucement
        for (auto& v : views)
        {
            if (! isSamplePad (v.node))
                continue;

            auto& flash = padFlash[v.node.getId()];
            auto& seen = padHits[v.node.getId()];
            auto* launcher = dynamic_cast<rc::modules::SampleLauncherModule*> (engine.getProcessor (v.node.getId()));

            auto before = flash;

            if (launcher != nullptr && launcher->getHitCount() != seen)
            {
                seen = launcher->getHitCount();
                flash = 0.35f + 0.65f * (float) launcher->getLastVelocity() / 127.0f;
            }
            else
            {
                flash = flash > 0.02f ? flash * decay : 0.0f;
            }

            if (flash > 0.0f || before > 0.0f)
                dirty.add (screenArea (v.bounds.expanded (4.0f)));
        }

        // On ne redessine que les câbles qui bougent (ou qui viennent de s'éteindre)
        if (cableLevels.size() != cables.size())
            cableLevels.assign (cables.size(), 0.0f);

        for (size_t i = 0; i < cables.size(); ++i)
        {
            auto level = cableActivity (cables[i]);

            if (level > 0.01f || cableLevels[i] > 0.01f)
                dirty.add (screenArea (cables[i].area));

            cableLevels[i] = level;
        }

        if (dirty.getNumRectangles() > 48)   // beaucoup de zones : un seul redessin coûte moins
            repaint();
        else
            for (auto& r : dirty)
                repaint (r);
    }

    juce::Rectangle<int> screenArea (juce::Rectangle<float> world) const
    {
        return world.transformedBy (worldToScreen()).getSmallestIntegerContainer().expanded (2)
                    .getIntersection (getLocalBounds());
    }

public:
    /** Animations des câbles et des pads (coupées en mode performance : plus aucun relevé). */
    void setAnimated (bool shouldAnimate)
    {
        if (shouldAnimate)
        {
            startTimerHz (30);
            return;
        }

        stopTimer();
        activity.clear();
        padFlash.clear();
        cableLevels.clear();
        repaint();
    }

private:

    //==========================================================================
    void paintGrid (juce::Graphics& g, juce::Colour bg, juce::Rectangle<float> visible)
    {
        // Points tous les 24 (en coordonnées du rack), espacés davantage quand on dézoome.
        auto step = 24.0f;
        while (step * zoom < 14.0f)
            step *= 2.0f;

        auto dot = 1.5f / zoom;

        g.setColour (bg.brighter (0.15f));

        juce::RectangleList<float> dots;
        for (auto x = std::floor (visible.getX() / step) * step; x < visible.getRight(); x += step)
            for (auto y = std::floor (visible.getY() / step) * step; y < visible.getBottom(); y += step)
                dots.addWithoutMerging ({ x, y, dot, dot });

        g.fillRectList (dots);
    }

    void paintCables (juce::Graphics& g, juce::Rectangle<float> dirty)
    {
        auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;

        for (auto& cable : cables)
        {
            if (! cable.area.intersects (dirty))
                continue;

            auto selected = cable.connection.state == selectedCable;
            auto colour = cable.connection.isMidi() ? midiCable : audioCable;
            auto level = cableActivity (cable);

            if (selected)
            {
                g.setColour (juce::Colours::white);
                g.strokePath (cable.path, juce::PathStrokeType (3.5f));
            }
            else if (level <= 0.01f)
            {
                // Au repos : un peu plus terne, pour que les câbles actifs ressortent
                g.setColour (colour.withAlpha (0.55f));
                g.strokePath (cable.path, juce::PathStrokeType (2.2f));
                continue;
            }
            else
            {
                // Halo et trait : brillance proportionnelle au niveau
                g.setColour (colour.withAlpha (0.08f + 0.30f * level));
                g.strokePath (cable.path, juce::PathStrokeType (4.0f + 6.0f * level));

                g.setColour (colour.interpolatedWith (juce::Colours::white, 0.45f * level).withAlpha (0.7f + 0.3f * level));
                g.strokePath (cable.path, juce::PathStrokeType (2.2f + 1.2f * level));
            }

            if (level <= 0.01f)
                continue;

            // Impulsions qui circulent de la sortie vers l'entrée
            constexpr float spacing = 26.0f, speed = 70.0f;
            auto phase = (float) std::fmod (now * speed, (double) spacing);
            auto radius = 1.6f + 1.4f * level;

            g.setColour (colour.interpolatedWith (juce::Colours::white, 0.6f).withAlpha (0.25f + 0.75f * level));

            // Un seul parcours du câble (getPointAlongPath repartirait du début à chaque impulsion)
            juce::Path dots;
            juce::PathFlatteningIterator it (cable.path);
            auto travelled = 0.0f, next = phase;

            while (it.next())
            {
                juce::Line<float> segment (it.x1, it.y1, it.x2, it.y2);
                auto length = segment.getLength();

                for (; next <= travelled + length; next += spacing)
                    dots.addEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f)
                                         .withCentre (segment.getPointAlongLine (next - travelled)));

                travelled += length;
            }

            g.fillPath (dots);
        }
    }

    void paintNode (juce::Graphics& g, const NodeView& v)
    {
        auto r = v.bounds;
        auto selected = selection.contains (v.node.getId());
        auto bypassed = v.node.isPlugin() && v.node.isBypassed();
        auto stopped = v.pins.forcedStop;
        auto alpha = stopped ? 0.3f : (bypassed || v.pins.inactive) ? 0.45f : 1.0f;

        // Ombre douce, corps neutre (à peine teinté), en-tête de la couleur de la node
        auto& palette = ui::theme::palette();
        juce::DropShadow (juce::Colours::black.withAlpha (0.45f * alpha), 14, { 0, 4 }).drawForRectangle (g, r.toNearestInt());

        g.setColour (palette.raised.darker (0.15f).interpolatedWith (v.colour, 0.08f).withAlpha (alpha));
        g.fillRoundedRectangle (r, 6.0f);

        juce::Path header;
        header.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), headerHeight, 6.0f, 6.0f, true, true, false, false);
        g.setColour (v.colour.withMultipliedSaturation (0.85f).withAlpha (alpha));
        g.fillPath (header);

        if (selected)
        {
            g.setColour (palette.accent.withAlpha (0.25f));
            g.drawRoundedRectangle (r.expanded (3.0f), 8.0f, 4.0f);
        }

        g.setColour (selected ? palette.accent : juce::Colours::white.withAlpha (0.08f * alpha));
        g.drawRoundedRectangle (r, 6.0f, selected ? 2.0f : 1.0f);

        // Arrêt forcé : cadre pointillé rouge, bien visible (la node ne revient qu'à la main)
        if (stopped)
        {
            juce::Path outline, dashed;
            outline.addRoundedRectangle (r.expanded (2.0f), 7.0f);
            const float dashes[] = { 6.0f, 4.0f };
            juce::PathStrokeType (2.0f).createDashedStroke (dashed, outline, dashes, 2);
            g.setColour (ui::theme::palette().stop);
            g.fillPath (dashed);
        }

        if (isSamplePad (v.node))
            paintPad (g, v, alpha);

        auto title = v.title;
        if (stopped)          title << ui::text ("   [arrêt forcé]");
        if (v.pins.inactive)  title << ui::text ("   [éteint]");
        if (bypassed)         title << "   [bypass]";
        if (v.pins.missing)   title << ui::text ("   (introuvable)");

        g.setColour (ui::theme::textOn (v.colour).withAlpha (juce::jmax (0.6f, alpha)));
        g.setFont (juce::Font (juce::FontOptions (13.5f).withStyle ("SemiBold")));
        g.drawText (title, r.withHeight (headerHeight).reduced (10.0f, 0.0f), juce::Justification::centredLeft, true);

        if (v.pins.missing && v.pins.error.isNotEmpty())
        {
            g.setColour (missingColour.brighter (0.5f));
            g.setFont (juce::Font (juce::FontOptions (11.0f)));
            g.drawFittedText (v.pins.error, r.withTrimmedTop (headerHeight + 4.0f).reduced (8.0f, 0.0f).toNearestInt(),
                              juce::Justification::topLeft, 3);
        }

        // Broches et leurs noms
        g.setFont (juce::Font (juce::FontOptions (11.5f)));

        for (auto& pin : pinsOf (v))
        {
            auto colour = pin.isMidi() ? midiCable : audioCable;
            auto box = juce::Rectangle<float> (pinRadius * 2.0f, pinRadius * 2.0f).withCentre (pin.position);

            g.setColour (colour.withAlpha (alpha));
            if (pin.isMidi())
                g.fillRect (box);
            else
                g.fillEllipse (box);

            auto label = pin.label;

            g.setColour (ui::theme::palette().text.withAlpha (0.8f * alpha));
            // Broches d'un seul côté (entrées / sorties de l'interface) : toute la largeur pour les noms
            auto oneSided = pin.isInput ? (v.pins.numOutputs == 0 && ! v.pins.midiOut)
                                        : (v.pins.numInputs == 0 && ! v.pins.midiIn);
            auto labelWidth = oneSided ? r.getWidth() - 24.0f : r.getWidth() / 2.0f - 12.0f;
            auto labelArea = juce::Rectangle<float> (labelWidth, pinSpacing).withCentre (pin.position);

            if (pin.isInput)
                g.drawText (label, labelArea.withX (pin.position.x + 10.0f), juce::Justification::centredLeft, true);
            else
                g.drawText (label, labelArea.withRightX (pin.position.x - 10.0f), juce::Justification::centredRight, true);
        }
    }

    /** La touche d'un Sample launcher, dans sa node. */
    void paintPad (juce::Graphics& g, const NodeView& v, float alpha)
    {
        auto it = padFlash.find (v.node.getId());
        auto flash = it != padFlash.end() ? it->second : 0.0f;
        auto count = v.node.getNumSamples();
        auto hint = count == 0 ? ui::text ("Déposez un sample")
                               : juce::String (count) + (count > 1 ? " samples" : " sample");

        ui::paintSamplePad (g, padArea (v), v.colour, padText (v.node), hint, flash, alpha);

        if (v.node.getId() == dropTargetId)   // samples glissés au-dessus : la touche les attend
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (padArea (v).expanded (4.0f), 10.0f, 2.5f);
        }
    }

    //==========================================================================
    void showNodeMenu (const RackNode& node)
    {
        juce::PopupMenu menu;

        // Clic droit dans une sélection de plusieurs nodes : actions sur le groupe
        if (selection.size() > 1 && selection.contains (node.getId()))
        {
            auto removable = getRemovableSelection();
            auto count = juce::String (removable.size());

            menu.addItem (ui::text ("Enregistrer comme blueprint… (") + count + " nodes)", removable.size() > 0, false,
                          [this] { saveSelectionAsBlueprint(); });
            menu.addItem (ui::text ("Dupliquer"), removable.size() > 0, false, [this] { duplicateSelection(); });

            if (removable.size() < selection.size())
                menu.addItem (ui::text ("(pistes et entrées / sorties ne sont ni copiées ni supprimées)"), false, false, [] {});

            auto all = selection;
            menu.addItem (ui::text ("Couleur…"), [this, all] { ui::nodeColours::Picker::launch (engine, all); });

            if (removable.size() > 0)
            {
                menu.addSeparator();
                menu.addItem (ui::text ("Arrêt forcé (") + count + ui::text (" nodes)…"),
                              [this, removable] { confirmForcedStop (removable, true); });
                menu.addItem (ui::text ("Réactiver après un arrêt forcé (") + count + ui::text (" nodes)…"),
                              [this, removable] { confirmForcedStop (removable, false); });
            }

            menu.addSeparator();
            menu.addItem (ui::text ("Supprimer ") + count + " nodes", removable.size() > 0, false,
                          [this, removable] { deleteNodes (removable); });

            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
            return;
        }

        auto id = node.getId();
        auto hasParameters = ! engine.getParameters (id).isEmpty();

        if (hasParameters)
            menu.addItem (ui::text ("Paramètres et MIDI learn…"), [this, id] { owner.openParameters (id); });

        if (auto* touched = engine.getLastTouchedParameter (id))
        {
            auto paramId = ShowEngine::getParameterId (*touched);
            menu.addItem (ui::text ("MIDI learn : dernier paramètre touché (") + engine.getParameterDisplayName (id, *touched) + ")", [this, id, paramId]
            {
                auto mouse = juce::Desktop::getMousePosition();
                MidiLearnView::launch (engine, id, paramId, juce::Rectangle<int> (mouse.x - 4, mouse.y - 4, 8, 8));
            });
        }

        if (hasParameters)
            menu.addSeparator();

        auto stopped = node.isForcedStop();

        // Arrêt forcé : action manuelle seulement, avec confirmation (jamais par erreur)
        auto addForcedStopItem = [this, &menu, id, stopped]
        {
            menu.addSeparator();

            if (stopped)
                menu.addItem (ui::text ("Réactiver (fin de l'arrêt forcé)…"), [this, id] { confirmForcedStop (juce::StringArray (id), false); });
            else
                menu.addItem (ui::text ("Arrêt forcé (décharger de la mémoire)…"), [this, id] { confirmForcedStop (juce::StringArray (id), true); });
        };

        if (node.isPlugin())
        {
            menu.addItem (ui::text ("Ouvrir l'éditeur"), ! stopped && engine.getPluginInstance (id) != nullptr,
                          false, [this, id] { owner.openEditor (id); });

            auto activityLabel = node.isAlwaysActive()
                                   ? ui::text ("Activité…   (toutes les chansons)")
                                   : ui::text ("Activité…   (") + juce::String (node.getActiveSongIds().size())
                                       + (node.getActiveSongIds().size() > 1 ? ui::text (" chansons)") : ui::text (" chanson)"));

            menu.addItem (activityLabel, [this, id]
            {
                auto mouse = juce::Desktop::getMousePosition();
                juce::CallOutBox::launchAsynchronously (std::make_unique<ActivityView> (engine, id),
                                                        juce::Rectangle<int> (mouse.x - 4, mouse.y - 4, 8, 8), nullptr);
            });
            menu.addItem ("Bypass", true, node.isBypassed(), [this, id]
            {
                if (auto n = show().getRackNodeById (id); n.isValid())
                {
                    show().getUndoManager().beginNewTransaction();
                    n.setBypassed (! n.isBypassed());
                }
            });
            menu.addItem (ui::text ("Renommer…"), [this, id] { renameNode (id); });
            menu.addItem (ui::text ("Couleur…"), [this, id] { ui::nodeColours::Picker::launch (engine, juce::StringArray (id)); });
            addForcedStopItem();
            menu.addSeparator();
            menu.addItem (ui::text ("Enregistrer comme blueprint…"), [this] { saveSelectionAsBlueprint(); });
            menu.addItem (ui::text ("Dupliquer"), [this] { duplicateSelection(); });
            menu.addSeparator();
            menu.addItem (ui::text ("Supprimer"), [this, id] { deleteNodes (juce::StringArray (id)); });
        }
        else if (node.isModule() && rc::modules::isHardwareModule (node.getModuleType()))
        {
            // Module hardware : pas d'éditeur ni d'arrêt forcé, seulement ses ports
            menu.addItem (ui::text ("Ports…"), [this, id] { owner.openHardwarePorts (id); });
            menu.addItem (ui::text ("Renommer…"), [this, id] { renameNode (id); });
            menu.addItem (ui::text ("Couleur…"), [this, id] { ui::nodeColours::Picker::launch (engine, juce::StringArray (id)); });
            menu.addSeparator();
            menu.addItem (ui::text ("Enregistrer comme blueprint…"), [this] { saveSelectionAsBlueprint(); });
            menu.addItem (ui::text ("Dupliquer"), [this] { duplicateSelection(); });
            menu.addSeparator();
            menu.addItem (ui::text ("Supprimer"), [this, id] { deleteNodes (juce::StringArray (id)); });
        }
        else if (node.isModule())
        {
            menu.addItem (ui::text ("Ouvrir l'éditeur"), ! stopped, false, [this, id] { owner.openEditor (id); });

            auto type = node.getModuleType();
            auto configurable = type == rc::modules::mixer || type == rc::modules::router || type == rc::modules::level
                                 || type == rc::modules::recorder || type == rc::modules::euclidean;

            if (configurable)
                menu.addItem (ui::text ("Configurer…"), [this, id]
                {
                    auto mouse = juce::Desktop::getMousePosition();
                    juce::CallOutBox::launchAsynchronously (std::make_unique<ModuleConfigView> (engine, id),
                                                            juce::Rectangle<int> (mouse.x - 4, mouse.y - 4, 8, 8), nullptr);
                });

            menu.addItem (ui::text ("Renommer…"), [this, id] { renameNode (id); });
            menu.addItem (ui::text ("Couleur…"), [this, id] { ui::nodeColours::Picker::launch (engine, juce::StringArray (id)); });
            addForcedStopItem();
            menu.addSeparator();
            menu.addItem (ui::text ("Enregistrer comme blueprint…"), [this] { saveSelectionAsBlueprint(); });
            menu.addItem (ui::text ("Dupliquer"), [this] { duplicateSelection(); });
            menu.addSeparator();
            menu.addItem (ui::text ("Supprimer"), [this, id] { deleteNodes (juce::StringArray (id)); });
        }
        else
        {
            if (! hasParameters)
                menu.addItem (ui::text ("Node fixe : les canaux suivent l'onglet Audio / MIDI"), false, false, [] {});

            menu.addItem (ui::text ("Couleur…"), [this, id] { ui::nodeColours::Picker::launch (engine, juce::StringArray (id)); });
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }

    /** Arrêt forcé / réactivation, après confirmation. Non annulable (pas de Ctrl+Z). */
    void confirmForcedStop (const juce::StringArray& ids, bool stop)
    {
        juce::StringArray targets;
        for (auto& id : ids)
            if (auto node = show().getRackNodeById (id); node.isRemovable() && node.isForcedStop() != stop)
                targets.add (id);

        if (targets.isEmpty())
            return;

        auto names = juce::StringArray();
        for (auto& id : targets)
            names.add (ui::text ("« ") + show().getRackNodeById (id).getName() + ui::text (" »"));

        auto message = stop
            ? ui::text ("Arrêt forcé de ") + names.joinIntoString (", ")
                + ui::text (" ?\n\nLa node est déchargée de la mémoire (zéro CPU, zéro RAM) et le signal la traverse "
                            "tel quel. Rien ne peut la réactiver (MIDI, macro, snapshot, automation) : seulement "
                            "« Réactiver » dans ce menu. Ses réglages sont conservés.")
            : ui::text ("Réactiver ") + names.joinIntoString (", ")
                + ui::text (" ?\n\nLa node est rechargée avec ses réglages (un plugin peut mettre un moment à se charger).");

        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon,
                                            stop ? ui::text ("Arrêt forcé") : ui::text ("Réactiver"), message,
                                            stop ? ui::text ("Arrêter") : ui::text ("Réactiver"), ui::text ("Annuler"), this,
                                            juce::ModalCallbackFunction::create (
                                                [safe = juce::Component::SafePointer<Canvas> (this), targets, stop] (int result)
        {
            if (result != 1 || safe == nullptr)
                return;

            for (auto& id : targets)
            {
                if (stop)
                    safe->owner.closeEditor (id);

                if (auto node = safe->show().getRackNodeById (id); node.isValid())
                    node.setForcedStop (stop);
            }
        }));
    }


    void showPinMenu (const Pin& pin)
    {
        juce::PopupMenu menu;
        auto nodeId = pin.nodeId;
        auto isInput = pin.isInput;
        auto key = pin.key;
        auto hasCustomName = show().getRackNodeById (nodeId).getPinName (isInput, key).isNotEmpty();

        menu.addItem (ui::text ("Renommer « ") + pin.label + ui::text (" »…"), [this, nodeId, isInput, key]
        {
            renamePin (nodeId, isInput, key);
        });

        menu.addItem (ui::text ("Nom par défaut"), hasCustomName, false, [this, nodeId, isInput, key]
        {
            if (auto node = show().getRackNodeById (nodeId); node.isValid())
            {
                show().getUndoManager().beginNewTransaction();
                node.setPinName (isInput, key, {});
            }
        });

        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }

    void renamePin (const juce::String& nodeId, bool isInput, const juce::String& key)
    {
        auto node = show().getRackNodeById (nodeId);
        if (! node.isValid())
            return;

        ui::askForText (nameDialog, isInput ? ui::text ("Nom de l'entrée") : ui::text ("Nom de la sortie"),
                        node.getPinName (isInput, key), [this, nodeId, isInput, key] (const juce::String& name)
        {
            if (auto n = show().getRackNodeById (nodeId); n.isValid())
            {
                show().getUndoManager().beginNewTransaction();
                n.setPinName (isInput, key, name);
            }
        });
    }

    void showCableMenu (const RackConnection& connection)
    {
        selectedCable = connection.state;
        repaint();

        juce::PopupMenu menu;
        auto state = connection.state;

        menu.addItem (ui::text ("Supprimer le câble"), [this, state]
        {
            show().getUndoManager().beginNewTransaction();
            show().removeConnection (RackConnection (state));
            selectedCable = {};
        });

        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }


    void renameNode (const juce::String& id)
    {
        auto node = show().getRackNodeById (id);
        if (! node.isValid())
            return;

        ui::askForText (nameDialog, ui::text ("Renommer"), node.getName(), [this, id] (const juce::String& name)
        {
            if (auto n = show().getRackNodeById (id); n.isValid())
            {
                show().getUndoManager().beginNewTransaction();
                n.setName (name);
            }
        });
    }

    //==========================================================================
    RackView& owner;
    ShowEngine& engine;

    std::vector<NodeView> views;
    std::vector<Cable> cables;

    // Caméra
    float zoom = 1.0f;
    juce::Point<float> offset, panStart;
    bool panning = false, needsFraming = true;

    // Sélection, déplacement, rectangle de sélection, câble en cours
    juce::StringArray selection, lassoBase;
    juce::String clickedNodeId;
    juce::ValueTree selectedCable;
    bool moving = false, moved = false, lassoActive = false;
    juce::Point<float> moveStart, lastMoveDelta, lassoStart, dragPosition;
    std::map<juce::String, juce::Point<float>> moveOrigins;
    juce::Rectangle<float> lasso;
    std::optional<Pin> dragFrom;

    // Activité des câbles (par node source)
    std::map<juce::String, NodeActivity> activity;
    std::vector<float> cableLevels;   // niveau de chaque câble à la dernière image (même ordre que cables)

    // Touches de Sample launcher qui s'allument quand elles jouent (0..1)
    std::map<juce::String, float> padFlash;
    std::map<juce::String, int> padHits;
    juce::String dropTargetId;   // touche survolée par des fichiers glissés

    std::unique_ptr<juce::AlertWindow> nameDialog;
};

//==============================================================================
// RackView
//==============================================================================
RackView::RackView (ShowEngine& e) : engine (e)
{
    canvas = std::make_unique<Canvas> (*this);

    hintLabel.setText (ui::text ("Clic droit : ajouter  ·  molette : zoom  ·  clic molette : déplacer la vue  ·  "
                                 "glisser sur le fond : sélectionner (Maj / Ctrl : ajouter)  ·  Ctrl+D : dupliquer  ·  Suppr"),
                       juce::dontSendNotification);
    hintLabel.setMinimumHorizontalScale (0.6f);
    hintLabel.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.6f));

    showAllToggle.setButtonText (ui::text ("Tout afficher"));
    showAllToggle.setTooltip (ui::text ("Affiche aussi les pistes des autres chansons et les plugins éteints dans celle-ci"));
    showAllToggle.setWantsKeyboardFocus (false);
    showAllToggle.onClick = [this] { canvas->rebuild(); };

    performanceToggle.setButtonText (ui::text ("Mode performance"));
    performanceToggle.setTooltip (ui::text ("Coupe les animations du rack (câbles, pads) pour soulager l'affichage pendant la lecture"));
    performanceToggle.setWantsKeyboardFocus (false);
    performanceToggle.setToggleState (app::performanceMode(), juce::dontSendNotification);
    performanceToggle.onClick = [this]
    {
        auto on = performanceToggle.getToggleState();

        if (auto* s = app::settings())
            s->setValue (app::keys::performanceMode, on);

        canvas->setAnimated (! on);
    };

    songLabel.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.85f));
    songLabel.setJustificationType (juce::Justification::centredRight);

    addPluginButton.setButtonText ("Plugin");
    ui::icons::set (addPluginButton, "plus");
    addPluginButton.setWantsKeyboardFocus (false);
    addPluginButton.onClick = [this]
    {
        auto centre = canvas->getViewCentre();
        showAddPluginMenu (centre - juce::Point<float> (nodeWidth / 2.0f, 40.0f), false);
    };

    frameButton.setButtonText (ui::text ("Cadrer"));
    ui::icons::set (frameButton, "scan");
    frameButton.setTooltip (ui::text ("Recadre la vue sur toutes les nodes affichées"));
    frameButton.setWantsKeyboardFocus (false);
    frameButton.onClick = [this] { canvas->frameAll(); };

    snapshotsPanel = std::make_unique<SnapshotsPanel> (engine);

    addAndMakeVisible (hintLabel);
    addAndMakeVisible (addPluginButton);
    addAndMakeVisible (frameButton);
    addAndMakeVisible (showAllToggle);
    addAndMakeVisible (performanceToggle);
    addAndMakeVisible (songLabel);
    addAndMakeVisible (*canvas);
    addAndMakeVisible (*snapshotsPanel);

    // Éditeur des macros (il a besoin du show : fourni ici)
    rc::modules::MacroModule::editorFactory = [this] (rc::modules::MacroModule& module) -> juce::AudioProcessorEditor*
    {
        return new MacroEditor (engine, module);
    };

    rc::modules::RecorderModule::editorFactory = [this] (rc::modules::RecorderModule& module) -> juce::AudioProcessorEditor*
    {
        return new RecorderEditor (engine, module);
    };

    rc::modules::SampleLauncherModule::editorFactory = [this] (rc::modules::SampleLauncherModule& module) -> juce::AudioProcessorEditor*
    {
        return new SampleLauncherEditor (engine, module);
    };

    // Le moteur prévient avant de retirer une node : on ferme la fenêtre de son plugin.
    engine.onNodeRemoved = [this] (const juce::String& nodeId)
    {
        closeEditor (nodeId);
        closeParameters (nodeId);
    };
    engine.addChangeListener (this);

    attachToShow();
    startTimerHz (2);   // suit les changements de canaux de l'interface audio
}

RackView::~RackView()
{
    rc::modules::MacroModule::editorFactory = nullptr;
    rc::modules::RecorderModule::editorFactory = nullptr;
    rc::modules::SampleLauncherModule::editorFactory = nullptr;
    engine.onNodeRemoved = nullptr;
    engine.removeChangeListener (this);
    listenedState.removeListener (this);
    closeAllEditors();
}

void RackView::paint (juce::Graphics& g)
{
    g.fillAll (findColour (juce::ResizableWindow::backgroundColourId).darker (0.3f));
}

void RackView::resized()
{
    auto r = getLocalBounds();
    snapshotsPanel->setBounds (r.removeFromRight (290));
    auto top = r.removeFromTop (40).reduced (8, 6);
    addPluginButton.setBounds (top.removeFromLeft (100));
    top.removeFromLeft (6);
    frameButton.setBounds (top.removeFromLeft (70));
    top.removeFromLeft (16);
    showAllToggle.setBounds (top.removeFromRight (120));
    top.removeFromRight (8);
    performanceToggle.setBounds (top.removeFromRight (150));
    top.removeFromRight (8);
    songLabel.setBounds (top.removeFromRight (juce::jmin (260, top.getWidth() / 3)));
    top.removeFromRight (8);
    hintLabel.setBounds (top);
    canvas->setBounds (r);
}

//==============================================================================
void RackView::attachToShow()
{
    listenedState.removeListener (this);
    listenedState = engine.getShow().getState();
    listenedState.addListener (this);
    canvas->setSelection ({});
    canvas->requestFraming();   // nouveau projet : on cadre ses nodes
    canvas->rebuild();
}

void RackView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Projet remplacé : ses plugins ont été retirés (fenêtres déjà fermées).
    if (listenedState != engine.getShow().getState())
        attachToShow();
}

void RackView::handleAsyncUpdate()
{
    // Le moteur traite d'abord ses propres mises à jour (plugin chargé, broches connues).
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<RackView> (this)]
    {
        if (safe != nullptr)
            safe->canvas->rebuild();
    });
}

void RackView::timerCallback()
{
    if (isShowing())
    {
        updateSongLabel();
        canvas->rebuild();
    }
}

void RackView::updateSongLabel()
{
    auto song = engine.getFocusedSong();
    auto id = song.isValid() ? song.getId() : juce::String();
    auto text = song.isValid() ? ui::text ("Chanson : ") + song.getName() : ui::text ("Aucune chanson");

    if (songLabel.getText() != text)
        songLabel.setText (text, juce::dontSendNotification);

    if (id != shownSongId)
    {
        shownSongId = id;
        canvas->rebuild();
    }
}

bool RackView::isNodeShown (const RackNode& node)
{
    if (node.getType() == rack::console)
        return false;   // la console a son propre onglet

    if (showAllToggle.getToggleState())
        return true;

    auto song = engine.getFocusedSong();
    auto songId = song.isValid() ? song.getId() : juce::String();

    // Piste : seulement celles de la chanson en cours
    if (node.getType() == rack::track)
        return song.isValid() && song.getTrackById (node.getTrackId()).isValid();

    // Plugin éteint dans cette chanson (activité par chanson)
    if (node.isPlugin() && ! node.isAlwaysActive())
        return song.isValid() && node.isActiveInSong (songId);

    return true;
}

//==============================================================================
void RackView::showAddPluginMenu (juce::Point<float> canvasPosition, bool atMouse)
{
    auto types = engine.getAudioEngine().getKnownPluginList().getTypes();

    juce::PopupMenu plugins;
    juce::KnownPluginList::addToMenu (plugins, types, juce::KnownPluginList::sortByManufacturer);

    juce::PopupMenu menu;

    if (types.isEmpty())
        menu.addItem (ui::text ("Aucun plugin scanné : voir l'onglet Plugins"), false, false, [] {});
    else
        menu.addSubMenu (ui::text ("Ajouter un plugin"), plugins);

    // Modules (petits identifiants : ceux des plugins sont bien plus grands), en deux
    // catégories : audio / utilitaires, et MIDI.
    auto audioTypes = rc::modules::audioModuleTypes();
    auto midiTypes = rc::modules::midiModuleTypes();
    auto hardwareTypes = rc::modules::hardwareModuleTypes();
    juce::StringArray moduleTypes (audioTypes);
    moduleTypes.addArray (midiTypes);
    moduleTypes.addArray (hardwareTypes);

    juce::PopupMenu modulesMenu, midiModulesMenu, hardwareMenu;
    for (int i = 0; i < audioTypes.size(); ++i)
        modulesMenu.addItem (i + 1, rc::modules::displayName (audioTypes[i]));

    for (int i = 0; i < midiTypes.size(); ++i)
        midiModulesMenu.addItem (audioTypes.size() + i + 1, rc::modules::displayName (midiTypes[i]));

    for (int i = 0; i < hardwareTypes.size(); ++i)
        hardwareMenu.addItem (audioTypes.size() + midiTypes.size() + i + 1, rc::modules::displayName (hardwareTypes[i]));

    menu.addSubMenu (ui::text ("Ajouter un module"), modulesMenu);
    menu.addSubMenu (ui::text ("Ajouter un module MIDI"), midiModulesMenu);
    menu.addSubMenu (ui::text ("Ajouter un module hardware"), hardwareMenu);

    // Blueprints : section dédiée (modèles enregistrés hors du projet)
    const auto& library = blueprints->getBlueprints();
    auto selectedCount = canvas->getRemovableSelection().size();

    menu.addSectionHeader ("Blueprints");

    if (library.empty())
        menu.addItem (noBlueprintId, ui::text ("Aucun blueprint : sélectionnez des nodes, clic droit › Enregistrer comme blueprint"), false);

    for (int i = 0; i < (int) library.size(); ++i)
        menu.addItem (firstBlueprintId + i, library[(size_t) i].name + "   (" + juce::String (library[(size_t) i].numNodes)
                                              + (library[(size_t) i].numNodes > 1 ? " nodes)" : " node)"));

    if (selectedCount > 0)
    {
        menu.addSeparator();
        menu.addItem (saveBlueprintId, ui::text ("Enregistrer la sélection comme blueprint… (") + juce::String (selectedCount)
                                         + (selectedCount > 1 ? " nodes)" : " node)"));
    }

    std::vector<juce::File> blueprintFiles;
    for (auto& b : library)
        blueprintFiles.push_back (b.file);

    auto options = atMouse ? juce::PopupMenu::Options().withMousePosition()
                           : juce::PopupMenu::Options().withTargetComponent (&addPluginButton);

    menu.showMenuAsync (options, [this, types, moduleTypes, canvasPosition, blueprintFiles] (int result)
    {
        if (result == saveBlueprintId)
        {
            canvas->saveSelectionAsBlueprint();
            return;
        }

        if (juce::isPositiveAndBelow (result - firstBlueprintId, (int) blueprintFiles.size()))
        {
            insertBlueprint (blueprintFiles[(size_t) (result - firstBlueprintId)], canvasPosition);
            return;
        }

        if (juce::isPositiveAndBelow (result - 1, moduleTypes.size()))
        {
            auto& show = engine.getShow();
            show.getUndoManager().beginNewTransaction();
            auto type = moduleTypes[result - 1];
            auto node = show.addModuleNode (type, rc::modules::displayName (type), canvasPosition);

            // Module hardware : un premier port (le premier actif), puis le choix des ports
            if (rc::modules::isHardwareModule (type))
            {
                auto [names, active] = hardwarePortChoices (engine, type);
                auto first = active.indexOf (true);

                if (first >= 0 || ! names.isEmpty())
                    node.setHardwarePorts (juce::StringArray (names[juce::jmax (0, first)]));

                openHardwarePorts (node.getId());
            }
            return;
        }

        auto index = juce::KnownPluginList::getIndexChosenByMenu (types, result);
        if (index < 0)
            return;

        auto& description = types.getReference (index);
        auto xml = description.createXml();
        if (xml == nullptr)
            return;

        auto& show = engine.getShow();
        show.getUndoManager().beginNewTransaction();
        show.addPluginNode (description.name, xml->toString(), canvasPosition);
    });
}

void RackView::insertBlueprint (const juce::File& file, juce::Point<float> canvasPosition)
{
    auto content = blueprints->load (file);

    if (! content.isValid())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, app::name(),
                                                ui::text ("Blueprint illisible :\n") + file.getFullPathName());
        blueprints->refresh();
        return;
    }

    auto& show = engine.getShow();
    show.getUndoManager().beginNewTransaction();
    auto created = show.pasteRackNodes (content, canvasPosition);

    canvas->setSelection (created);   // le groupe inséré reste sélectionné : prêt à être déplacé
}

void RackView::openHardwarePorts (const juce::String& nodeId)
{
    auto mouse = juce::Desktop::getMousePosition();
    juce::CallOutBox::launchAsynchronously (std::make_unique<HardwarePortsView> (engine, nodeId),
                                            juce::Rectangle<int> (mouse.x - 4, mouse.y - 4, 8, 8), nullptr);
}

void RackView::openEditor (const juce::String& nodeId)
{
    for (auto* w : windows)
    {
        if (w->nodeId == nodeId)
        {
            ui::layering::raise (*w);   // double-clic dans le rack : le seul « premier plan » permis
            return;
        }
    }

    auto node = engine.getShow().getRackNodeById (nodeId);

    if (node.isModule() && rc::modules::isHardwareModule (node.getModuleType()))
    {
        openHardwarePorts (nodeId);   // pas d'éditeur : double-clic = ses ports
        return;
    }

    if (node.isForcedStop())
        return;   // arrêt forcé : rien à éditer tant qu'elle n'est pas réactivée

    juce::AudioProcessor* processor = engine.getPluginInstance (nodeId);

    if (processor == nullptr && node.isModule())
        processor = engine.getProcessor (nodeId);

    if (processor != nullptr && node.isValid())
    {
        app::crash::note ("Editor opened: " + node.getName() + " [" + processor->getName() + "]");   // pour un éventuel rapport de plantage
        windows.add (new PluginWindow (*this, nodeId, node.getName(), *processor));
    }
}

void RackView::closeEditor (juce::String nodeId)   // copie : nodeId vient souvent de la fenêtre supprimée ci-dessous
{
    for (int i = windows.size(); --i >= 0;)
        if (windows[i]->nodeId == nodeId)
        {
            app::crash::note ("Editor closed: " + windows[i]->getName());
            windows.remove (i);
        }
}

void RackView::closeAllEditors()
{
    windows.clear();
    parameterWindows.clear();
}

void RackView::openParameters (const juce::String& nodeId)
{
    for (auto* w : parameterWindows)
    {
        if (w->nodeId == nodeId)
        {
            ui::layering::raise (*w);   // double-clic dans le rack : le seul « premier plan » permis
            return;
        }
    }

    auto* window = parameterWindows.add (new ParametersWindow (engine, nodeId, [this, nodeId] { closeParameters (nodeId); }));
    ui::layering::attachNodeWindow (*window, *this);
    ui::layering::raise (*window);
}

void RackView::closeParameters (juce::String nodeId)   // copie, idem
{
    for (int i = parameterWindows.size(); --i >= 0;)
        if (parameterWindows[i]->nodeId == nodeId)
            parameterWindows.remove (i);
}
