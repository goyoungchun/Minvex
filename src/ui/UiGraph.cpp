#include "UiPaint.h"
#include <charconv>
#include <cstring>

namespace lv::detail {
namespace {
std::string Number(double value,std::optional<unsigned> decimals={}) {
    char buffer[32];
    if (decimals) {
        const auto [end,error]=std::to_chars(buffer,buffer+sizeof(buffer),value,std::chars_format::fixed,int(*decimals));
        if (error==std::errc{}&&end-buffer<=12) return {buffer,end};
    }
    const auto result=std::to_chars(buffer,buffer+sizeof(buffer),value,std::chars_format::general,5);
    return {buffer,result.ptr};
}

// Scale before subtracting if the two endpoints span more than DBL_MAX.
double Fraction(double value,double low,double high) {
    if (low==high) return .5;
    const double span=high-low;
    if (std::isfinite(span)) return (value-low)/span;
    return (value*.5-low*.5)/(high*.5-low*.5);
}

struct Point { float X,Y; };

// Weighted harmonic mean of adjacent secants for irregularly spaced samples.
// A plateau or reversal gets a horizontal tangent, keeping each span monotone.
float Tangent(Point a,Point b,Point c) {
    const float left=b.X-a.X,right=c.X-b.X;
    if (left<=0||right<=0) return 0; // Distinct times can map to one pixel coordinate.
    const float before=(b.Y-a.Y)/left,after=(c.Y-b.Y)/right;
    if (before*after<=0) return 0;
    const float w1=left+2*right,w2=2*left+right;
    return (w1+w2)/(w1/before+w2/after);
}

// Cubic Bezier with linear X. Subdivide only while the control points
// deviate from the chord by more than a quarter of a physical pixel.
template<class Draw>
void Curve(Point a,float y1,float y2,Point b,const Draw& draw) {
    if (b.X-a.X<=1 || (std::abs(y1-std::lerp(a.Y,b.Y,1.f/3))<=.25f &&
                       std::abs(y2-std::lerp(a.Y,b.Y,2.f/3))<=.25f)) {
        draw(a,b);
        return;
    }
    const float p=(a.Y+y1)*.5f,q=(y1+y2)*.5f,r=(y2+b.Y)*.5f;
    const float left=(p+q)*.5f,right=(q+r)*.5f;
    const Point middle{(a.X+b.X)*.5f,(left+right)*.5f};
    Curve(a,p,left,middle,draw);
    Curve(middle,right,r,b,draw);
}

struct GraphView {
    const UiGraph& Graph;
    std::deque<UiGraphSample>::const_iterator First;
    double Low=0,High=0;
    int VisibleOverlays=0,BarCount=0;

    explicit GraphView(const UiGraph& graph):Graph(graph) {
        const auto& samples=graph.Samples;
        const auto& options=graph.Options;
        First=std::partition_point(samples.begin(),samples.end(),[&](const auto& row) {
            return samples.back().Time-row.Time>options.WindowSeconds;
        });
        if (!samples.empty()) Low=High=samples.back().Values[0];
        const auto include=[&](double v) {Low=std::min(Low,v);High=std::max(High,v);};
        for (std::size_t i=0;i<=options.Overlays.size();++i) {
            if (i&&!options.Overlays[i-1].Visible) continue;
            if (i) ++VisibleOverlays;
            if ((i?options.Overlays[i-1].Kind:options.Kind)==UiGraphKind::Bars) ++BarCount;
            if (!options.YRange) {
                for (auto it=First;it!=samples.end();++it) include(it->Values[i]);
            }
        }
        if (options.YRange) {
            Low=options.YRange->Minimum;
            High=options.YRange->Maximum;
        } else if (!samples.empty()) {
            if (BarCount) include(options.BarBaseline);
            if (options.Reference) include(options.Reference->Value);
        }
    }
};

struct Axes {
    const GraphView& View;
    float Left,Right,Top,Bottom;
    float X(double time) const {
        const double age=View.Graph.Samples.back().Time-time;
        return std::lerp(Right,Left,float(age/View.Graph.Options.WindowSeconds));
    }
    float Y(double value) const {
        return std::lerp(Bottom,Top,float(Fraction(std::clamp(value,View.Low,View.High),View.Low,View.High)));
    }
};

struct Plot {
    int Width,Height;
    std::vector<std::uint8_t> Pixels;

