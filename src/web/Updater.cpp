// Im Browser ist immer die Fassung da, die auf dem Server liegt.
#include "ui/Updater.h"

std::function<bool(const QString &, const QStringList &)> Updater::launch;
Updater::Updater(QObject *parent) : QObject(parent) {}
bool Updater::possible() { return false; }
bool Updater::automatic() { return false; }
void Updater::setAutomatic(bool) {}
void Updater::start() {}
void Updater::check(bool) {}
void Updater::install() {}
void Updater::closing(bool) {}
QString Updater::message() const { return {}; }
QString Updater::file() const { return {}; }
void Updater::set(State, const QString &) {}
void Updater::answered() {}
void Updater::download() {}
void Updater::downloaded() {}
