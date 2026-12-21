#include "Plugin.h"
#include <ReferenceCloud.h>
#include <ccCommandLineInterface.h>
#include <ccPickingHub.h>
#include <ccPointCloud.h>
#include <ccScalarField.h>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFormLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMessageBox>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QtEndian>
#include <cmath>
#include <cstring>
#include <QVBoxLayout>
#include <QScopedValueRollback>
#include <memory>
#include <algorithm>
#include <map>
#include <random>
#include <unordered_map>
#include <QProgressDialog>
#include <QCheckBox>

namespace {
using Cloud = std::unique_ptr<ccPointCloud>;
constexpr auto Instance = "PredInstance";
constexpr auto Semantic = "PredSemantic";
constexpr auto Score = "SATv2_TreeScore";
constexpr auto Title = "SegmentAnyTreeV2";

void require(bool ok, const QString& why)
{
    if (!ok) throw why;
}

struct Options {
    double metres = 1.0;
    double radius = 0.0;
    int cap = 300000;
    int pick = -1;
};

Cloud subset(ccPointCloud& source, CCCoreLib::ReferenceCloud& indices)
{
    int warnings = 0;
    Cloud out(source.partialClone(&indices, &warnings, false));
    require(out && !warnings && out->size() == indices.size(),
            "无法完整复制点云属性，请减小分割范围或释放内存。");
    out->setDisplay(source.getDisplay());
    out->setEnabled(true);
    out->setVisible(true);
    return out;
}

// Match the release's float32 centering and 10 cm grid before crossing into WSL.
// The original points stay in CloudCompare. Recompute their key when splitting.
struct Record {
    quint64 key;
    float xyz[3];
    quint32 count;
};
static_assert(sizeof(Record)==24 && Q_BYTE_ORDER==Q_LITTLE_ENDIAN, "wire layout");

class Grid {
    struct Cell {
        quint64 key;
        double sum[3]{};
        unsigned count = 0;
    };
    std::unordered_map<quint64, unsigned> index;
    std::vector<Cell> cells;
    double metres;
    double lower[3]{}, centerX=0,centerY=0,radius2=-1;
    float shift[3]{};

