#include <QCoreApplication>
#include <KService>
#include <KApplicationTrader>
#include <iostream>
int main(int argc, char **argv) {
    QCoreApplication app(argc,argv);
    const QString id="command-gaming-mode.desktop";
    const QString path="/home/steamos/.local/share/applications/"+id;
    const QString exe="/home/steamos/.local/share/command-gaming-mode/command-gaming-mode";
    auto results=KApplicationTrader::query([&](const KService::Ptr &s){return s->storageId()==id;});
    if (results.size()!=1) return 1;
    auto s=results.front();
    if (!s->isValid() || !s->isApplication() || s->noDisplay() || !s->showInCurrentDesktop() ||
        !s->categories().contains("Game") || s->name()!="Steam Gaming Mode" ||
        s->entryPath()!=path || s->exec()!=exe || s->terminal()) return 2;
    std::cout<<"KDE_MENU_OK "<<s->storageId().toStdString()<<"\n";
}
