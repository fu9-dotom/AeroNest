#pragma once
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPainter>
#include <QTextBoundaryFinder>
#include <QTextLayout>

// Scoped to card labels: neither the application font nor Windows fallback
// rules change. Keep the original face for Latin, digits, emoji and the memo.
namespace card_text {
enum class Style { Song, Original };

inline const QString& songFamily() {
    static const QString family=[] {
        for (const auto& f : {QStringLiteral("SimSun"),QStringLiteral("宋体"),
                             QStringLiteral("Noto Serif SC"),QStringLiteral("Source Han Serif SC")})
            if (QFontDatabase::hasFamily(f)) return f;
        return QString();
    }();
    return family;
}

inline QFont songFont(QFont base) {
    const auto& family=songFamily();
    if(!family.isEmpty()){
        base.setFamily(family);
        base.setHintingPreference(QFont::PreferNoHinting);
        base.setStyleStrategy(QFont::StyleStrategy(QFont::PreferOutline|QFont::PreferAntialias));
    }
    return base;
}

inline bool chinese(char32_t c) {
    return c>=0x2e80 && (QChar::script(c)==QChar::Script_Han ||
                          (c>=0x3000 && c<=0x303f) ||
                          (c>=0xff01 && c<=0xff65 && QChar::isPunct(c)));
}

// QTextLayout format offsets are UTF-16 offsets, not code-point indices.
// Homogeneous labels stay on the ordinary QPainter path, including multiline hints.
struct Faces {
    QFont base;
    QList<QTextLayout::FormatRange> spans;
    Faces(const QString& text,const QFont& font,Style style=Style::Song):base(font) {
        if(style==Style::Original || text.isEmpty())return;
        int start=-1;
        bool other=false;
        for(int i=0;i<text.size();) {
            const int at=i;
            char32_t cp=text.at(i++).unicode();
            if(QChar::isHighSurrogate(cp)&&i<text.size()&&text.at(i).isLowSurrogate())
                cp=QChar::surrogateToUcs4(text.at(at),text.at(i++));
            if(chinese(cp)) {if(start<0)start=at;continue;}
            if(!QChar::isSpace(cp))other=true;
            if(start>=0){spans.append({start,at-start,{}});start=-1;}
        }
        if(start==0){base=songFont(font);return;}
        if(start>=0)spans.append({start,int(text.size())-start,{}});
        if(spans.isEmpty())return;
        const auto song=songFont(font);
        if(!other){base=song;spans.clear();return;}
        QTextCharFormat format;format.setFont(song);
        for(auto& span:spans)span.format=format;
    }
    void apply(QTextLayout& layout) const {
        if(!spans.isEmpty())layout.setFormats(spans);
    }
    QTextLine singleLine(QTextLayout& layout) const {
        layout.setCacheEnabled(true);
        apply(layout);
        layout.beginLayout();
        auto line=layout.createLine();
        if(line.isValid())line.setNumColumns(int(layout.text().size()));
        layout.endLayout();
        return line;
    }
    qreal advance(const QString& text) const {
        if(spans.isEmpty())return QFontMetricsF(base).horizontalAdvance(text);
        QTextLayout layout(text,base);
        return singleLine(layout).horizontalAdvance();
    }
};

inline qreal advance(const QString& text,const QFont& font) {
    return Faces(text,font).advance(text);
}

inline QString elide(const QString& text,const QFont& font,Qt::TextElideMode mode,
                     qreal width,Style style=Style::Song) {
    const Faces faces(text,font,style);
    if(faces.spans.isEmpty())return QFontMetricsF(faces.base).elidedText(text,mode,width);
    if(faces.advance(text)<=width)return text;
    const QString mark=QStringLiteral("…");
    const QFontMetricsF metrics(font);
    if(metrics.horizontalAdvance(mark)>width)return {};
    // Usually the two Chinese faces have identical advances. Take Qt's
    // fast path, but verify the result in the actual mixed font.
    const auto quick=metrics.elidedText(text,mode,width);
    if(!quick.isEmpty()&&quick!=text&&advance(quick,font)<=width)return quick;
    // Mixed filenames: use the measured runs and only cut at a grapheme
    // boundary. Retain both ends for the file list and the prefix in the rail.
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme,text);
    QList<int> edges{0};
    for(int i=finder.toNextBoundary();i>=0;i=finder.toNextBoundary())edges.append(i);
    int low=0,high=int(edges.size())-1;
    QString best=mark;
    while(high-low>1) {
        const int count=(low+high)/2;
        const int tail=mode==Qt::ElideMiddle?(count+1)/2:0;
        const auto candidate=text.left(edges[count-tail])+mark+text.mid(edges[edges.size()-1-tail]);
        if(advance(candidate,font)<=width){low=count;best=candidate;}
        else high=count;
    }
    return best;
}

// The same layout draws both passes, so a mixed string uses one baseline
// and the shadow follows precisely the same glyphs.
inline void paint(QPainter& p,const QRectF& box,int align,const QString& text,
                  const QColor& color,Style style) {
    if(text.isEmpty()||box.isEmpty())return;
    const Faces faces(text,p.font(),style);
    p.save();
    p.setClipRect(box.adjusted(-.5,-.5,.5,.5),Qt::IntersectClip);
    const auto under=color.lightness()<128?QColor(255,255,255,105):QColor(12,23,37,130);
    if(faces.spans.isEmpty()){
        p.setFont(faces.base);
        p.setPen(under);p.drawText(box.translated(0,.75),align,text);
        p.setPen(color);p.drawText(box,align,text);
    }else{
        QTextLayout layout(text,faces.base,p.device());
        const auto line=faces.singleLine(layout);
        if(line.isValid()){
            qreal x=box.left();
            if(align&Qt::AlignHCenter)x=box.center().x()-line.horizontalAdvance()*.5;
            else if(align&Qt::AlignRight)x=box.right()-line.horizontalAdvance();
            const auto at=QPointF(x,box.center().y()-line.height()*.5);
            p.setPen(under);line.draw(&p,at+QPointF(0,.75));
            p.setPen(color);line.draw(&p,at);
        }
    }
    p.restore();
}
} // namespace card_text
