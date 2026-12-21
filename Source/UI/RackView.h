#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../Engine/ShowEngine.h"
#include "../Model/BlueprintLibrary.h"

/**
    Onglet Rack : le graphe de nodes du projet, façon Gig Performer.

      - Nodes : entrées / sorties audio et MIDI de l'interface, une node par
        piste de la timeline, le clic, et les plugins ajoutés.
      - Câbler : glisser d'une broche de sortie vers une broche d'entrée (ou
        l'inverse). Rond = audio, carré = MIDI ; on ne relie que des broches
        de même nature.
      - Clic droit sur le fond : ajouter un plugin. Sur une node : éditeur,
        paramètres et MIDI learn, bypass, activité par chanson, renommer, supprimer.
        Sur un câble : supprimer.
      - Un plugin éteint pour la chanson en cours apparaît grisé, marqué [éteint].
      - Double-clic sur un plugin : son éditeur, dans une fenêtre à part.
      - Suppr : supprime le câble ou le plugin sélectionné.
      - Clic droit sur une broche (modules, entrées / sorties de l'interface) : la renommer.
      - Caméra : molette = zoom autour de la souris (pincement sur trackpad), clic molette
        maintenu = déplacer la vue, « Cadrer » = tout montrer.
      - Sélection multiple : rectangle sur le fond, Maj / Ctrl-clic pour ajouter ou retirer,
        Ctrl+A tout ; on déplace, duplique (Ctrl+D) ou supprime le groupe d'un coup.
      - Câbles animés : ceux qui transportent du signal s'illuminent et des impulsions y
        circulent (audio : brillance selon le niveau ; MIDI : à chaque message).
      - Blueprints : une sélection (nodes, réglages, câbles internes) enregistrée comme modèle,
        hors du projet ; on l'insère depuis la section « Blueprints » du clic droit.
      - Le rack suit la chanson en cours (celle de la timeline) : les pistes des autres
        chansons et les plugins éteints dans celle-ci sont masqués, avec leurs câbles.
        « Tout afficher » les montre tous.

    Tout passe par le modèle (annulable) ; le moteur reconstruit le graphe.
*/
class ParametersWindow;
class SnapshotsPanel;

class RackView : public juce::Component,
                 private juce::ChangeListener,
                 private juce::ValueTree::Listener,
                 private juce::AsyncUpdater,
                 private juce::Timer
{
public:
    explicit RackView (ShowEngine&);
    ~RackView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Canvas;
    class PluginWindow;
    friend class Canvas;

    void openEditor (const juce::String& nodeId);
    void openHardwarePorts (const juce::String& nodeId);   // module hardware : choix des ports
    void closeEditor (juce::String nodeId);       // par valeur : l'appelant est souvent la fenêtre détruite ici
    void closeAllEditors();
    void openParameters (const juce::String& nodeId);
    void closeParameters (juce::String nodeId);   // idem
    void showAddPluginMenu (juce::Point<float> canvasPosition, bool atMouse);
    void insertBlueprint (const juce::File&, juce::Point<float> canvasPosition);

    /** La node est-elle affichée pour la chanson en cours ? */
    bool isNodeShown (const rc::RackNode&);
    void updateSongLabel();
    juce::String shownSongId;

    void attachToShow();
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { triggerAsyncUpdate(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override              { triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override       { triggerAsyncUpdate(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override               { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override;
    void timerCallback() override;

    ShowEngine& engine;
    juce::ValueTree listenedState;

    juce::Label hintLabel;
    juce::TextButton addPluginButton, frameButton;
    juce::ToggleButton showAllToggle, performanceToggle;
    juce::Label songLabel;
    juce::SharedResourcePointer<rc::BlueprintLibrary> blueprints;   // partagée avec l'onglet Blueprints
    std::unique_ptr<SnapshotsPanel> snapshotsPanel;
    std::unique_ptr<Canvas> canvas;
    juce::OwnedArray<PluginWindow> windows;
    juce::OwnedArray<ParametersWindow> parameterWindows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RackView)
};
