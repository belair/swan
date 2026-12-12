#include "argon/ui.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <cstdint>
#include <memory>
#include <iterator>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {
struct View {
    argon_ui_handle id{};
    int kind{ARGON_UI_VIEW};
    std::vector<argon_ui_handle> children;
    std::vector<argon_ui_handle> navigationPages;
    std::string text;
    std::string placeholder;
    std::string accessibilityLabel, accessibilityHint, accessibilityRole;
    int64_t image{};
    uint32_t background{};
    uint32_t gradientEnd{0xff000000u};
    uint32_t foreground{0xff202020u};
    float fontSize{16.0f};
    float padding[4]{};
    float spacing{};
    float requestedWidth{-1.0f}, requestedHeight{-1.0f};
    float flex{1.0f};
    bool visible{true};
    int64_t action{};
    float x{}, y{}, width{}, height{};
    float scrollY{}, contentHeight{};
    int64_t gridColumns{2};
    float strokeWidth{2.0f};
    std::vector<float> pathPoints;
    float value{}, minimum{}, maximum{1.0f};
    bool toggled{};
    argon_ui_handle state{};
    argon_ui_handle textState{};
};
struct Context {
    argon_ui_handle next{1};
    argon_ui_handle nextState{1};
    argon_ui_handle nextTextState{1};
    argon_ui_handle root{};
    argon_ui_handle sheet{};
    std::unordered_map<argon_ui_handle, View> views;
    std::unordered_map<argon_ui_handle, double> states;
    std::unordered_map<argon_ui_handle, std::string> textStates;
    std::vector<argon_ui_command> commands;
    argon_ui_frame frame{};
    std::deque<std::string> commandText;
    argon_ui_handle focused{};
    argon_ui_handle pressed{};
    bool pointerActive{};
};
std::unordered_map<argon_ui_handle, std::unique_ptr<Context>> contexts;
argon_ui_handle nextContext{1};

Context *get(argon_ui_handle id) {
    auto it = contexts.find(id);
    return it == contexts.end() ? nullptr : it->second.get();
}
View *view(Context *c, argon_ui_handle id) {
    if (!c) return nullptr;
    auto it = c->views.find(id);
    return it == c->views.end() ? nullptr : &it->second;
}
float clampSize(float value) { return std::isfinite(value) ? std::max(0.0f, value) : 0.0f; }