    quint64 keyOf(const CCVector3& p,float* xyz=nullptr) const {
        quint64 key=0;
        for(int d=0;d<3;++d) {
            float local = float(double(p.u[d])*metres-lower[d])-shift[d];
            if (xyz) xyz[d]=local;
            int bin=int(std::floor(local/0.1f));
            key=(key<<16) | quint16(bin+32768);
        }
        return key;
    }
public:
    unsigned points=0;
    bool inside(const CCVector3& p) const {
        double x=double(p.x)-centerX, y=double(p.y)-centerY;
        return radius2<0 || x*x+y*y<=radius2;
    }
    unsigned size() const {return unsigned(cells.size());}
    unsigned at(const CCVector3& p) const {return index.at(keyOf(p));}
    unsigned count(unsigned j) const {return cells[j].count;}
    Record record(unsigned j) const {
        const auto& cell=cells[j];
        Record rec{cell.key,{},cell.count};
        for (int d=0;d<3;++d) rec.xyz[d]=float(cell.sum[d]/cell.count);
        return rec;
    }
    template<class Source>
    Grid(const Source& src, const Options& o, QProgressDialog* progress=nullptr)
        : metres(o.metres/src.getGlobalScale()) {
        require(src.size()>0 && std::isfinite(metres) && metres>0, "点云为空或单位无效。");
        if(o.pick>=0 && o.radius>0) {
            require(unsigned(o.pick)<src.size(),"请重新拾取树干。");
            const auto& p=*src.getPoint(o.pick);
            centerX=p.x;
            centerY=p.y;
            radius2=std::pow(o.radius/metres,2);
        }
        double high[3]{};
        for(unsigned pass=0;pass<2;++pass) {
            for(unsigned i=0;i<src.size();++i) {
                if(progress && !(i%262144)) {
                    progress->setValue(int(pass*50+50.0*i/src.size()));
                    if(progress->wasCanceled()) throw QString();
                }
                const auto& p=*src.getPoint(i);
                if (!inside(p)) continue;
                if(!pass) {
                    for(int d=0;d<3;++d) {
                        double a=double(p.u[d])*metres;
                        if(!std::isfinite(a)) throw QString("点云中存在无效坐标。");
                        if(!points || lower[d]>a) lower[d]=a;
                        if(!points || high[d]<a) high[d]=a;
                    }
                    ++points;
                } else {
                    float xyz[3];
                    quint64 key=keyOf(p,xyz);
                    auto found=index.try_emplace(key,unsigned(cells.size()));
                    if(found.second) cells.push_back(Cell{key});
                    auto& cell=cells[found.first->second];
                    for(int d=0;d<3;++d) cell.sum[d]+=xyz[d];
                    ++cell.count;
                }
            }
            if(!pass) {
                require(points>0, "所选区域为空。");
                double extent[3];
                for(int d=0;d<3;++d) extent[d]=high[d]-lower[d];
                require(*std::max_element(extent,extent+3)<=2000 &&
                        (extent[0]+3)*(extent[1]+3)<=500000, "范围异常，请检查坐标单位或缩小裁剪范围。");
                for(int d=0;d<2;++d) shift[d]=float(extent[d])*0.5f;
            }
        }
        if(progress) progress->setValue(100);
    }
};

struct Labels {
    QByteArray bytes;
    unsigned size=0, trees=0;
    QString stats;
    unsigned id(unsigned i) const { return qFromLittleEndian<quint32>(bytes.constData()+12+4*i); }
    quint8 semantic(unsigned i) const { return quint8(bytes.constData()[12+4*size+i]); }
    float score(unsigned j) const {
        float value;
        std::memcpy(&value,bytes.constData()+12+5*size+4*j,4);
        return value;
    }
    Labels(QByteArray reply, unsigned n, QString report={}): bytes(std::move(reply)),size(n),stats(report) {
        require(bytes.size()>=16 && bytes.startsWith("SAT2") &&
                qFromLittleEndian<quint32>(bytes.constData()+4)==size, "推理返回的体素数不一致。");
        trees=qFromLittleEndian<quint32>(bytes.constData()+8);
        require(trees<=n && trees<=16777215 && bytes.size()==16+5LL*n+4LL*trees, "标签数据不完整。");
        for(unsigned i=0;i<size;++i)
            if(id(i)>trees || semantic(i)>2) throw QString("模型返回无效标签。");
        for(unsigned j=0;j<=trees;++j)
            if(!std::isfinite(score(j))) throw QString("树木评分无效。");
    }
};

Cloud extract(ccPointCloud& source, int id)
{
    require(id > 0, "提取时须给出正树号。");
    int idx = source.getScalarFieldIndexByName(Instance);
    require(idx >= 0, "缺少 PredInstance 标量场。");
    auto field = source.getScalarField(idx);
    CCCoreLib::ReferenceCloud ids(&source);
    for (unsigned i = 0; i < source.size(); ++i)
        if (field->getValue(i) == id) require(ids.addPointIndex(i), "内存不足。");
    require(ids.size() > 0, "点云中没有这个树号。");
    auto tree = subset(source, ids);
    tree->setName(source.getName() + QString(" · Tree %1").arg(id));
    tree->showSF(false);
    tree->showColors(tree->hasColors());
    return tree;
}

Labels infer(const Grid& grid, const Options& opts, QWidget* parent)
{
    const unsigned n=grid.size();
    require(n && 16LL + 5LL*n + 4LL*std::min(n,16777215u) < INT_MAX,
            "非空体素过多，超过 Qt 5 单条结果的大小限制。请减小范围。");
    QProcess proc;
    QByteArray reply;
    QString log;
    QEventLoop loop;
    bool cancelled = false;
    QDialog dialog(parent);
    dialog.setWindowTitle(Title);
    dialog.setWindowModality(Qt::ApplicationModal);
    auto* layout = new QVBoxLayout(&dialog);
    const auto distro = qEnvironmentVariable("QSAT_DISTRO", QStringLiteral("Ubuntu"));
    auto* label = new QLabel(QString("正在连接 WSL2 · %1 …").arg(distro));
    label->setTextFormat(Qt::PlainText);
    auto* bar = new QProgressBar;
    auto* stop = new QPushButton("取消分割");
    auto* time = new QLabel;
    layout->addWidget(new QLabel(QString("处理 %1 个点 · 每个窗口最多 %2 个体素").arg(grid.points).arg(opts.cap)));
    layout->addWidget(label);
    layout->addWidget(bar);
    layout->addWidget(time);
    layout->addWidget(stop);
    dialog.setMinimumWidth(460);
    bar->setRange(0,0);
    QElapsedTimer clock;
    QTimer timer;
    clock.start();
    QObject::connect(&timer, &QTimer::timeout, [&]() {
        time->setText(QString("已用时 %1 秒").arg(clock.elapsed()/1000));
    });
    QObject::connect(stop, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(&dialog, &QDialog::rejected, [&]() {
        cancelled = true;
        proc.write("X", 1);
        proc.closeWriteChannel();
        QTimer::singleShot(1800, &proc, &QProcess::kill);
    });
    QObject::connect(&proc, &QProcess::readyReadStandardError, [&]() {
        log += QString::fromUtf8(proc.readAllStandardError());
        log = log.right(6000);
        label->setText(log.trimmed().section('\n', -1).left(64));
    });
    QObject::connect(&proc, &QProcess::readyReadStandardOutput, [&]() {
        reply += proc.readAllStandardOutput();
        if (reply.size() > qint64(n)*9 + 16) proc.kill();
    });
    QObject::connect(&proc, qOverload<int,QProcess::ExitStatus>(&QProcess::finished), &loop, &QEventLoop::quit);
    QObject::connect(&proc, &QProcess::errorOccurred, [&](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) loop.quit();
    });
    unsigned sent = 0;
    auto send = [&]() {
        if (cancelled || sent == n || proc.bytesToWrite() > 2097152) return;
        // Limit queued memory even when the cloud is larger than the GPU.
        unsigned end = std::min(n, sent + 65536u);
        std::vector<Record> batch;
        batch.reserve(end-sent);
        for(;sent<end;++sent) batch.push_back(grid.record(sent));
        auto bytes=qint64(batch.size()*sizeof(Record));
        if(proc.write(reinterpret_cast<const char*>(batch.data()), bytes)!=bytes) proc.kill();
    };
    QObject::connect(&proc, &QProcess::started, send);
    QObject::connect(&proc, &QProcess::bytesWritten, send);
    if (parent) { dialog.show(); timer.start(1000); }
    proc.start("wsl.exe", {"-d",distro,"--cd","~","--exec","./qsatv2/releases/v1.0.0/runtime/bin/python",
               "-u","qsatv2/releases/v1.0.0/worker.py",QString::number(n),
               QString::number(grid.points),
               QString::number(opts.cap),"--watch"});
    if (proc.state() != QProcess::NotRunning) loop.exec();
    if (cancelled) throw QString();
    reply += proc.readAllStandardOutput();
    log += QString::fromUtf8(proc.readAllStandardError());
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0 || reply.isEmpty()) {
        if (log.contains("out of memory", Qt::CaseInsensitive))
            throw QString("GPU 显存不足。请释放显存、缩小范围或降低体素上限。\n") + log.right(650);
        throw QString("分割失败。请运行安装包中的 Check.cmd 检查 WSL2 环境。\n") +
              (log.isEmpty() ? proc.errorString() : log.right(1000));
    }
    QString report;
    for(const auto& line : log.split('\n'))
        if(line.startsWith("STATS ")) report=line.mid(6).trimmed();
    require(!report.isEmpty(),"未收到窗口统计，请检查 worker.py 版本。");
    return Labels(std::move(reply), n, report);
}

