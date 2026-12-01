#ifndef QAFL_MENUS_H
#define QAFL_MENUS_H

#include <QTextOption>

class DatabaseTabWidget;
class MainWindow;

namespace Qafl::Menus
{
    void setActive(bool active);
    void install(MainWindow* window, DatabaseTabWidget* tabs);
    QTextOption textOption(Qt::LayoutDirection direction);
}

#endif // QAFL_MENUS_H
