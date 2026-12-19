#include "muxic/relatedtracks/relateddeckwatcher.h"

#include <algorithm>

#include "control/controlproxy.h"
#include "engine/channels/enginechannel.h"
#include "engine/enginexfader.h"
#include "mixer/playerinfo.h"
#include "mixer/playermanager.h"
#include "moc_relateddeckwatcher.cpp"
#include "muxic/relatedtracks/relatedtrackssettings.h"
#include "muxic/relatedtracks/trackrelationstorage.h"
#include "track/track.h"
#include "util/defs.h"

namespace muxic {

RelatedDeckWatcher::RelatedDeckWatcher(QObject* pParent,
        TrackRelationStorage* pStorage,
        int settleDelayMillis)
        : QObject(pParent),
          m_liveGain(RelatedTracksSettings::kDefaultLiveGain),
          m_liveDeck(0),
          m_active(false),
          m_pending(true),
          m_trackValuesChanged(false) {
    m_pNumDecksControl = make_parented<ControlProxy>(
            QStringLiteral("[App]"), QStringLiteral("num_decks"), this);
    m_pNumDecksControl->connectValueChanged(this, [this](double) {
        updateMixControls();
        requestUpdate();
    });
    m_pCrossfader = make_parented<ControlProxy>(
            QStringLiteral("[Master]"), QStringLiteral("crossfader"), this);
    m_pCrossfader->connectValueChanged(
            this, [this](double) { slotMixChanged(); });
    updateMixControls();

    m_timer.setSingleShot(true);
    m_timer.setInterval(settleDelayMillis);
    connect(&m_timer, &QTimer::timeout, this, &RelatedDeckWatcher::slotTimeout);

    connect(&PlayerInfo::instance(),
            &PlayerInfo::trackChanged,
            this,
            &RelatedDeckWatcher::slotDeckTrackChanged);
    if (pStorage != nullptr) {
        connect(pStorage,
                &TrackRelationStorage::relationsChanged,
                this,
                &RelatedDeckWatcher::requestUpdate);
    }
}

RelatedDeckWatcher::~RelatedDeckWatcher() = default;

int RelatedDeckWatcher::numDecks() const {
    // A control holds a double that a script may set to anything.
    return std::clamp(
            static_cast<int>(m_pNumDecksControl->get()), 0, kMaxNumberOfDecks);
}

DeckTrackList RelatedDeckWatcher::deckTracks() const {
    DeckTrackList deckTracks;
    const int deckCount = numDecks();
    for (int deck = 1; deck <= deckCount; ++deck) {
        const TrackPointer pTrack = PlayerInfo::instance().getTrackInfo(
                PlayerManager::groupForDeck(deck - 1));
        if (!pTrack) {
            continue;
        }
        const TrackId trackId = pTrack->getId();
        if (!trackId.isValid()) {
            continue;
        }
        deckTracks.append(DeckTrack{deck, trackId});
    }
    return deckTracks;
}

int RelatedDeckWatcher::liveDeck() const {
    return m_liveDeck <= numDecks() ? m_liveDeck : 0;
}

void RelatedDeckWatcher::updateMixControls() {
    const int deckCount = numDecks();
    while (static_cast<int>(m_mixControls.size()) < deckCount) {
        const QString group = PlayerManager::groupForDeck(
                static_cast<int>(m_mixControls.size()));
        MixControls controls;
        controls.pPlay = make_parented<ControlProxy>(
                group, QStringLiteral("play"), this);
        controls.pVolume = make_parented<ControlProxy>(
                group, QStringLiteral("volume"), this);
        controls.pOrientation = make_parented<ControlProxy>(
                group, QStringLiteral("orientation"), this);
        controls.pMute = make_parented<ControlProxy>(
                group, QStringLiteral("mute"), this);
        for (ControlProxy* pControl : {controls.pPlay.get(),
                     controls.pVolume.get(),
                     controls.pOrientation.get(),
                     controls.pMute.get()}) {
            pControl->connectValueChanged(
                    this, [this](double) { slotMixChanged(); });
        }
        m_mixControls.push_back(std::move(controls));
    }
    slotMixChanged();
}

bool RelatedDeckWatcher::isLive(
        int deckNumber, double leftGain, double rightGain) const {
    const MixControls& controls = m_mixControls[deckNumber - 1];
    if (controls.pPlay->get() == 0.0 || controls.pMute->get() != 0.0) {
        return false;
    }
    double gain = controls.pVolume->get();
    const int orientation = static_cast<int>(controls.pOrientation->get());
    if (orientation == EngineChannel::LEFT) {
        gain *= leftGain;
    } else if (orientation == EngineChannel::RIGHT) {
        gain *= rightGain;
    }
    return gain >= m_liveGain;
}

void RelatedDeckWatcher::setLiveGain(double liveGain) {
    if (m_liveGain == liveGain) {
        return;
    }
    m_liveGain = liveGain;
    slotMixChanged();
}

void RelatedDeckWatcher::slotMixChanged() {
    CSAMPLE_GAIN leftGain = 1.0;
    CSAMPLE_GAIN rightGain = 1.0;
    // The same values as PlayerInfo uses for the deck that plays.
    EngineXfader::getXfadeGains(m_pCrossfader->get(),
            1.0,
            0.0,
            MIXXX_XFADER_ADDITIVE,
            false,
            &leftGain,
            &rightGain);
    const int deckCount = std::min(numDecks(), static_cast<int>(m_mixControls.size()));
    for (int deck = 1; deck <= deckCount; ++deck) {
        if (!isLive(deck, leftGain, rightGain)) {
            m_liveDecks.removeAll(deck);
        } else if (!m_liveDecks.contains(deck)) {
            m_liveDecks.append(deck);
        }
    }
    // With no live deck, the deck that the audience heard last stays.
    if (m_liveDecks.isEmpty() || m_liveDecks.last() == m_liveDeck) {
        return;
    }
    m_liveDeck = m_liveDecks.last();
    requestUpdate();
}

void RelatedDeckWatcher::setActive(bool active) {
    if (active == m_active) {
        return;
    }
    m_active = active;
    if (!active) {
        if (m_timer.isActive()) {
            m_timer.stop();
            m_pending = true;
        }
        return;
    }
    if (m_pending) {
        // The panel comes back with an old table. It waits for nothing.
        m_pending = false;
        emit updateNeeded();
    }
}

void RelatedDeckWatcher::requestUpdate() {
    if (!m_active) {
        m_pending = true;
        return;
    }
    m_timer.start();
}

void RelatedDeckWatcher::slotTimeout() {
    m_pending = false;
    emit updateNeeded();
}

void RelatedDeckWatcher::slotDeckTrackChanged(const QString& group,
        TrackPointer pNewTrack,
        TrackPointer pOldTrack) {
    Q_UNUSED(pOldTrack);
    if (!PlayerManager::isDeckGroup(group)) {
        return;
    }
    if (pNewTrack) {
        // The connections go away with the track object. A track that
        // left its deck asks for one read too many, and no more.
        connect(pNewTrack.get(),
                &Track::bpmChanged,
                this,
                &RelatedDeckWatcher::slotTrackValuesChanged,
                Qt::UniqueConnection);
        connect(pNewTrack.get(),
                &Track::keyChanged,
                this,
                &RelatedDeckWatcher::slotTrackValuesChanged,
                Qt::UniqueConnection);
    }
    requestUpdate();
}

void RelatedDeckWatcher::slotTrackValuesChanged() {
    m_trackValuesChanged = true;
    requestUpdate();
}

bool RelatedDeckWatcher::takeTrackValuesChanged() {
    const bool changed = m_trackValuesChanged;
    m_trackValuesChanged = false;
    return changed;
}

} // namespace muxic
