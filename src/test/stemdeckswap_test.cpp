#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QTest>

#include "control/controlobject.h"
#include "mixer/playerinfo.h"
#include "stems/stemconversionmanager.h"
#include "test/signalpathtest.h"
#include "track/track.h"

namespace {

class StemDeckSwapTest : public BaseSignalPathTest {
  protected:
    void SetUp() override {
        BaseSignalPathTest::SetUp();
        m_pManager = std::make_unique<mixxx::StemConversionManager>(m_pConfig, nullptr);
        m_pManager->setDeckSwapEnabled(true);
        QObject::connect(m_pManager.get(),
                &mixxx::StemConversionManager::loadTrackToPlayer,
                m_pManager.get(),
                [this](TrackPointer pTrack,
                        const QString& group,
                        mixxx::StemChannelSelection stemMask,
                        bool play) {
                    Deck* pDeck = group == m_sGroup1 ? m_pMixerDeck1.get() : m_pMixerDeck2.get();
                    pDeck->slotLoadTrack(pTrack, stemMask, play);
                });
    }

    void TearDown() override {
        m_pManager.reset();
        BaseSignalPathTest::TearDown();
    }

    TrackPointer newTrack() {
        return Track::newTemporary(getTestDir().filePath(QStringLiteral("sine-30.wav")));
    }

    /// Run the engine and the event loop until the deck reports the track.
    bool waitForDeckTrack(const QString& group, const TrackPointer& pTrack) {
        for (int i = 0; i < 2000; ++i) {
            ProcessBuffer();
            QCoreApplication::processEvents();
            if (PlayerInfo::instance().getTrackInfo(group) == pTrack) {
                return true;
            }
            QTest::qSleep(1);
        }
        return false;
    }

    void settle() {
        for (int i = 0; i < 20; ++i) {
            ProcessBuffer();
            QCoreApplication::processEvents();
        }
    }

    std::unique_ptr<mixxx::StemConversionManager> m_pManager;
};

TEST_F(StemDeckSwapTest, AStoppedDeckGetsTheNewTrackAtTheSamePosition) {
    const TrackPointer pOld = newTrack();
    const TrackPointer pNew = newTrack();
    loadTrack(m_pMixerDeck1.get(), pOld);
    ASSERT_TRUE(waitForDeckTrack(m_sGroup1, pOld));
    ControlObject::set(ConfigKey(m_sGroup1, QStringLiteral("playposition")), 0.5);
    settle();
    ASSERT_NEAR(0.5, ControlObject::get(ConfigKey(m_sGroup1, QStringLiteral("playposition"))), 0.01);

    m_pManager->swapOnStoppedDecks(pOld, pNew);
    ASSERT_TRUE(waitForDeckTrack(m_sGroup1, pNew));
    settle();
    EXPECT_NEAR(0.5, ControlObject::get(ConfigKey(m_sGroup1, QStringLiteral("playposition"))), 0.01);
    EXPECT_EQ(0.0, ControlObject::get(ConfigKey(m_sGroup1, QStringLiteral("play"))));
}

TEST_F(StemDeckSwapTest, ADeckThatPlaysKeepsItsTrack) {
    const TrackPointer pOld = newTrack();
    const TrackPointer pNew = newTrack();
    loadTrack(m_pMixerDeck1.get(), pOld);
    loadTrack(m_pMixerDeck2.get(), pOld);
    ASSERT_TRUE(waitForDeckTrack(m_sGroup1, pOld));
    ASSERT_TRUE(waitForDeckTrack(m_sGroup2, pOld));
    ControlObject::set(ConfigKey(m_sGroup1, QStringLiteral("play")), 1.0);
    settle();

    m_pManager->swapOnStoppedDecks(pOld, pNew);
    // The stopped deck changes, the deck that plays does not.
    ASSERT_TRUE(waitForDeckTrack(m_sGroup2, pNew));
    settle();
    EXPECT_EQ(pOld, PlayerInfo::instance().getTrackInfo(m_sGroup1));
}

TEST_F(StemDeckSwapTest, ADeckWithAnotherTrackKeepsItsTrack) {
    const TrackPointer pOld = newTrack();
    const TrackPointer pNew = newTrack();
    const TrackPointer pOther = newTrack();
    loadTrack(m_pMixerDeck1.get(), pOther);
    ASSERT_TRUE(waitForDeckTrack(m_sGroup1, pOther));

    m_pManager->swapOnStoppedDecks(pOld, pNew);
    settle();
    EXPECT_EQ(pOther, PlayerInfo::instance().getTrackInfo(m_sGroup1));
}

} // anonymous namespace
