// Test the exact clipping, extraction and stream code against the installed CC libraries.
#include "Plugin.cpp"
#include <QApplication>
#include <QFile>
#include <cstdio>

static void check(bool ok, const char* description) {
    if (!ok) throw QString("FAILED: ") + description;
}

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    try {
        ccPointCloud original("sample");
        check(original.reserveThePointsTable(6), "allocate");
        original.setGlobalShift(CCVector3d(-2000.0, -1000.0, 0.0));
        original.setGlobalScale(0.5);
        // Deliberately interleave the other tree's points with target points.
        for (auto p : {CCVector3(99,0,0), CCVector3(0,0,0), CCVector3(75,0,1),
                       CCVector3(0,0,2), CCVector3(0,0,15), CCVector3(0.75f,0,15)})
            original.addPoint(p);
        Options options;
        options.pick = 3;
        options.radius = 1.5;
        Grid grid(original, options);
        check(grid.points==4 && grid.size()==4, "cylinder including boundary");
        QByteArray packet("SAT2");
        auto append = [&](const auto& value) {
            packet.append(reinterpret_cast<const char*>(&value),sizeof(value));
        };
        for (quint32 i : {4,2,0,2,2,1}) append(i);
        for (quint8 i : {0,1,2,1}) append(i);
        for (float x : {0.f,0.61f,0.87f}) append(x);
        bool rejected=false;
        try {Labels bad(packet.left(packet.size()-1),4);} catch(const QString&) {rejected=true;}
        check(rejected && original.getNumberOfScalarFields()==0, "truncated reply");
        Labels labels(packet,grid.size());
        auto parts=partition(original,&grid,&labels);
        check(parts.size()==3 && parts[0]->size()==1 && parts[1]->size()==1, "zero, 1 and 2");
        check(parts[0]->getGlobalScale()==0.5 && parts[1]->getGlobalShift().x==-2000, "shift/scale");
        check(parts[2]->size()==2 && parts[2]->getPoint(1)->z==15 && original.size()==6 &&
              original.getNumberOfScalarFields()==0, "partition without changing input");
        check(parts[2]->getScalarField(parts[2]->getScalarFieldIndexByName(Semantic))->getValue(1)==2,
              "keep semantic class");
        auto color=[](const Cloud& c) {return *c->getCurrentDisplayedScalarField()->getValueColor(0);};
        auto a=color(parts[1]), b=color(parts[2]);
        check(a.r!=b.r || a.g!=b.g || a.b!=b.b,"unique visible color per tree");
        auto again=partition(*parts[2]);
        check(again.size()==1 && again[0]->size()==2,"split existing labels");
        std::puts("PASS crop, IDs, global shift/scale, malformed reply, zero, colors, split + reuse");
        if(argc>1) {
            QFile f(QString::fromLocal8Bit(argv[1]));
            check(f.open(QIODevice::ReadOnly),"open sample xyz");
            const QByteArray raw=f.readAll();
            int count=raw.size()/12;
            ccPointCloud sample("test");
            check(count>0 && sample.reserveThePointsTable(count),"allocate sample");
            for(int i=0;i<count;++i) {
                float p[3];
                std::memcpy(p,raw.constData()+12*i,12);
                sample.addPoint(CCVector3(p[0],p[1],p[2]));
            }
            Options o;
            if(argc>2 && QString(argv[2])=="stress") {
                struct Repeat {
                    ccPointCloud& sample;
                    unsigned size() const {return 200000000;}
                    double getGlobalScale() const {return 1.;}
                    const CCVector3* getPoint(unsigned i) const {return sample.getPoint(i%sample.size());}
                } repeat{sample};
                Grid big(repeat,o);
                quint64 sum=0;
                for(unsigned j=0;j<big.size();++j) sum+=big.count(j);
                check(sum==repeat.size(),"stress count");
                std::printf("PASS streamed synthetic %llu points, %u occupied voxels\n",sum,big.size());
                auto lab=infer(big,o,nullptr);
                std::vector<quint64> totals(lab.trees+1,0);
                for(unsigned i=0;i<repeat.size();++i)
                    ++totals.at(lab.id(big.at(*repeat.getPoint(i))));
                quint64 expanded=0;
                for(auto n:totals) expanded+=n;
                check(expanded==repeat.size() && lab.trees>0,"GPU labels for repeated points");
                std::printf("PASS synthetic expansion %llu points, %u trees, %llu unassigned\n",
                            expanded,lab.trees,totals[0]);
                std::printf("%s\n",qPrintable(lab.stats));
            } else if(argc>2) {
                o.pick=QString::fromLocal8Bit(argv[2]).toInt();
                o.radius=8;
                Grid roi(sample,o);
                check(roi.points<sample.size(), "finite radius");
                auto lab=infer(roi,o,nullptr);
                auto clouds=partition(sample,&roi,&lab);
                unsigned hits=0, trees=0;
                for(const auto& cloud:clouds) {
                    auto sf=cloud->getCurrentDisplayedScalarField();
                    if(sf->getValue(0)>0) ++trees;
                    for(unsigned i=0;i<cloud->size();++i) {
                        const auto& p=*cloud->getPoint(i);
                        check(roi.inside(p) && sf->getValue(i)==lab.id(roi.at(p)) &&
                              sf->getValue(i)==sf->getValue(0),"all points have the correct ID");
                    }
                    hits+=cloud->size();
                }
                check(hits==roi.points && trees==lab.trees,"coverage");
                std::printf("PASS GPU run: %d input, %u cropped, %u trees, %zu blocks\n",
                            count,hits,trees,clouds.size());
            } else {
                Grid full(sample,o);
                QFile dump("grid.bin");
                check(dump.open(QIODevice::WriteOnly|QIODevice::NewOnly),"new test grid");
                for(unsigned j=0;j<full.size();++j) {
                    auto rec=full.record(j);
                    check(dump.write(reinterpret_cast<const char*>(&rec),sizeof(rec))==sizeof(rec),"grid write");
                }
                std::printf("PASS %u points, %u voxels\n",full.points,full.size());
            }
        }
        return 0;
    } catch (const QString& e) { std::fprintf(stderr,"%s\n",qPrintable(e)); return 1; }
      catch (const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); return 1; }
}
