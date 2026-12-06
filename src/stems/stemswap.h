#pragma once

#include <QString>

#include "track/track_decl.h"

class TrackCollectionManager;

namespace mixxx {

struct StemSwapResult {
    bool ok = false;
    /// The reason of a failure, for the user.
    QString message;
};

/// Put a stem track in place of its source track. The link goes into the
/// table muxic_stem_links first, then the stem track takes the rows of the
/// source track in the playlists, the Auto DJ queue and the crates, and the
/// source track is hidden. The history playlists keep the source track.
///
/// With copyTrackData the stem track gets the cues, the grid and the tags
/// of the source track. Without it the stem track keeps its own. The play
/// counter, the date and the fork values go to the stem track in both
/// cases.
StemSwapResult useStemInPlace(TrackCollectionManager* pTrackCollectionManager,
        const TrackPointer& pSourceTrack,
        const TrackPointer& pStemTrack,
        bool copyTrackData);

/// Undo useStemInPlace. The source track is visible again, gets the cues,
/// the grid and the tags of the stem track, and takes the rows back. The
/// stem track stays in the library. pTrack is the stem track or the source
/// track of a link. ppSourceTrack and ppStemTrack get the two tracks.
StemSwapResult useOriginal(TrackCollectionManager* pTrackCollectionManager,
        const TrackPointer& pTrack,
        TrackPointer* ppSourceTrack = nullptr,
        TrackPointer* ppStemTrack = nullptr);

} // namespace mixxx
