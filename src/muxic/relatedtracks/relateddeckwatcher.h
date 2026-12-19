#pragma once

#include <QList>
#include <QObject>
#include <QTimer>
#include <vector>

#include "muxic/relatedtracks/decktrack.h"
#include "track/track_decl.h"
#include "util/parented_ptr.h"

class ControlProxy;

namespace muxic {

class TrackRelationStorage;

/// Says when the related tracks panel must read its table again.
///
/// The watcher follows the decks and the relation table. A watcher that is
/// not active reports nothing and remembers the request.
class RelatedDeckWatcher : public QObject {
    Q_OBJECT

  public:
    /// A deck load moves the selection of the user too, thus a read waits.
    static constexpr int kSettleDelayMillis = 150;

    RelatedDeckWatcher(QObject* pParent,
            TrackRelationStorage* pStorage,
            int settleDelayMillis = kSettleDelayMillis);
    ~RelatedDeckWatcher() override;

    /// The decks that hold a track, in the order of the deck numbers.
    DeckTrackList deckTracks() const;

    /// The count of the decks of the mixer.
    int numDecks() const;

    /// The deck that the audience heard last, or zero before a deck played
    /// to the main output. A deck is live while it plays and its fader and
    /// the crossfader let it through. The headphone cue does not count.
    /// When the newest live deck stops, the live deck before it comes back.
    int liveDeck() const;

    /// Sets the gain of the fader and the crossfader from which a deck is
    /// live.
    void setLiveGain(double liveGain);

    bool isActive() const {
        return m_active;
    }
    /// The panel is on screen and its toggle is on.
    void setActive(bool active);

    /// A deck, a relation or the mode of the panel changed.
    void requestUpdate();

    /// True one time after the tempo or the key of a deck track changed.
    /// The suggestions read these two values, and the analysis of a new
    /// track sets them after the load.
    bool takeTrackValuesChanged();

  signals:
    /// Read the table again.
    void updateNeeded();

  private slots:
    void slotDeckTrackChanged(const QString& group,
            TrackPointer pNewTrack,
            TrackPointer pOldTrack);
    void slotTimeout();
    void slotTrackValuesChanged();
    void slotMixChanged();

  private:
    /// The controls of one deck that say if the main output carries it.
    struct MixControls {
        parented_ptr<ControlProxy> pPlay;
        parented_ptr<ControlProxy> pVolume;
        parented_ptr<ControlProxy> pOrientation;
        parented_ptr<ControlProxy> pMute;
    };

    /// Makes the controls of the decks that came after the last call.
    void updateMixControls();
    bool isLive(int deckNumber, double leftGain, double rightGain) const;

    /// A deck below this gain is not live.
    double m_liveGain;

    parented_ptr<ControlProxy> m_pNumDecksControl;
    parented_ptr<ControlProxy> m_pCrossfader;
    std::vector<MixControls> m_mixControls;
    /// The live decks, in the order in which they became live.
    QList<int> m_liveDecks;
    int m_liveDeck;
    QTimer m_timer;
    bool m_active;
    /// A request that came in while the watcher was not active.
    bool m_pending;
    bool m_trackValuesChanged;
};

} // namespace muxic
