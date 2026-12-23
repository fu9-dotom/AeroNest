#pragma once
#include <QRect>
#include <cmath>

namespace studio::motion {
// A damped step response, normalized over the first approach to the target.
// The outer edge may touch a work-area boundary, so it must never overshoot.
// Time is wall-clock based rather than an assumed number of display frames.
inline constexpr int durationMs=190;
inline qreal spring(qreal progress,bool opening){
    if(progress<=0.)return 0.;
    if(progress>=1.)return 1.;
    const double mass=opening?.90:.85;
    const double drag=(opening?29.:30.)/(2.*mass);
    const double omega=std::sqrt((opening?360.:380.)/mass-drag*drag);
    const auto response=[=](double t){
        return 1.-std::exp(-drag*t)*(std::cos(omega*t)+drag/omega*std::sin(omega*t));
    };
    constexpr double seconds=durationMs/1000.;
    return qBound(0.,response(progress*seconds)/response(seconds),1.);
}
inline qreal unfold(qreal progress){return spring(progress,true);}
inline qreal fold(qreal progress){return spring(progress,false);}
inline int duration(qreal distance){
    return qBound(65,qRound(durationMs*std::sqrt(qAbs(distance))),durationMs);
}
inline QRect between(const QRect& a,const QRect& b,qreal t){
    if(t<=0.)return a;
    if(t>=1.)return b;
    // Move the centre line, not the two edges independently. Round only once.
    const auto lerp=[t](qreal x,qreal y){return x+(y-x)*t;};
    const int w=qRound(lerp(a.width(),b.width()));
    const auto cx=lerp(a.left()+a.width()*.5,b.left()+b.width()*.5);
    return {qRound(cx-w*.5),qRound(lerp(a.top(),b.top())),w,qRound(lerp(a.height(),b.height()))};
}
} // namespace studio::motion