void freshCloud(const ccPointCloud& cloud)
{
    for(auto field : {Instance, Semantic, Score})
        require(cloud.getScalarFieldIndexByName(field)<0,"已有同名字段，请改用原始点云。");
}

ccColorScale::Shared palette(unsigned maxId)
{
    // A stable pseudo-random palette keyed by ID, without replacing measured RGB.
    auto scale=ccColorScale::Create("SATv2 · Tree ID");
    scale->insert({0.0,QColor(133,140,147)},false);
    unsigned steps=std::clamp(maxId,1u,1023u);
    std::mt19937 rng(42);
    for(unsigned i=1;i<=steps;++i) {
        unsigned hue=(137*i+rng()%59)%360;
        scale->insert({double(i)/steps,QColor::fromHsv(hue,195,235)},false);
    }
    scale->update();
    scale->setAbsolute(0,std::max(maxId,1u));
    return scale;
}

void displayIds(ccPointCloud& cloud, const ccColorScale::Shared& scale)
{
    int a=cloud.getScalarFieldIndexByName(Instance);
    require(a>=0,"分割块缺少树号。");
    // The alpha SDK returns raw pointers, the stable SDK returns shared_ptr.
    auto owner=cloud.getScalarField(a);
    auto* sf=static_cast<ccScalarField*>(&*owner);
    sf->setColorScale(scale);
    sf->setColorRampSteps(1024);
    cloud.setCurrentDisplayedScalarField(a);
    cloud.showSF(true);
}

