#pragma once
#include "SessionCatalog.hpp"
#include <array>

namespace studio::rail {
// Input includes cache reads and writes. Reasoning is already in output.
struct Units {
    qint64 input=0,output=0,cached=0,write5=0,write60=0;
    bool valid()const;
    qint64 total()const{return input+output;}
};
std::optional<double> estimateUsd(QString model,const Units& n);
struct Spend {
    qint64 tokens=0,cached=0,chargedTokens=0;
    double dollars=0;
    void add(const Units&,std::optional<double>);
};
enum Period: int { Day, Week, Month, Hour, Periods };
struct Breakdown {
    Spend total;
    QHash<QString,Spend> models,projects;
};
struct Usage {
    std::array<Breakdown,Periods> periods;
    Row quota;
    qint64 at=0,bytes=0;
    int files=0,partial=0;
};
Row freshLimits(Row r,qint64 now);

// Worker only; never writes an index or keeps raw log lines. A new request may
// outlive a dialog; the calling worker owns a shared reference during the scan.
class UsageCache final {
public:
    UsageCache();
    ~UsageCache();
    Usage scan(const QString& providers,qint64 now,const std::atomic_bool& stop,
               std::atomic_int* filesCompleted=nullptr);
private:
    struct Store;
    std::unique_ptr<Store> store_;
};
} // namespace studio::rail
