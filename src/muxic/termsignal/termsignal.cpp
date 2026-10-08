#include "muxic/termsignal/termsignal.h"

#include <QCoreApplication>
#include <QSocketNotifier>
#include <QtGlobal>

#ifdef Q_OS_UNIX
#include <sys/socket.h>
#include <unistd.h>

#include <csignal>
#endif

#include "util/logger.h"

namespace muxic {

namespace {

const mixxx::Logger kLogger("TermSignal");

#ifdef Q_OS_UNIX
// The signal handler can only write to a socket. The event loop reads the
// other end and quits.
int s_socketPair[2] = {-1, -1};

void handleTermSignal(int) {
    const char byte = 1;
    // Nothing can be done about a failed write in a signal handler.
    [[maybe_unused]] const auto written = ::write(s_socketPair[0], &byte, sizeof(byte));
}
#endif

} // anonymous namespace

void installTermSignalHandler(QCoreApplication* pApp) {
#ifdef Q_OS_UNIX
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, s_socketPair) != 0) {
        kLogger.warning() << "No socket pair for SIGTERM. A SIGTERM ends Mixxx at once.";
        return;
    }
    auto* pNotifier = new QSocketNotifier(s_socketPair[1], QSocketNotifier::Read, pApp);
    QObject::connect(pNotifier, &QSocketNotifier::activated, pApp, [pNotifier, pApp] {
        pNotifier->setEnabled(false);
        char byte;
        [[maybe_unused]] const auto bytesRead = ::read(s_socketPair[1], &byte, sizeof(byte));
        kLogger.info() << "SIGTERM: Mixxx shuts down";
        pApp->quit();
    });

    struct sigaction action = {};
    action.sa_handler = handleTermSignal;
    sigemptyset(&action.sa_mask);
    // A second SIGTERM gets the default action and ends the process.
    action.sa_flags = SA_RESTART | SA_RESETHAND;
    if (::sigaction(SIGTERM, &action, nullptr) != 0) {
        kLogger.warning() << "No handler for SIGTERM. A SIGTERM ends Mixxx at once.";
    }
#else
    Q_UNUSED(pApp);
#endif
}

} // namespace muxic