void applyLabels(ccPointCloud& cloud, const Grid& grid, const Labels& labels)
{
    freshCloud(cloud);
    int a=cloud.addScalarField(Instance), b=cloud.addScalarField(Semantic), c=cloud.addScalarField(Score);
    require(a>=0 && b>=0 && c>=0,"无法新建标量场，请检查可用内存。");
    auto ins=cloud.getScalarField(a);
    auto cls=cloud.getScalarField(b);
    auto quality=cloud.getScalarField(c);
    for(unsigned i=0;i<cloud.size();++i) {
        unsigned v=grid.at(*cloud.getPoint(i)), id=labels.id(v);
        ins->setValue(i,id);
        cls->setValue(i,labels.semantic(v));
        quality->setValue(i,labels.score(id));
    }
    for(const auto& f : {ins,cls,quality}) f->computeMinAndMax();
}

// Partition once, then clone one block at a time. No additional full labelled
// cloud is created in split mode. Preserve every point, including ID 0.
using Blocks=std::vector<Cloud>;
Blocks partition(ccPointCloud& source, const Grid* grid=nullptr, const Labels* labels=nullptr,
                 QProgressDialog* progress=nullptr)
{
    require((grid==nullptr)==(labels==nullptr),"分割结果不匹配。");
    struct Bucket {
        unsigned count=0;
        std::unique_ptr<CCCoreLib::ReferenceCloud> indices;
    };
    std::map<unsigned,Bucket> bins;
    auto ids=source.getScalarFieldIndexByName(Instance)<0 ? nullptr :
              source.getScalarField(source.getScalarFieldIndexByName(Instance));
    auto readId=[&](unsigned i) {
        double value=ids->getValue(i);
        if(!(value>=0 && value<=16777215 && std::floor(value)==value))
            throw QString("PredInstance 有无效树号。未拆分，请检查标量场。");
        return unsigned(value);
    };
    if(grid) {
        for(unsigned v=0;v<grid->size();++v) bins[labels->id(v)].count+=grid->count(v);
    } else {
        require(ids!=nullptr,"需要 PredInstance 标量场。");
        for(unsigned i=0;i<source.size();++i) ++bins[readId(i)].count;
    }
    require(!bins.empty(),"没有可拆分的点。");
    for(auto& [id,b] : bins) {
        b.indices=std::make_unique<CCCoreLib::ReferenceCloud>(&source);
        require(b.indices->reserve(b.count),"可用内存不足，无法分配分割块。");
    }
    for(unsigned i=0;i<source.size();++i) {
        if(progress && !(i%262144)) {
            progress->setValue(int(45.0*i/source.size()));
            if(progress->wasCanceled()) throw QString();
        }
        unsigned id;
        if(grid) {
            const auto& p=*source.getPoint(i);
            if(!grid->inside(p)) continue;
            id=labels->id(grid->at(p));
        } else {
            id=readId(i);
        }
        if(!bins.at(id).indices->addPointIndex(i)) throw QString("可用内存不足。");
    }
    auto scale=palette(bins.rbegin()->first);
    Blocks parts;
    parts.reserve(bins.size());
    unsigned total=0;
    for(auto& [id,b] : bins) {
        if(progress) {
            progress->setValue(45+int(54.0*parts.size()/bins.size()));
            if(progress->wasCanceled()) throw QString();
        }
        require(b.indices->size()==b.count,"拆分索引与点数不一致。");
        auto part=subset(source,*b.indices);
        b.indices.reset();
        if(labels) applyLabels(*part,*grid,*labels);
        displayIds(*part,scale);
        part->setName(id ? QString("Tree %1").arg(id,4,10,QChar('0')) :
                           QString("0000 · 未分配（含地面）"));
        total+=part->size();
        parts.push_back(std::move(part));
    }
    require(total==(grid ? grid->points : source.size()),"拆分前后点数不一致。");
    if(progress) progress->setValue(100);
    return parts;
}