float intrinsicMain(const View &v, bool horizontal) {
    if (horizontal) {
        if (v.kind==ARGON_UI_TEXT) return std::max(8.0f,static_cast<float>(v.text.size())*v.fontSize*0.55f);
        if (v.kind==ARGON_UI_BUTTON) return std::max(64.0f,static_cast<float>(v.text.size())*v.fontSize*0.58f+28.0f);
        if (v.kind==ARGON_UI_TEXT_FIELD) return 180.0f;
        if (v.kind==ARGON_UI_TOGGLE) return 52.0f;
        if (v.kind==ARGON_UI_SLIDER) return 140.0f;
        if (v.kind==ARGON_UI_IMAGE || v.kind==ARGON_UI_CIRCLE) return 64.0f;
        return 0.0f;
    }
    if (v.kind==ARGON_UI_TEXT) return std::max(20.0f,v.fontSize*1.5f);
    if (v.kind==ARGON_UI_BUTTON || v.kind==ARGON_UI_TEXT_FIELD) return 40.0f;
    if (v.kind==ARGON_UI_TOGGLE || v.kind==ARGON_UI_SLIDER) return 32.0f;
    if (v.kind==ARGON_UI_IMAGE) return 64.0f;
    return 0.0f;
}
void measureAndLayout(Context *c, View &v, float x, float y, float width, float height) {
    v.x=x; v.y=y; v.width=clampSize(width); v.height=clampSize(height);
    if (v.children.empty()) { v.contentHeight=0.0f; return; }
    const bool horizontal=v.kind==ARGON_UI_HSTACK, scrolling=v.kind==ARGON_UI_SCROLL_VIEW;
    const bool grid=v.kind==ARGON_UI_GRID;
    const float ix=x+v.padding[3], iy=y+v.padding[0];
    const float iw=std::max(0.0f,width-v.padding[1]-v.padding[3]);
    const float ih=std::max(0.0f,height-v.padding[0]-v.padding[2]);
    float fixed=0.0f, flexTotal=0.0f; size_t count=0;
    for(auto id:v.children) {
        View *ch=view(c,id); if(!ch || !ch->visible) continue; ++count;
        const float requested=horizontal?ch->requestedWidth:ch->requestedHeight;
        if(requested>=0.0f) fixed+=requested;
        else if(!scrolling && ch->flex>0.0f) flexTotal+=ch->flex;
        else fixed+=intrinsicMain(*ch,horizontal);
    }
    if(grid) {
        const int64_t columns=std::max<int64_t>(1,v.gridColumns);
        const size_t rows=(count+static_cast<size_t>(columns)-1)/static_cast<size_t>(columns);
        const float cellWidth=std::max(0.0f,(iw-v.spacing*static_cast<float>(columns-1))/static_cast<float>(columns));
        const float rowHeight=rows?std::max(0.0f,(ih-v.spacing*static_cast<float>(rows-1))/static_cast<float>(rows)):0.0f;
        size_t index=0;
        for(auto id:v.children) {
            View *ch=view(c,id); if(!ch || !ch->visible) continue;
            const size_t col=index%static_cast<size_t>(columns), row=index/static_cast<size_t>(columns);
            const float cw=ch->requestedWidth>=0.0f?ch->requestedWidth:cellWidth;
            const float hh=ch->requestedHeight>=0.0f?ch->requestedHeight:rowHeight;
            measureAndLayout(c,*ch,ix+static_cast<float>(col)*(cellWidth+v.spacing),
                             iy+static_cast<float>(row)*(rowHeight+v.spacing),cw,hh);
            ++index;
        }
        v.contentHeight=rows?rowHeight*static_cast<float>(rows)+v.spacing*static_cast<float>(rows-1):0.0f;
        return;
    }
    const float available=(horizontal?iw:ih)-v.spacing*static_cast<float>(count?count-1:0);
    const float flexible=std::max(0.0f,available-fixed);
    float cursor=(horizontal?ix:iy)-(scrolling?v.scrollY:0.0f), content=0.0f;
    for(auto id:v.children) {
        View *ch=view(c,id); if(!ch || !ch->visible) continue;
        const float requested=horizontal?ch->requestedWidth:ch->requestedHeight;
        const float intrinsic=intrinsicMain(*ch,horizontal);
        const float main=requested>=0.0f?requested:
            ((!scrolling && ch->flex>0.0f && flexTotal>0.0f)?flexible*ch->flex/flexTotal:intrinsic);
        float cw=horizontal?main:iw, hh=horizontal?ih:main;
        if(ch->requestedWidth>=0.0f) cw=ch->requestedWidth;
        if(ch->requestedHeight>=0.0f) hh=ch->requestedHeight;
        measureAndLayout(c,*ch,horizontal?cursor:ix,horizontal?iy:cursor,cw,hh);
        cursor+=main+v.spacing; content+=main+v.spacing;
    }
    v.contentHeight=scrolling?std::max(0.0f,content-(count?v.spacing:0.0f)):0.0f;
    if(scrolling) v.scrollY=std::max(0.0f,std::min(v.scrollY,std::max(0.0f,v.contentHeight-ih)));
}
void append(Context *c, const View &v, int kind, uint32_t color, float clipX, float clipY, float clipW, float clipH, const std::string *text=nullptr, int64_t image=0, uint32_t secondaryColor=0) {
    argon_ui_command cmd{};
    cmd.kind=kind; cmd.view=v.id; cmd.x=v.x; cmd.y=v.y; cmd.width=v.width; cmd.height=v.height;
    cmd.color=color; cmd.font_size=v.fontSize; cmd.image_id=image; cmd.secondary_color=secondaryColor;
    cmd.clip_x=clipX; cmd.clip_y=clipY; cmd.clip_width=clipW; cmd.clip_height=clipH;
    if (text) {
        c->commandText.push_back(*text);
        cmd.text=c->commandText.back().c_str();
    }
    c->commands.push_back(cmd);
}
void render(Context *c, const View &v, float clipX, float clipY, float clipW, float clipH) {
    if(!v.visible) return;
    if(v.kind==ARGON_UI_LINEAR_GRADIENT) append(c,v,ARGON_UI_DRAW_LINEAR_GRADIENT,v.background,clipX,clipY,clipW,clipH,nullptr,0,v.gradientEnd);
    else if(v.kind==ARGON_UI_PATH) {
        for(size_t i=2;i<v.pathPoints.size();i+=2) {
            append(c,v,ARGON_UI_DRAW_LINE,v.foreground,clipX,clipY,clipW,clipH);
            auto &line=c->commands.back();
            line.x=v.x+v.pathPoints[i-2]; line.y=v.y+v.pathPoints[i-1];
            line.width=v.x+v.pathPoints[i]; line.height=v.y+v.pathPoints[i+1];
            line.font_size=v.strokeWidth;
        }
    }
    else if(v.kind==ARGON_UI_CIRCLE) append(c,v,ARGON_UI_DRAW_CIRCLE,v.background,clipX,clipY,clipW,clipH);
    else if(v.background) append(c,v,ARGON_UI_DRAW_RECT,v.background,clipX,clipY,clipW,clipH);
    if(v.kind==ARGON_UI_TEXT || v.kind==ARGON_UI_BUTTON || v.kind==ARGON_UI_TEXT_FIELD) {
        const std::string &shown=(v.kind==ARGON_UI_TEXT_FIELD && v.text.empty())?v.placeholder:v.text;
        if(!shown.empty()) append(c,v,ARGON_UI_DRAW_TEXT,v.foreground,clipX,clipY,clipW,clipH,&shown);
    } else if(v.kind==ARGON_UI_IMAGE && v.image) append(c,v,ARGON_UI_DRAW_IMAGE,0,clipX,clipY,clipW,clipH,nullptr,v.image);
    else if(v.kind==ARGON_UI_TOGGLE) {
        append(c,v,ARGON_UI_DRAW_RECT,v.toggled?0xff2d9d68u:0xff777777u,clipX,clipY,clipW,clipH);
        if(!v.text.empty()) append(c,v,ARGON_UI_DRAW_TEXT,v.foreground,clipX,clipY,clipW,clipH,&v.text);
    } else if(v.kind==ARGON_UI_SLIDER) append(c,v,ARGON_UI_DRAW_RECT,0xff777777u,clipX,clipY,clipW,clipH);
    float cx=clipX,cy=clipY,cw=clipW,ch=clipH;
    if(v.kind==ARGON_UI_SCROLL_VIEW) {
        const float x1=std::max(clipX,v.x),y1=std::max(clipY,v.y);
        const float x2=std::min(clipX+clipW,v.x+v.width),y2=std::min(clipY+clipH,v.y+v.height);
        cx=x1;cy=y1;cw=std::max(0.0f,x2-x1);ch=std::max(0.0f,y2-y1);
    }
    for(auto id:v.children) { auto *child=view(c,id); if(child) render(c,*child,cx,cy,cw,ch); }
    if (c->focused==v.id && v.width>0.0f && v.height>0.0f) {
        const uint32_t focusColor=0xff1687ffu;
        const float x1=v.x, y1=v.y, x2=v.x+v.width, y2=v.y+v.height;
        auto edge=[&](float ax,float ay,float bx,float by) {
            append(c,v,ARGON_UI_DRAW_LINE,focusColor,clipX,clipY,clipW,clipH);
            auto &line=c->commands.back();
            line.x=ax; line.y=ay; line.width=bx; line.height=by; line.font_size=2.0f;
        };
        edge(x1,y1,x2,y1); edge(x2,y1,x2,y2);
        edge(x2,y2,x1,y2); edge(x1,y2,x1,y1);
    }
}
void collectFocusable(Context *c, View &v, std::vector<argon_ui_handle> &out) {
    if (!v.visible) return;
    if ((v.kind==ARGON_UI_TEXT_FIELD || v.kind==ARGON_UI_TOGGLE || v.kind==ARGON_UI_SLIDER) ||
        ((v.kind==ARGON_UI_BUTTON || v.kind==ARGON_UI_MENU) && v.action!=0)) out.push_back(v.id);
    for (auto id:v.children) {
        View *child=view(c,id);
        if (child) collectFocusable(c,*child,out);
    }
}
int64_t activateFocused(Context *c) {
    View *target=c?view(c,c->focused):nullptr;
    View *active=c?view(c,c->sheet?c->sheet:c->root):nullptr;
    if (!target || !active || !target->visible) return 0;
    std::vector<argon_ui_handle> focusable;
    collectFocusable(c,*active,focusable);
    if (std::find(focusable.begin(),focusable.end(),target->id)==focusable.end()) return 0;
    if (target->kind==ARGON_UI_TOGGLE) { target->toggled=!target->toggled; if(target->state) c->states[target->state]=target->toggled?1.0:0.0; }
    return target->action;
}
bool contains(const View &v,float x,float y) {
    return x>=v.x && y>=v.y && x<v.x+v.width && y<v.y+v.height;
}
View *hit(Context *c, View &v,float x,float y,
          float clipX,float clipY,float clipW,float clipH) {
    if (!v.visible || x<clipX || y<clipY || x>=clipX+clipW || y>=clipY+clipH ||
        !contains(v,x,y)) return nullptr;
    float childClipX=clipX, childClipY=clipY, childClipW=clipW, childClipH=clipH;
    if (v.kind==ARGON_UI_SCROLL_VIEW) {
        const float right=std::min(clipX+clipW,v.x+v.width);
        const float bottom=std::min(clipY+clipH,v.y+v.height);
        childClipX=std::max(clipX,v.x);
        childClipY=std::max(clipY,v.y);
        childClipW=std::max(0.0f,right-childClipX);
        childClipH=std::max(0.0f,bottom-childClipY);
    }
    for (auto it=v.children.rbegin();it!=v.children.rend();++it) {
        View *child=view(c,*it);
        if (child) if (View *found=hit(c,*child,x,y,childClipX,childClipY,childClipW,childClipH)) return found;
    }
    return ((v.kind==ARGON_UI_BUTTON || v.kind==ARGON_UI_MENU) && v.action) ||
           v.kind==ARGON_UI_TOGGLE || v.kind==ARGON_UI_SLIDER || v.kind==ARGON_UI_TEXT_FIELD ? &v : nullptr;
}
}
extern "C" {
argon_ui_handle argon_ui_create(void) {
    const auto id=nextContext++;
    contexts.emplace(id,std::make_unique<Context>());
    return id;
}
void argon_ui_destroy(argon_ui_handle id) { contexts.erase(id); }
argon_ui_handle argon_ui_view_create(argon_ui_handle id,int64_t kind) {
    Context *c=get(id);
    if (!c || kind<ARGON_UI_VIEW || kind>ARGON_UI_PATH) return 0;
    const auto handle=c->next++;
    View v; v.id=handle; v.kind=kind;
    if (kind==ARGON_UI_TEXT || kind==ARGON_UI_BUTTON || kind==ARGON_UI_TEXT_FIELD || kind==ARGON_UI_TOGGLE || kind==ARGON_UI_SLIDER || kind==ARGON_UI_IMAGE || kind==ARGON_UI_CIRCLE || kind==ARGON_UI_LINEAR_GRADIENT || kind==ARGON_UI_PATH) v.flex=0.0f;
    c->views.emplace(handle,std::move(v));
    return handle;
}
int64_t argon_ui_view_add(argon_ui_handle id,argon_ui_handle parent,argon_ui_handle child) {
    Context *c=get(id); View *p=view(c,parent); View *ch=view(c,child);
    if (!p || !ch || parent==child) return 0;
    for (const auto &entry:c->views) {
        for (auto candidate:entry.second.children) if(candidate==child) return 0;
    }
    std::vector<argon_ui_handle> pending{child};
    std::vector<argon_ui_handle> visited;
    while (!pending.empty()) {
        const auto current=pending.back();
        pending.pop_back();
        if (current==parent) return 0;
        if (std::find(visited.begin(),visited.end(),current)!=visited.end()) continue;
        visited.push_back(current);
        const View *node=view(c,current);
        if (node) pending.insert(pending.end(),node->children.begin(),node->children.end());
    }
    p->children.push_back(child);
    if(p->kind==ARGON_UI_NAVIGATION_STACK) {
        for(auto page:p->navigationPages) { View *oldPage=view(c,page); if(oldPage) oldPage->visible=false; }
        p->navigationPages.push_back(child);
        ch->visible=true;
    }
    return 1;
}
int64_t argon_ui_set_root(argon_ui_handle id,argon_ui_handle root) {
    Context *c=get(id); if(!view(c,root)) return 0; c->root=root; return 1;
}
int64_t argon_ui_set_text(argon_ui_handle id,argon_ui_handle h,const char *s) {
    View *v=view(get(id),h); if(!v) return 0; v->text=s?s:""; if(v->textState) get(id)->textStates[v->textState]=v->text; return 1;
}
int64_t argon_ui_set_accessibility_label(argon_ui_handle id,argon_ui_handle h,const char *label) {
    auto *v=view(get(id),h); if(!v || !label) return 0;
    v->accessibilityLabel=label; return 1;
}
int64_t argon_ui_set_accessibility_hint(argon_ui_handle id,argon_ui_handle h,const char *hint) {
    auto *v=view(get(id),h); if(!v || !hint) return 0;
    v->accessibilityHint=hint; return 1;
}
int64_t argon_ui_set_accessibility_role(argon_ui_handle id,argon_ui_handle h,const char *role) {
    auto *v=view(get(id),h); if(!v || !role) return 0;
    v->accessibilityRole=role; return 1;
}
const char *argon_ui_accessibility_label(argon_ui_handle id,argon_ui_handle h) {
    auto *v=view(get(id),h); if(!v) return "";
    if(!v->accessibilityLabel.empty()) return v->accessibilityLabel.c_str();
    if(!v->text.empty()) return v->text.c_str();
    return v->placeholder.c_str();
}
const char *argon_ui_accessibility_hint(argon_ui_handle id,argon_ui_handle h) {
    auto *v=view(get(id),h); return v?v->accessibilityHint.c_str():"";
}
const char *argon_ui_accessibility_role(argon_ui_handle id,argon_ui_handle h) {
    auto *v=view(get(id),h); if(!v) return "";
    if(!v->accessibilityRole.empty()) return v->accessibilityRole.c_str();
    switch(v->kind) {
        case ARGON_UI_TEXT: return "text";
        case ARGON_UI_BUTTON: return "button";
        case ARGON_UI_IMAGE: return "image";
        case ARGON_UI_TEXT_FIELD: return "text-field";
        case ARGON_UI_TOGGLE: return "toggle";
        case ARGON_UI_SLIDER: return "slider";
        case ARGON_UI_MENU: return "menu";
        case ARGON_UI_SCROLL_VIEW: return "scroll-view";
        case ARGON_UI_NAVIGATION_STACK: return "navigation";
        default: return "group";
    }
}
int64_t argon_ui_accessibility_child_count(argon_ui_handle id,argon_ui_handle h) {
    auto *c=get(id); auto *v=view(c,h); if(!v) return 0;
    int64_t count=0;
    for(auto child:v->children) { auto *item=view(c,child); if(item && item->visible) ++count; }
    return count;
}
argon_ui_handle argon_ui_accessibility_child_at(argon_ui_handle id,argon_ui_handle h,int64_t index) {
    auto *c=get(id); auto *v=view(c,h); if(!v || index<0) return 0;
    int64_t current=0;
    for(auto child:v->children) {
        auto *item=view(c,child);
        if(item && item->visible) { if(current==index) return child; ++current; }
    }
    return 0;
}
int64_t argon_ui_set_placeholder(argon_ui_handle id,argon_ui_handle h,const char *text) {
    View *v=view(get(id),h); if(!v || v->kind!=ARGON_UI_TEXT_FIELD) return 0;
    v->placeholder=text?text:""; return 1;
}
int64_t argon_ui_set_image(argon_ui_handle id,argon_ui_handle h,int64_t image) {
    View *v=view(get(id),h); if(!v) return 0; v->image=image; return 1;
}
int64_t argon_ui_set_background(argon_ui_handle id,argon_ui_handle h,int64_t color) {
    View *v=view(get(id),h); if(!v) return 0; v->background=static_cast<uint32_t>(color); return 1;
}
int64_t argon_ui_set_foreground(argon_ui_handle id,argon_ui_handle h,int64_t color) {
    View *v=view(get(id),h); if(!v) return 0; v->foreground=static_cast<uint32_t>(color); v->gradientEnd=static_cast<uint32_t>(color); return 1;
}
int64_t argon_ui_set_font_size(argon_ui_handle id,argon_ui_handle h,double px) {
    View *v=view(get(id),h); if(!v || !std::isfinite(px) || px<=0.0) return 0; v->fontSize=static_cast<float>(px); return 1;
}
int64_t argon_ui_set_padding(argon_ui_handle id,argon_ui_handle h,double t,double r,double b,double l) {
    View *v=view(get(id),h); if(!v) return 0;
    v->padding[0]=clampSize(static_cast<float>(t)); v->padding[1]=clampSize(static_cast<float>(r)); v->padding[2]=clampSize(static_cast<float>(b)); v->padding[3]=clampSize(static_cast<float>(l)); return 1;
}
int64_t argon_ui_set_spacing(argon_ui_handle id,argon_ui_handle h,double px) {
    View *v=view(get(id),h); if(!v || !std::isfinite(px) || px<0.0) return 0; v->spacing=static_cast<float>(px); return 1;
}
int64_t argon_ui_set_frame(argon_ui_handle id,argon_ui_handle h,double w,double he) {
    View *v=view(get(id),h); if(!v || !std::isfinite(w) || !std::isfinite(he) || w<0.0 || he<0.0) return 0;
    v->requestedWidth=static_cast<float>(w); v->requestedHeight=static_cast<float>(he); return 1;
}
int64_t argon_ui_set_flex(argon_ui_handle id,argon_ui_handle h,double flex) {
    View *v=view(get(id),h); if(!v || !std::isfinite(flex) || flex<0.0) return 0; v->flex=static_cast<float>(flex); return 1;
}
int64_t argon_ui_set_visible(argon_ui_handle id,argon_ui_handle h,bool visible) {
    View *v=view(get(id),h); if(!v) return 0; v->visible=visible!=0; return 1;
}
int64_t argon_ui_set_grid_columns(argon_ui_handle id,argon_ui_handle h,int64_t columns) {
    View *v=view(get(id),h);
    if(!v || v->kind!=ARGON_UI_GRID || columns<1 || columns>64) return 0;
    v->gridColumns=columns;
    return 1;
}
int64_t argon_ui_set_line_width(argon_ui_handle id,argon_ui_handle h,double pixels) {
    View *v=view(get(id),h);
    if(!v || v->kind!=ARGON_UI_PATH || !std::isfinite(pixels) || pixels<=0.0 || pixels>256.0) return 0;
    v->strokeWidth=static_cast<float>(pixels);
    return 1;
}
int64_t argon_ui_path_move_to(argon_ui_handle id,argon_ui_handle h,double x,double y) {
    View *v=view(get(id),h);
    if(!v || v->kind!=ARGON_UI_PATH || !std::isfinite(x) || !std::isfinite(y)) return 0;
    v->pathPoints.clear();
    v->pathPoints.push_back(static_cast<float>(x));
    v->pathPoints.push_back(static_cast<float>(y));
    return 1;
}
int64_t argon_ui_path_line_to(argon_ui_handle id,argon_ui_handle h,double x,double y) {
    View *v=view(get(id),h);
    if(!v || v->kind!=ARGON_UI_PATH || v->pathPoints.empty() || !std::isfinite(x) || !std::isfinite(y)) return 0;
    v->pathPoints.push_back(static_cast<float>(x));
    v->pathPoints.push_back(static_cast<float>(y));
    return 1;
}
int64_t argon_ui_navigation_pop(argon_ui_handle id,argon_ui_handle navigation) {
    Context *c=get(id); View *v=view(c,navigation);
    if(!v || v->kind!=ARGON_UI_NAVIGATION_STACK || v->navigationPages.size()<=1) return 0;
    View *top=view(c,v->navigationPages.back());
    if(top) top->visible=false;
    v->navigationPages.pop_back();
    View *previous=view(c,v->navigationPages.back());
    if(previous) previous->visible=true;
    return 1;
}
int64_t argon_ui_navigation_depth(argon_ui_handle id,argon_ui_handle navigation) {
    View *v=view(get(id),navigation);
    return (!v || v->kind!=ARGON_UI_NAVIGATION_STACK)?-1:static_cast<int64_t>(v->navigationPages.size());
}
int64_t argon_ui_present_sheet(argon_ui_handle id,argon_ui_handle sheet) {
    Context *c=get(id); View *v=view(c,sheet);
    if(!c || !v || sheet==c->root) return 0;
    c->sheet=sheet;
    c->focused=0; c->pressed=0; c->pointerActive=false;
    return 1;
}
int64_t argon_ui_dismiss_sheet(argon_ui_handle id) {
    Context *c=get(id); if(!c || !c->sheet) return 0;
    c->sheet=0; c->focused=0; c->pressed=0; c->pointerActive=false;
    return 1;
}
int64_t argon_ui_set_action(argon_ui_handle id,argon_ui_handle h,int64_t action) {
    View *v=view(get(id),h); if(!v || (v->kind!=ARGON_UI_BUTTON && v->kind!=ARGON_UI_TOGGLE && v->kind!=ARGON_UI_MENU)) return 0; v->action=action; return 1;
}
argon_ui_handle argon_ui_state_create(argon_ui_handle id,double initial) {
    Context *c=get(id); if(!c || !std::isfinite(initial)) return 0;
    const auto handle=c->nextState++;
    c->states.emplace(handle,initial);
    return handle;
}
int64_t argon_ui_state_set(argon_ui_handle id,argon_ui_handle state,double value) {
    Context *c=get(id); if(!c || !std::isfinite(value)) return 0;
    auto it=c->states.find(state); if(it==c->states.end()) return 0;
    it->second=value;
    for(auto &entry:c->views) {
        View &v=entry.second;
        if(v.state!=state) continue;
        if(v.kind==ARGON_UI_TOGGLE) v.toggled=value!=0.0;
        else if(v.kind==ARGON_UI_SLIDER)
            v.value=static_cast<float>(std::max(static_cast<double>(v.minimum),std::min(value,static_cast<double>(v.maximum))));
    }
    return 1;
}
double argon_ui_state_get(argon_ui_handle id,argon_ui_handle state) {
    Context *c=get(id); if(!c) return NAN;
    auto it=c->states.find(state); return it==c->states.end()?NAN:it->second;
}
int64_t argon_ui_bind_value(argon_ui_handle id,argon_ui_handle h,argon_ui_handle state) {
    Context *c=get(id); View *v=view(c,h);
    if(!c || !v || (v->kind!=ARGON_UI_TOGGLE && v->kind!=ARGON_UI_SLIDER)) return 0;
    auto it=c->states.find(state); if(it==c->states.end()) return 0;
    v->state=state;
    if(v->kind==ARGON_UI_TOGGLE) v->toggled=it->second!=0.0;
    else v->value=static_cast<float>(std::max(static_cast<double>(v->minimum),std::min(it->second,static_cast<double>(v->maximum))));
    return 1;
}
argon_ui_handle argon_ui_text_state_create(argon_ui_handle id,const char *initial) {
    Context *c=get(id); if(!c || !initial) return 0;
    const auto handle=c->nextTextState++;
    c->textStates.emplace(handle,initial);
    return handle;
}
int64_t argon_ui_text_state_set(argon_ui_handle id,argon_ui_handle state,const char *value) {
    Context *c=get(id); if(!c || !value) return 0;
    auto it=c->textStates.find(state); if(it==c->textStates.end()) return 0;
    it->second=value;
    for(auto &entry:c->views) if(entry.second.textState==state) entry.second.text=it->second;
    return 1;
}
const char *argon_ui_text_state_get(argon_ui_handle id,argon_ui_handle state) {
    Context *c=get(id); if(!c) return "";
    auto it=c->textStates.find(state); return it==c->textStates.end()?"":it->second.c_str();
}
int64_t argon_ui_bind_text(argon_ui_handle id,argon_ui_handle h,argon_ui_handle state) {
    Context *c=get(id); View *v=view(c,h);
    if(!c || !v || v->kind!=ARGON_UI_TEXT_FIELD) return 0;
    auto it=c->textStates.find(state); if(it==c->textStates.end()) return 0;
    v->textState=state; v->text=it->second; return 1;
}
int64_t argon_ui_set_toggle(argon_ui_handle id,argon_ui_handle h,bool enabled) {
    Context *c=get(id); View *v=view(c,h);
    if(!c || !v || v->kind!=ARGON_UI_TOGGLE) return 0;
    v->toggled=enabled!=0;
    if(v->state) c->states[v->state]=v->toggled?1.0:0.0;
    return 1;
}
int64_t argon_ui_get_toggle(argon_ui_handle id,argon_ui_handle h) {
    View *v=view(get(id),h); return (!v || v->kind!=ARGON_UI_TOGGLE)?-1:(v->toggled?1:0);
}
int64_t argon_ui_set_value(argon_ui_handle id,argon_ui_handle h,double value,double minimum,double maximum) {
    View *v=view(get(id),h);
    if(!v || v->kind!=ARGON_UI_SLIDER || !std::isfinite(value) || !std::isfinite(minimum) || !std::isfinite(maximum) || minimum>=maximum) return 0;
    v->minimum=static_cast<float>(minimum); v->maximum=static_cast<float>(maximum); v->value=static_cast<float>(std::max(minimum,std::min(value,maximum))); if(v->state) get(id)->states[v->state]=v->value; return 1;
}
double argon_ui_get_value(argon_ui_handle id,argon_ui_handle h) {
    View *v=view(get(id),h); return (!v || v->kind!=ARGON_UI_SLIDER)?NAN:v->value;
}
int64_t argon_ui_scroll_by(argon_ui_handle id,argon_ui_handle h,double delta) {
    Context *c=get(id); View *v=view(c,h);
    if(!c || !v || v->kind!=ARGON_UI_SCROLL_VIEW || !std::isfinite(delta)) return 0;
    v->scrollY=std::max(0.0f,std::min(v->scrollY+static_cast<float>(delta),std::max(0.0f,v->contentHeight-v->height)));
    return argon_ui_layout(id,c->frame.width,c->frame.height,c->frame.background);
}
argon_ui_handle argon_ui_pointer_down(argon_ui_handle id,double xValue,double yValue) {
    const float x=static_cast<float>(xValue), y=static_cast<float>(yValue);
    Context *c=get(id); View *root=c?view(c,c->root):nullptr;
    if(!root || !std::isfinite(x) || !std::isfinite(y)) return 0;
    c->focused=0;
    c->pressed=0;
    c->pointerActive=true;
    View *sheet=view(c,c->sheet);
    View *target=sheet?hit(c,*sheet,x,y,0.0f,0.0f,c->frame.width,c->frame.height)
                      :hit(c,*root,x,y,0.0f,0.0f,c->frame.width,c->frame.height);
    if(target) {
        c->pressed=target->id;
        if(target->kind==ARGON_UI_TEXT_FIELD || target->kind==ARGON_UI_TOGGLE ||
           target->kind==ARGON_UI_SLIDER ||
           ((target->kind==ARGON_UI_BUTTON || target->kind==ARGON_UI_MENU) && target->action))
            c->focused=target->id;
    }
    View *focused=view(c,c->focused);
    return (focused && focused->kind==ARGON_UI_TEXT_FIELD)?focused->id:0;
}
int64_t argon_ui_pointer_move(argon_ui_handle id,double xValue,double yValue) {
    const float x=static_cast<float>(xValue), y=static_cast<float>(yValue);
    Context *c=get(id); View *target=c?view(c,c->pressed):nullptr;
    if(!c || !c->pointerActive || !target || target->kind!=ARGON_UI_SLIDER ||
       !std::isfinite(x) || !std::isfinite(y)) return 0;
    const float fraction=target->width>0.0f?std::max(0.0f,std::min(1.0f,(x-target->x)/target->width)):0.0f;
    target->value=target->minimum+fraction*(target->maximum-target->minimum);
    if(target->state) c->states[target->state]=target->value;
    return 1;
}
int64_t argon_ui_text_input(argon_ui_handle id,const char *input) {
    Context *c=get(id); View *v=c?view(c,c->focused):nullptr;
    if(!v || v->kind!=ARGON_UI_TEXT_FIELD || !input) return 0; v->text+=input; if(v->textState) c->textStates[v->textState]=v->text; return 1;
}
argon_ui_handle argon_ui_focus_next(argon_ui_handle id,bool reverse) {
    Context *c=get(id);
    View *active=c?view(c,c->sheet?c->sheet:c->root):nullptr;
    if (!c || !active) return 0;
    std::vector<argon_ui_handle> focusable;
    collectFocusable(c,*active,focusable);
    if (focusable.empty()) { c->focused=0; return 0; }
    auto it=std::find(focusable.begin(),focusable.end(),c->focused);
    if (it==focusable.end()) c->focused=reverse?focusable.back():focusable.front();
    else if (reverse) c->focused=(it==focusable.begin())?focusable.back():*(it-1);
    else c->focused=(std::next(it)==focusable.end())?focusable.front():*std::next(it);
    return c->focused;
}
argon_ui_handle argon_ui_focused_view(argon_ui_handle id) {
    Context *c=get(id);
    View *v=c?view(c,c->focused):nullptr;
    View *active=c?view(c,c->sheet?c->sheet:c->root):nullptr;
    if (!v || !active || !v->visible) return 0;
    std::vector<argon_ui_handle> focusable;
    collectFocusable(c,*active,focusable);
    return std::find(focusable.begin(),focusable.end(),v->id)!=focusable.end()?v->id:0;
}
int64_t argon_ui_key_down(argon_ui_handle id,int64_t key) {
    Context *c=get(id);
    if (!c) return 0;
    if (key==ARGON_UI_KEY_TAB) return argon_ui_focus_next(id,false)!=0;
    if (key==ARGON_UI_KEY_ESCAPE) return argon_ui_dismiss_sheet(id);
    if (key==ARGON_UI_KEY_BACKSPACE) return argon_ui_text_backspace(id);
    if (key==ARGON_UI_KEY_ENTER || key==ARGON_UI_KEY_SPACE) return activateFocused(c);
    return 0;
}
int64_t argon_ui_text_backspace(argon_ui_handle id) {
    Context *c=get(id); View *v=c?view(c,c->focused):nullptr;
    if(!v || v->kind!=ARGON_UI_TEXT_FIELD || v->text.empty()) return 0;
    size_t n=v->text.size()-1; while(n>0 && (static_cast<unsigned char>(v->text[n])&0xc0)==0x80) --n;
    v->text.erase(n);
    if(v->textState) c->textStates[v->textState]=v->text;
    return 1;
}
const char *argon_ui_text_value(argon_ui_handle id,argon_ui_handle h) {
    View *v=view(get(id),h); return (!v || v->kind!=ARGON_UI_TEXT_FIELD)?nullptr:v->text.c_str();
}
int64_t argon_ui_layout(argon_ui_handle id,double widthValue,double heightValue,int64_t backgroundValue) {
    Context *c=get(id); if(!c || !view(c,c->root) || !std::isfinite(widthValue) || !std::isfinite(heightValue) || widthValue<0 || heightValue<0) return 0;
    const float width=static_cast<float>(widthValue), height=static_cast<float>(heightValue);
    const uint32_t background=static_cast<uint32_t>(backgroundValue);
    c->frame={width,height,background}; c->commands.clear(); c->commandText.clear();
    View *root=view(c,c->root);
    measureAndLayout(c,*root,0,0,width,height);
    if(background) {
        argon_ui_command bg{}; bg.kind=ARGON_UI_DRAW_RECT; bg.width=width; bg.height=height; bg.color=background; bg.clip_width=width; bg.clip_height=height;
        c->commands.push_back(bg);
    }
    render(c,*root,0.0f,0.0f,width,height);
    if(View *sheet=view(c,c->sheet)) {
        argon_ui_command dim{}; dim.kind=ARGON_UI_DRAW_RECT; dim.color=0x99000000u;
        dim.width=width; dim.height=height; dim.clip_width=width; dim.clip_height=height;
        c->commands.push_back(dim);
        const float sheetWidth=sheet->requestedWidth>=0.0f?std::min(width,sheet->requestedWidth):width*0.8f;
        const float sheetHeight=sheet->requestedHeight>=0.0f?std::min(height,sheet->requestedHeight):height*0.8f;
        measureAndLayout(c,*sheet,(width-sheetWidth)/2.0f,(height-sheetHeight)/2.0f,sheetWidth,sheetHeight);
        render(c,*sheet,0.0f,0.0f,width,height);
    }
    return 1;
}
int64_t argon_ui_command_count(argon_ui_handle id) {
    Context *c=get(id); return c?static_cast<int64_t>(c->commands.size()):0;
}
int64_t argon_ui_command_kind_at(argon_ui_handle id,int64_t index) {
    Context *c=get(id); if(!c || index<0 || static_cast<size_t>(index)>=c->commands.size()) return 0;
    return c->commands[static_cast<size_t>(index)].kind;
}
double argon_ui_command_number_at(argon_ui_handle id,int64_t index,int64_t field) {
    Context *c=get(id); if(!c || index<0 || static_cast<size_t>(index)>=c->commands.size()) return 0.0f;
    const auto &cmd=c->commands[static_cast<size_t>(index)];
    switch(field) { case 0:return cmd.x; case 1:return cmd.y; case 2:return cmd.width; case 3:return cmd.height; case 4:return cmd.font_size; default:return 0.0f; }
}
int64_t argon_ui_command_color_at(argon_ui_handle id,int64_t index) {
    Context *c=get(id); return (!c || index<0 || static_cast<size_t>(index)>=c->commands.size())?0:c->commands[static_cast<size_t>(index)].color;
}
const char *argon_ui_command_text_at(argon_ui_handle id,int64_t index) {
    Context *c=get(id); return (!c || index<0 || static_cast<size_t>(index)>=c->commands.size())?nullptr:c->commands[static_cast<size_t>(index)].text;
}
int64_t argon_ui_command_image_at(argon_ui_handle id,int64_t index) {
    Context *c=get(id); return (!c || index<0 || static_cast<size_t>(index)>=c->commands.size())?0:c->commands[static_cast<size_t>(index)].image_id;
}
int64_t argon_ui_command_view_at(argon_ui_handle id,int64_t index) {
    Context *c=get(id); return (!c || index<0 || static_cast<size_t>(index)>=c->commands.size())?0:c->commands[static_cast<size_t>(index)].view;
}
int64_t argon_ui_render(argon_ui_handle id,const argon_ui_renderer *renderer) {
    Context *c=get(id); if(!c || !renderer) return 0;
    for(const auto &cmd:c->commands) {
        switch(cmd.kind) {
            case ARGON_UI_DRAW_RECT:
                if(renderer->fill_rect) renderer->fill_rect(renderer->user_data,cmd.x,cmd.y,cmd.width,cmd.height,cmd.color,cmd.clip_x,cmd.clip_y,cmd.clip_width,cmd.clip_height);
                break;
            case ARGON_UI_DRAW_TEXT:
                if(renderer->draw_text) renderer->draw_text(renderer->user_data,cmd.text?cmd.text:"",cmd.x,cmd.y,cmd.width,cmd.height,cmd.font_size,cmd.color,cmd.clip_x,cmd.clip_y,cmd.clip_width,cmd.clip_height);
                break;
            case ARGON_UI_DRAW_IMAGE:
                if(renderer->draw_image) renderer->draw_image(renderer->user_data,cmd.image_id,cmd.x,cmd.y,cmd.width,cmd.height,cmd.clip_x,cmd.clip_y,cmd.clip_width,cmd.clip_height);
                break;
            case ARGON_UI_DRAW_CIRCLE:
                if(renderer->fill_circle) renderer->fill_circle(renderer->user_data,cmd.x+cmd.width/2.0f,cmd.y+cmd.height/2.0f,
                    std::min(cmd.width,cmd.height)/2.0f,cmd.color,cmd.clip_x,cmd.clip_y,cmd.clip_width,cmd.clip_height);
                break;
            case ARGON_UI_DRAW_LINEAR_GRADIENT:
                if(renderer->fill_linear_gradient) renderer->fill_linear_gradient(renderer->user_data,cmd.x,cmd.y,cmd.width,cmd.height,
                    cmd.color,cmd.secondary_color,cmd.clip_x,cmd.clip_y,cmd.clip_width,cmd.clip_height);
                break;
            case ARGON_UI_DRAW_LINE:
                if(renderer->draw_line) renderer->draw_line(renderer->user_data,cmd.x,cmd.y,cmd.width,cmd.height,cmd.font_size,
                    cmd.color,cmd.clip_x,cmd.clip_y,cmd.clip_width,cmd.clip_height);
                break;
            default: return 0;
        }
    }
    return 1;
}
int64_t argon_ui_command_get(argon_ui_handle id,int64_t index,argon_ui_command *out) {
    Context *c=get(id); if(!c || !out || index<0 || static_cast<size_t>(index)>=c->commands.size()) return 0;
    *out=c->commands[static_cast<size_t>(index)]; return 1;
}
int64_t argon_ui_pointer_up(argon_ui_handle id,double xValue,double yValue) {
    const float x=static_cast<float>(xValue), y=static_cast<float>(yValue);
    Context *c=get(id);
    if(!c || !std::isfinite(x) || !std::isfinite(y)) return 0;
    View *target=view(c,c->pressed);
    c->pressed=0;
    c->pointerActive=false;
    if(!target || !target->visible || !contains(*target,x,y)) return 0;
    if(target->kind==ARGON_UI_SLIDER) {
        const float fraction=target->width>0.0f?std::max(0.0f,std::min(1.0f,(x-target->x)/target->width)):0.0f;
        target->value=target->minimum+fraction*(target->maximum-target->minimum);
        if(target->state) c->states[target->state]=target->value;
    } else if(target->kind==ARGON_UI_TOGGLE) {
        target->toggled=!target->toggled;
        if(target->state) c->states[target->state]=target->toggled?1.0:0.0;
    }
    return target->action;
}
int64_t argon_ui_view_bounds(argon_ui_handle id,argon_ui_handle h,float *x,float *y,float *w,float *he) {
    View *v=view(get(id),h); if(!v || !x || !y || !w || !he) return 0;
    *x=v->x; *y=v->y; *w=v->width; *he=v->height; return 1;
}
}
