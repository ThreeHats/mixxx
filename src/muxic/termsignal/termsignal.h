#pragma once

class QCoreApplication;

namespace muxic {

/// Makes a SIGTERM quit the event loop of the application. Mixxx then shuts
/// down as after a close of the main window: it saves the configuration, the
/// column layouts of the library and the state of the tracks. The exit
/// confirmation does not show.
///
/// The handler runs one time. A second SIGTERM ends the process at once.
void installTermSignalHandler(QCoreApplication* pApp);

} // namespace muxic