QString message(const std::exception& e) { return QString::fromUtf8(e.what()); }

class SatCommand final : public ccCommandLineInterface::Command {
    QString op;
public:
    explicit SatCommand(QString keyword) : Command(Title,keyword), op(keyword) {}
    bool process(ccCommandLineInterface& cmd) override {
        try {
            require(cmd.clouds().size()==1, "Load exactly one cloud.");
            auto d=cmd.clouds().front();
            if(op=="SATV2") {
                freshCloud(*d.pc);
                Options o;
                Grid grid(*d.pc,o);
                auto labels=infer(grid,o,nullptr);
                applyLabels(*d.pc,grid,labels);
                displayIds(*d.pc,palette(labels.trees));
                cmd.print(labels.stats);
                cmd.print(QString("SATv2: %1 trees, %2 points, %3 voxels")
                          .arg(labels.trees).arg(grid.points).arg(grid.size()));
            } else {
                Blocks parts;
                if(op=="SATV2_EXTRACT") {
                    require(!cmd.arguments().isEmpty(), "Expected a positive tree ID.");
                    int id=cmd.arguments().takeFirst().toInt();
                    parts.push_back(extract(*d.pc,id));
                } else {
                    parts=partition(*d.pc);
                }
                for(auto& part:parts) {
                    int id=int(part->getScalarField(part->getScalarFieldIndexByName(Instance))->getValue(0));
                    cmd.print(QString("SATv2 Tree %1: %2 points").arg(id).arg(part->size()));
                    cmd.clouds().emplace_back(part.get(),d.basename+QString("_Tree%1").arg(id),d.path);
                    part.release();
                }
            }
            return true;
        } catch(const QString& e) { return cmd.error(e); }
          catch(const std::exception& e) { return cmd.error(message(e)); }
    }
};
} // namespace

SatPlugin::SatPlugin() : ccStdPluginInterface(":/qSegmentAnyTreeReview/info.json") {}

void SatPlugin::registerCommands(ccCommandLineInterface* cmd)
{
    for (auto keyword : {"SATV2","SATV2_EXTRACT","SATV2_SPLIT"})
        cmd->registerCommand(ccCommandLineInterface::Command::Shared(new SatCommand(keyword)));
}

QList<QAction*> SatPlugin::getActions()
{
    if (actions.empty()) {
        auto* action = new QAction(getIcon(), "SegmentAnyTreeV2 · 单木分割与拆分", this);
        action->setToolTip("点选树干只确定圆心，分割后按 PredInstance 分色并拆分");
        connect(action, &QAction::triggered, this, &SatPlugin::open);
        actions << action;
    }
    return actions;
}

void SatPlugin::onNewSelection(const ccHObject::Container& entities)
{
    if (!actions.empty()) actions.first()->setEnabled(!busy && entities.size()==1 &&
        entities.front()->isA(CC_TYPES::POINT_CLOUD));
}

