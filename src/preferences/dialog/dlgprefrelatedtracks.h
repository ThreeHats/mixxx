#pragma once

#include <memory>

#include "muxic/relatedtracks/relatedtrackssettings.h"
#include "preferences/dialog/dlgpreferencepage.h"
#include "preferences/usersettings.h"

namespace Ui {
class DlgPrefRelatedTracksDlg;
} // namespace Ui

/// The preferences of the related tracks: the new relations, the panel and
/// the suggestions.
class DlgPrefRelatedTracks : public DlgPreferencePage {
    Q_OBJECT

  public:
    DlgPrefRelatedTracks(QWidget* pParent, UserSettingsPointer pConfig);
    ~DlgPrefRelatedTracks() override;

  public slots:
    void slotUpdate() override;
    void slotApply() override;
    void slotResetToDefaults() override;

  private slots:
    void slotResetWeights();

  private:
    void showSettings(const muxic::RelatedTracksSettings& settings);
    void showWeights(const muxic::RelationSuggester::Weights& weights);

    // A test can include this header without the file that uic makes.
    const std::unique_ptr<Ui::DlgPrefRelatedTracksDlg> m_pUi;
    const UserSettingsPointer m_pConfig;
};