    std::uint8_t* Pixel(int x,int y) {return Pixels.data()+(y*Width+x)*4;}

    // Visit a narrow strip along the major axis, even for steep segments.
    // A zero-length segment paints an isolated sample as a round point.
    void Stroke(Point a,Point b,float radius,const UiColor& color) {
        const bool vertical=std::abs(b.Y-a.Y)>std::abs(b.X-a.X);
        if (vertical) {std::swap(a.X,a.Y);std::swap(b.X,b.Y);}
        if (a.X>b.X) std::swap(a,b);
        const float dx=b.X-a.X,dy=b.Y-a.Y,length2=dx*dx+dy*dy;
        const float fringe=radius+.5f;
        const int end=std::min(vertical?Height:Width,int(std::ceil(b.X+fringe)));
        for (int x=std::max(0,int(a.X-fringe));x<end;++x) {
            const float u=x+.5f-a.X;
            const float center=a.Y+(dx>0?std::clamp(u/dx,0.f,1.f)*dy:0);
            const int bottom=std::min(vertical?Width:Height,int(std::ceil(center+2*fringe)));
            for (int y=std::max(0,int(center-2*fringe));y<bottom;++y) {
                const float v=y+.5f-a.Y;
                const float t=length2>0?std::clamp((u*dx+v*dy)/length2,0.f,1.f):0;
                const float ex=u-t*dx,ey=v-t*dy;
                const float coverage=fringe-std::sqrt(ex*ex+ey*ey);
                if (coverage>0) Blend(vertical?Pixel(y,x):Pixel(x,y),color,std::min(1.f,coverage));
            }
        }
    }
    void Bar(float left,float right,float top,float bottom,const UiColor& color) {
        for (int y=int(top);y<int(std::ceil(bottom));++y) {
            const float dy=std::min(y+1.f,bottom)-std::max(float(y),top);
            for (int x=int(left);x<int(std::ceil(right));++x) {
                const float dx=std::min(x+1.f,right)-std::max(float(x),left);
                Blend(Pixel(x,y),color,dx*dy);
            }
        }
    }
    Point Bars(const Axes& axes,std::size_t channel,int slot,float scale,const UiColor& color) {
        const auto& graph=axes.View.Graph;
        const int count=axes.View.BarCount;
        const float baseline=axes.Y(graph.Options.BarBaseline);
        const float spacing=(3*count+1)*scale;
        // For dense input keep both extrema in each group instead of overdrawing
        // a solid block of bars. All bar channels use the same time groups.
        float previous=axes.Left-graph.Options.BarWidth*count*scale*2;
        auto it=axes.View.First;
        Point last{};
        while (it!=graph.Samples.end()) {
            const float x=axes.X(it->Time);
            float top=baseline,bottom=baseline;
            do {
                const float y=axes.Y(it->Values[channel]);
                last.Y=y;
                top=std::min(top,y);
                bottom=std::max(bottom,y);
                ++it;
            } while (it!=graph.Samples.end()&&axes.X(it->Time)-x<spacing);
            const float next=it==graph.Samples.end()?x+(x-previous):axes.X(it->Time);
            const float width=std::min(graph.Options.BarWidth*scale,.8f*std::min(x-previous,next-x)/count);
            const float group=std::min(axes.Right-axes.Left,width*count);
            const float origin=std::max(axes.Left,std::min(x-group*.5f,axes.Right-group));
            const float start=origin+slot*group/count;
            const float end=std::min(axes.Right,start+group/count*(count==1?1.f:.9f));
            Bar(start,end,top,bottom,color);
            last.X=(start+end)*.5f;
            if (graph.Options.MarkerRadius>0) Stroke(last,last,graph.Options.MarkerRadius*scale,color);
            previous=x;
        }
        return last;
    }
    void Area(Point a,Point b,const Axes& axes,const UiColor& color,float opacity) {
        for (int x=int(a.X+.5f);x<int(b.X+.5f);++x) {
            const float t=std::clamp((x+.5f-a.X)/(b.X-a.X),0.f,1.f);
            const float start=std::lerp(a.Y,b.Y,t);
            for (int y=int(start+.5f);y<int(axes.Bottom);++y)
                Blend(Pixel(x,y),color,opacity*(axes.Bottom-y)/(axes.Bottom-axes.Top));
        }
    }
    Point Series(const Axes& axes,std::size_t channel,UiGraphKind kind,UiColor color,float scale,int& barSlot) {
        const auto& graph=axes.View.Graph;
        const auto& options=graph.Options;
        if (graph.Samples.empty()) return {};
        const float radius=options.LineWidth*scale*.5f;
        const float marker=(options.MarkerRadius>0?options.MarkerRadius:kind==UiGraphKind::Points?3.f:0.f)*scale;
        if (kind==UiGraphKind::Bars) return Bars(axes,channel,barSlot++,scale,color);
        const bool curved=(kind==UiGraphKind::Curve||kind==UiGraphKind::CurveArea)&&options.CurveStrength>0;
        const bool filled=kind==UiGraphKind::Area||kind==UiGraphKind::CurveArea;
        const auto project=[&](const UiGraphSample& row) {
            return Point{axes.X(row.Time),axes.Y(row.Values[channel])};
        };
        const auto draw=[&](Point a,Point b) {
            if (filled) Area(a,b,axes,color,options.FillOpacity);
            Stroke(a,b,radius,color);
        };
        Point previous{};
        for (auto it=axes.View.First;it!=graph.Samples.end();++it) {
            const Point point=project(*it);
            if (kind!=UiGraphKind::Points) {
                if (it==axes.View.First||it->BreakBefore) {
                    if (!marker) Stroke(point,point,std::max(radius,1.8f*scale),color);
                } else if (kind==UiGraphKind::Step) {
                    const Point corner{point.X,previous.Y};
                    Stroke(previous,corner,radius,color);
                    Stroke(corner,point,radius,color);
                } else if (curved&&point.X-previous.X>1) {
                    // At window edges and gaps use the local secant. An isolated
                    // pair is a straight line and no tangent crosses a break.
                    const float dx=point.X-previous.X,dy=point.Y-previous.Y;
                    float start=dy,end=dy;
                    if (it-1!=axes.View.First&&!it[-1].BreakBefore)
                        start=dx*Tangent(project(it[-2]),previous,point);
                    if (it+1!=graph.Samples.end()&&!it[1].BreakBefore)
                        end=dx*Tangent(previous,point,project(it[1]));
                    Curve(previous,previous.Y+std::lerp(dy,start,options.CurveStrength)/3,
                          point.Y-std::lerp(dy,end,options.CurveStrength)/3,point,draw);
                } else {
                    draw(previous,point);
                }
            }
            if (marker>0) Stroke(point,point,marker,color);
            previous=point;
        }
        return previous;
    }
};
} // namespace

std::vector<std::uint8_t> RasterGraph(const UiGraph& graph,int width,int height,float scale,
                                     UiColor text,NativeTextContextSlot* context) {
    Plot plot{width,height,std::vector<std::uint8_t>(std::size_t(width)*height*4)};
    const auto& options=graph.Options;
    const auto& samples=graph.Samples;
    const GraphView view(graph);
    const float w=width/scale,h=height/scale;
    const bool labels=options.ShowLabels&&w>=240&&h>=120;
    const float inset=std::min({std::max(5.f,options.MarkerRadius),w*.2f,h*.2f});
    const float left=(labels?68.f:inset)*scale,right=(w-(labels?16.f:inset))*scale;
    const float top=(labels?(view.VisibleOverlays?65.f:47.f):inset)*scale,bottom=(h-(labels?30.f:inset))*scale;
    const Axes axes{view,left,right,top,bottom};
    const bool hasAxis=!samples.empty()||options.YRange.has_value();
    const bool showReference=hasAxis&&options.Reference&&options.Reference->Value>=view.Low&&options.Reference->Value<=view.High;
    if (labels) {
        // Disjoint rectangles keep long titles and units out of the plot.
        auto label=[&](std::string value,float x,float y,float span,float size,UiAlign align,UiColor color) {
            if (value.empty()) return;
            const int x0=int(std::round(x*scale)),y0=int(std::round(y*scale));
            const int tw=std::min(width-x0,int(std::round(span*scale)));
            const int th=std::min(height-y0,int(std::round((size+6)*scale)));
            UiElement e;
            e.Layout={0,0,tw/scale,th/scale};
            e.Text=std::move(value);
            e.Typography.Padding.fill(0);
            e.Typography.Horizontal=align;
            e.Typography.Size=size;
            e.Typography.Weight=size>12?600:400;
            e.Typography.Wrap=false;
            const auto pixels=NativeText(e,{},tw,th,scale,color,context);
            for (int row=0;row<th;++row)
                std::memcpy(plot.Pixel(x0,y0+row),pixels.data()+row*tw*4,tw*4);
        };
        label(options.Title,14,8,w*.5f-16,15,UiAlign::Start,text);
        auto current=samples.empty()?std::string("--"):Number(samples.back().Values[0],options.Decimals);
        if (!options.Unit.empty()) current+=" "+options.Unit;
        label(current,w*.5f,7,w*.5f-14,17,UiAlign::End,options.Line);
        if (view.VisibleOverlays) {
            const float span=(w-28)/view.VisibleOverlays;
            float x=14;
            for (std::size_t i=0;i<options.Overlays.size();++i) {
                const auto& overlay=options.Overlays[i];
                if (!overlay.Visible) continue;
                auto legend=overlay.Name;
                if (!samples.empty()) legend+="   "+Number(samples.back().Values[i+1],options.Decimals);
                plot.Stroke({(x+3)*scale,43*scale},{(x+3)*scale,43*scale},3*scale,overlay.Color);
                label(legend,x+12,34,span-16,12,UiAlign::Start,overlay.Color);
                x+=span;
            }
        }
        auto muted=text;
        muted[3]*=.73f;
        label("-"+Number(options.WindowSeconds)+" s",68,h-24,(w-84)*.5f,12,UiAlign::Start,muted);
        label("0 s",(w+52)*.5f,h-24,(w-84)*.5f,12,UiAlign::End,muted);
        if (hasAxis) {
            label(Number(view.High,options.Decimals),4,axes.Y(view.High)/scale-9,55,12,UiAlign::End,muted);
            if (view.Low!=view.High) label(Number(view.Low,options.Decimals),4,bottom/scale-9,55,12,UiAlign::End,muted);
            if (showReference) {
                const float y=axes.Y(options.Reference->Value);
                if (y-top>=19*scale&&bottom-y>=19*scale)
                    label(Number(options.Reference->Value,options.Decimals),4,y/scale-9,55,12,UiAlign::End,options.Reference->Color);
            }
        }
    }
    auto grid=options.GridColor.value_or(text);
    if (!options.GridColor) grid[3]*=.17f;
    for (int i=0;options.ShowGrid&&i<=4;++i) {
        const float x=std::lerp(left,right,i*.25f);
        plot.Stroke({x,top},{x,bottom},scale*.4f,grid);
        if (i%2==0) {
            const float y=std::lerp(top,bottom,i*.25f);
            plot.Stroke({left,y},{right,y},scale*.4f,grid);
        }
    }
    int barSlot=0;
    std::array<Point,MaxUiGraphSeries> latest{};
    latest[0]=plot.Series(axes,0,options.Kind,options.Line,scale,barSlot);
    for (std::size_t i=0;i<options.Overlays.size();++i) {
        const auto& overlay=options.Overlays[i];
        if (overlay.Visible) latest[i+1]=plot.Series(axes,i+1,overlay.Kind,overlay.Color,scale,barSlot);
    }
    if (showReference) {
        const float y=axes.Y(options.Reference->Value);
        for (float x=left;x<right;x+=10*scale)
            plot.Stroke({x,y},{std::min(right,x+5*scale),y},.7f*scale,options.Reference->Color);
    }
    if (options.ShowLatest&&!samples.empty()) {
        const float radius=std::max(4.f,options.MarkerRadius)*scale;
        for (std::size_t i=0;i<options.Overlays.size();++i) {
            const auto& overlay=options.Overlays[i];
            if (overlay.Visible) plot.Stroke(latest[i+1],latest[i+1],radius,overlay.Color);
        }
        plot.Stroke(latest[0],latest[0],radius,options.Line);
        text[3]*=options.Line[3];
        plot.Stroke(latest[0],latest[0],1.7f*scale,text);
    }
    return std::move(plot.Pixels);
}
} // namespace lv::detail
