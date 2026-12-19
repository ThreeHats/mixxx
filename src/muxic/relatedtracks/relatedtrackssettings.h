#pragma once

#include <QObject>
#include <QString>

#include "muxic/relatedtracks/relationsuggester.h"
#include "muxic/relatedtracks/trackrelation.h"
#include "preferences/usersettings.h"

namespace muxic {

/// The user settings of the related tracks: the new relations, the panel
/// and the suggestions. The group of the settings file is `[RelatedTracks]`.
class RelatedTracksSettings {
  public:
    /// The view that the panel shows at the start of Mixxx.
    enum class StartView {
        LastUsed = 0,
        Related = 1,
        Suggestions = 2,
    };

    /// The key rule of a suggestion.
    enum class KeyFilter {
        /// The keys that mix with the key of the reference track.
        Compatible = 0,
        /// Only the key of the reference track.
        Same = 1,
        /// Each key.
        Off = 2,
    };

    /// The values of startDeck() that are not a deck number.
    static constexpr int kStartDeckLastUsed = -2;
    static constexpr int kStartDeckLive = -1;
    static constexpr int kStartDeckAll = 0;

    static constexpr double kDefaultLiveGain = 0.1;
    static constexpr double kMinLiveGain = 0.01;
    static constexpr double kMaxLiveGain = 1.0;
    static constexpr int kMaxRating = 5;
    static constexpr double kMaxWeight = 100.0;
    static constexpr double kMinBpmRange = 1.0;
    static constexpr double kMaxBpmRange = 100.0;

    static const QString kConfigGroup;

    /// Reads the settings. A value out of its range gives the default.
    static RelatedTracksSettings readFrom(const UserSettingsPointer& pConfig);
    /// Writes the settings and tells each listener of
    /// RelatedTracksSettingsNotifier.
    void writeTo(const UserSettingsPointer& pConfig) const;

    /// True if "Relate to Deck N" of the track menu makes a relation that
    /// leads both ways. The submenu of the menu offers the other direction.
    bool menuRelatesBothWays = true;
    /// True if the control `relate_active_decks` makes a relation that
    /// leads both ways.
    bool controlRelatesBothWays = true;
    /// The type and the rating of a new relation.
    QString defaultType = kDefaultTrackRelationType;
    int defaultRating = 0;

    StartView startView = StartView::LastUsed;
    /// kStartDeckLastUsed, kStartDeckLive, kStartDeckAll or a deck number.
    int startDeck = kStartDeckLastUsed;
    /// A deck is live from this gain of its fader and the crossfader.
    double liveGain = kDefaultLiveGain;

    KeyFilter keyFilter = KeyFilter::Compatible;
    /// True if a track of this session is not a suggestion.
    bool hidePlayed = true;
    /// True if the relations of the deck track come before the
    /// suggestions. If not, the score gives their place.
    bool relationsFirst = true;
    /// The tempo range and the points of the score.
    RelationSuggester::Weights weights;

    friend bool operator==(const RelatedTracksSettings& lhs,
            const RelatedTracksSettings& rhs) = default;
};

/// Tells the panel and the sidebar that the settings changed.
class RelatedTracksSettingsNotifier : public QObject {
    Q_OBJECT

  public:
    static RelatedTracksSettingsNotifier* instance();

  signals:
    void settingsChanged();

  private:
    RelatedTracksSettingsNotifier() = default;

    friend class RelatedTracksSettings;
};

} // namespace muxic