void SatPlugin::open()
{
    if (!m_app || busy) return;
    const auto& selected = m_app->getSelectedEntities();
    auto* parent = m_app->getMainWindow();
    if (selected.size()!=1 || !selected[0]->isA(CC_TYPES::POINT_CLOUD)) {
        QMessageBox::information(parent,Title,"请在 DB Tree 中选择一份点云。");
        return;
    }
    QScopedValueRollback<bool> lock(busy,true);
    auto* source = static_cast<ccPointCloud*>(selected.front());
    cloudId = source->getUniqueID();
    bool reuse = source->getScalarFieldIndexByName(Instance) >= 0;
    int pick = -1;
    if (reuse) {
        if (QMessageBox::question(parent,Title,"这份点云已有 PredInstance。直接按树号拆分全部点？\n保留未分配点，无需重新推理。")==QMessageBox::Yes)
            run(source,-1,true);
        return;
    } else {
        QMessageBox choose(QMessageBox::Question,Title,
            QString("选中 %1 个点。请选择分割范围。").arg(source->size()),QMessageBox::Cancel,parent);
        auto* target = choose.addButton("点选树干裁剪",QMessageBox::AcceptRole);
        auto* all = choose.addButton("整片分割",QMessageBox::ActionRole);
        choose.setDefaultButton(target);
        choose.exec();
        if (choose.clickedButton()!=all && choose.clickedButton()!=target) return;
        if (choose.clickedButton()==all) {
            run(source,-1,false);
            return;
        }
    }

    auto* hub=m_app->pickingHub();
    if (!hub || !hub->addListener(this,true,true,ccGLWindowInterface::POINT_PICKING)) {
        QMessageBox::warning(parent,Title,"无法拾取点。请先退出其他拾取工具并激活三维视图。");
        return;
    }
    QDialog prompt(parent,Qt::Tool);
    prompt.setWindowTitle(Title);
    auto* box = new QVBoxLayout(&prompt);
    auto* text = new QLabel("请在树干上点选裁剪圆心，保留圆内全部分割块。");
    box->addWidget(text);
    auto* cancel = new QPushButton("取消拾取");
    box->addWidget(cancel);
    connect(cancel,&QPushButton::clicked,&prompt,&QDialog::reject);
    picking = &prompt;
    pickedIndex = -1;
    QEventLoop wait;
    connect(&prompt,&QDialog::finished,&wait,&QEventLoop::quit);
    prompt.move(parent->mapToGlobal(QPoint(25,110)));
    prompt.show();
    wait.exec();
    hub->removeListener(this);
    picking = nullptr;
    pick = pickedIndex;
    if (pick >= 0 && m_app->dbRootObject()->find(cloudId)==source)
        run(source,pick,reuse);
    busy=false;
    onNewSelection(m_app->getSelectedEntities());
}

void SatPlugin::onItemPicked(const PickedItem& pi)
{
    if (!picking) return;
    if (!pi.entity || pi.entityCenter || pi.entity->getUniqueID()!=cloudId) {
        dispToConsole("请在最初选中的点云上点击树干。",ccMainAppInterface::WRN_CONSOLE_MESSAGE);
        return;
    }
    pickedIndex = int(pi.itemIndex);
    picking->accept();
}

