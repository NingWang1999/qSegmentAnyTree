#pragma once

#include <ccStdPluginInterface.h>
#include <ccPickingListener.h>

class ccPointCloud;
class QDialog;

class SatPlugin final : public QObject, public ccStdPluginInterface, private ccPickingListener
{
    Q_OBJECT
    Q_INTERFACES(ccPluginInterface ccStdPluginInterface)
    Q_PLUGIN_METADATA(IID "cccorp.cloudcompare.plugin.qSegmentAnyTree" FILE "info.json")

public:
    SatPlugin();
    QList<QAction*> getActions() override;
    void onNewSelection(const ccHObject::Container&) override;
    void registerCommands(ccCommandLineInterface*) override;

private:
    void open();
    void onItemPicked(const PickedItem&) override;
    void run(ccPointCloud*, int point, bool reuse);
    QList<QAction*> actions;
    QDialog* picking = nullptr;
    unsigned cloudId = 0;
    int pickedIndex = -1;
    bool busy = false;
};
