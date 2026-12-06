#pragma once

#include <QIcon>
#include <QString>

class QApplication;

namespace fission::ui {

// The light, compact look (modelled on Fusion 360's): Qt's Fusion style, a light palette,
// a 12 px interface font and a stylesheet for the ribbon, browser, timeline and menus.
// Call once, after the QApplication exists and before windows are created.
void applyTheme(QApplication& app);

// Toolbar and browser icons, drawn in code so they stay crisp at any scale.
// Unknown names give an empty icon.
QIcon icon(const QString& name);

} // namespace fission::ui