void SatPlugin::run(ccPointCloud* source, int point, bool reuse)
{
    auto* parent = m_app->getMainWindow();
    try {
        Options opts;
        opts.pick=point;
        bool split=true;
        if (!reuse) {
            QDialog settings(parent);
            settings.setWindowTitle(Title);
            QFormLayout form(&settings);
            form.addRow(new QLabel(point>=0 ? "点选位置仅确定圆心，保留圆内所有树和全部高度。" : "对所选点云的全部点进行分割。"));
            QDoubleSpinBox radius;
            radius.setRange(0,500);
            radius.setValue(15);
            radius.setSuffix(" m");
            radius.setSpecialValueText("全部点");
            if (point>=0) form.addRow("水平半径", &radius);
            QComboBox units;
            units.addItems({"米 (m)", "厘米 (cm)", "毫米 (mm)"});
            form.addRow("原始坐标单位", &units);
            QSpinBox cap;
            cap.setRange(10000,1200000);
            cap.setSingleStep(50000);
            cap.setValue(opts.cap);
            form.addRow("每个窗口的体素上限", &cap);
            QCheckBox separate("按树号分色并拆成独立点云（保留未分配点）");
            separate.setChecked(true);
            form.addRow(&separate);
            form.addRow(new QLabel("输入应为 Z 轴向上，建议保留地面和邻木。\n每个半径 12 米的窗口按 10 厘米体素计算。仅超限时抽样。\n运行后可在控制台查看最大窗口、抽样次数和显存峰值。\n取消勾选时仅生成一个带标签的点云，稍后可再次启动插件拆分。"));
            QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            buttons.button(QDialogButtonBox::Ok)->setText("开始分割");
            buttons.button(QDialogButtonBox::Cancel)->setText("取消");
            connect(&buttons,&QDialogButtonBox::accepted,&settings,&QDialog::accept);
            connect(&buttons,&QDialogButtonBox::rejected,&settings,&QDialog::reject);
            form.addRow(&buttons);
            if (settings.exec()!=QDialog::Accepted) return;
            opts.metres = units.currentIndex()==0 ? 1.0 : (units.currentIndex()==1 ? 0.01 : 0.001);
            opts.cap = cap.value();
            opts.radius = point>=0 ? radius.value() : 0;
            split=separate.isChecked();
        }
        std::unique_ptr<Grid> grid;
        std::unique_ptr<Labels> labels;
        QString report;
        if(!reuse) {
            freshCloud(*source);
            QProgressDialog prep("汇总选区内的 10 厘米体素…","取消",0,100,parent);
            prep.setWindowTitle(Title);
            prep.setWindowModality(Qt::ApplicationModal);
            grid=std::make_unique<Grid>(*source,opts,&prep);
            labels=std::make_unique<Labels>(infer(*grid,opts,parent));
            report=QString("[SATv2] %1 点，%2 个非空体素，%3 棵树。%4")
                .arg(grid->points).arg(grid->size()).arg(labels->trees).arg(labels->stats);
            require(m_app->dbRootObject()->find(cloudId)==source,"原始点云已变动，请重新操作。");
        }
        std::unique_ptr<ccHObject> result;
        if(split) {
            QProgressDialog progress("按树号拆分点云，保留全部分割块…","取消",0,100,parent);
            progress.setWindowTitle(Title);
            progress.setWindowModality(Qt::ApplicationModal);
            auto parts=partition(*source,grid.get(),labels.get(),&progress);
            auto group=std::make_unique<ccHObject>(source->getName()+" · SATv2 分割块");
            group->setDisplay(source->getDisplay());
            for(auto& part:parts) {
                require(group->addChild(part.get()),"无法建立分割结果组。");
                part.release();
            }
            report+=QString(" 共 %1 个独立点云。").arg(parts.size());
            result=std::move(group);
        } else {
            CCCoreLib::ReferenceCloud selected(source);
            require(selected.reserve(grid->points),"可用内存不足。");
            for(unsigned i=0;i<source->size();++i)
                if(grid->inside(*source->getPoint(i)) && !selected.addPointIndex(i)) throw QString("内存不足。");
            auto cloud=subset(*source,selected);
            cloud->setName(source->getName()+" · SATv2");
            applyLabels(*cloud,*grid,*labels);
            displayIds(*cloud,palette(labels->trees));
            result=std::move(cloud);
        }
        auto* active=result.get();
        m_app->addToDB(result.release(),false,true,false,false);
        source->setEnabled(false);
        m_app->setSelectedInDB(source,false);
        m_app->setSelectedInDB(active,true);
        m_app->updateUI();
        m_app->redrawAll();
        dispToConsole(report);
        if(labels && !labels->trees)
            QMessageBox::information(parent,Title,"未找到树木。请检查单位、Z 轴方向、地面和分割范围。已保留全部未分配点。");
    } catch(const QString& e) {
        if(!e.isEmpty()) QMessageBox::warning(parent,Title,e);
    } catch(const std::bad_alloc&) {
        QMessageBox::warning(parent,Title,"系统可用内存不足，未能完成分割。请先缩小半径。");
    } catch(const std::exception& e) {
        QMessageBox::warning(parent,Title,message(e));
    }
    busy=false;
    onNewSelection(m_app->getSelectedEntities());
}
