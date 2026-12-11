#include "swan/ui.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {
struct View {
    swan_ui_handle id{};
    int kind{SWAN_UI_VIEW};
    std::vector<swan_ui_handle> children;
    std::string text;
    int64_t image{};
    uint32_t background{};
    uint32_t foreground{0xff202020u};
    float fontSize{16.0f};
    float padding[4]{};
    float spacing{};
    float requestedWidth{-1.0f}, requestedHeight{-1.0f};
    float flex{1.0f};
    bool visible{true};
    int64_t action{};
    float x{}, y{}, width{}, height{};
};
struct Context {
    swan_ui_handle next{1};
    swan_ui_handle root{};
    std::unordered_map<swan_ui_handle, View> views;
    std::vector<swan_ui_command> commands;
    swan_ui_frame frame{};
    std::deque<std::string> commandText;
};
std::unordered_map<swan_ui_handle, std::unique_ptr<Context>> contexts;
swan_ui_handle nextContext{1};

Context *get(swan_ui_handle id) {
    auto it = contexts.find(id);
    return it == contexts.end() ? nullptr : it->second.get();
}
View *view(Context *c, swan_ui_handle id) {
    if (!c) return nullptr;
    auto it = c->views.find(id);
    return it == c->views.end() ? nullptr : &it->second;
}
float clampSize(float value) { return std::isfinite(value) ? std::max(0.0f, value) : 0.0f; }

void measureAndLayout(Context *c, View &v, float x, float y, float width, float height) {
    v.x=x; v.y=y; v.width=clampSize(width); v.height=clampSize(height);
    if (v.children.empty()) return;
    const bool horizontal = v.kind == SWAN_UI_HSTACK;
    const float innerX=x+v.padding[3], innerY=y+v.padding[0];
    const float innerW=std::max(0.0f,width-v.padding[1]-v.padding[3]);
    const float innerH=std::max(0.0f,height-v.padding[0]-v.padding[2]);
    float fixed=0.0f, flexTotal=0.0f;
    size_t visibleCount=0;
    for (auto id:v.children) {
        View *child=view(c,id);
        if (!child || !child->visible) continue;
        ++visibleCount;
        const float requested=horizontal?child->requestedWidth:child->requestedHeight;
        if (requested>=0.0f) fixed+=requested;
        else flexTotal+=std::max(0.0f,child->flex);
    }
    const float available=(horizontal?innerW:innerH)-v.spacing*static_cast<float>(visibleCount>0?visibleCount-1:0);
    const float flexible=std::max(0.0f,available-fixed);
    float cursor=horizontal?innerX:innerY;
    for (auto id:v.children) {
        View *child=view(c,id);
        if (!child || !child->visible) continue;
        const float requested=horizontal?child->requestedWidth:child->requestedHeight;
        const float main=requested>=0.0f?requested:(flexTotal>0.0f?flexible*std::max(0.0f,child->flex)/flexTotal:0.0f);
        float cw=horizontal?main:innerW, ch=horizontal?innerH:main;
        if (child->requestedWidth>=0.0f) cw=child->requestedWidth;
        if (child->requestedHeight>=0.0f) ch=child->requestedHeight;
        measureAndLayout(c,*child,horizontal?cursor:innerX,horizontal?innerY:cursor,cw,ch);
        cursor+=main+v.spacing;
    }
}
void append(Context *c, const View &v, int kind, uint32_t color, const std::string *text=nullptr, int64_t image=0) {
    swan_ui_command cmd{};
    cmd.kind=kind; cmd.view=v.id; cmd.x=v.x; cmd.y=v.y; cmd.width=v.width; cmd.height=v.height;
    cmd.color=color; cmd.font_size=v.fontSize; cmd.image_id=image;
    if (text) {
        c->commandText.push_back(*text);
        cmd.text=c->commandText.back().c_str();
    }
    c->commands.push_back(cmd);
}
void render(Context *c, const View &v) {
    if (!v.visible) return;
    if (v.background) append(c,v,SWAN_UI_DRAW_RECT,v.background);
    if (v.kind==SWAN_UI_TEXT || v.kind==SWAN_UI_BUTTON) {
        if (!v.text.empty()) append(c,v,SWAN_UI_DRAW_TEXT,v.foreground,&v.text);
    } else if (v.kind==SWAN_UI_IMAGE && v.image) {
        append(c,v,SWAN_UI_DRAW_IMAGE,0,nullptr,v.image);
    }
    for (auto id:v.children) {
        auto *child=view(c,id);
        if (child) render(c,*child);
    }
}
bool contains(const View &v,float x,float y) {
    return x>=v.x && y>=v.y && x<v.x+v.width && y<v.y+v.height;
}
View *hit(Context *c, View &v,float x,float y) {
    if (!v.visible || !contains(v,x,y)) return nullptr;
    for (auto it=v.children.rbegin();it!=v.children.rend();++it) {
        View *child=view(c,*it);
        if (child) if (View *found=hit(c,*child,x,y)) return found;
    }
    return (v.kind==SWAN_UI_BUTTON && v.action)?&v:nullptr;
}
}
extern "C" {
swan_ui_handle swan_ui_create(void) {
    const auto id=nextContext++;
    contexts.emplace(id,std::make_unique<Context>());
    return id;
}
void swan_ui_destroy(swan_ui_handle id) { contexts.erase(id); }
swan_ui_handle swan_ui_view_create(swan_ui_handle id,int32_t kind) {
    Context *c=get(id);
    if (!c || kind<SWAN_UI_VIEW || kind>SWAN_UI_SCROLL_VIEW) return 0;
    const auto handle=c->next++;
    View v; v.id=handle; v.kind=kind;
    if (kind==SWAN_UI_TEXT) v.flex=0.0f;
    c->views.emplace(handle,std::move(v));
    return handle;
}
int32_t swan_ui_view_add(swan_ui_handle id,swan_ui_handle parent,swan_ui_handle child) {
    Context *c=get(id); View *p=view(c,parent); View *ch=view(c,child);
    if (!p || !ch || parent==child) return 0;
    for (const auto &entry:c->views) {
        for (auto candidate:entry.second.children) if(candidate==child) return 0;
    }
    std::vector<swan_ui_handle> pending{child};
    std::vector<swan_ui_handle> visited;
    while (!pending.empty()) {
        const auto current=pending.back();
        pending.pop_back();
        if (current==parent) return 0;
        if (std::find(visited.begin(),visited.end(),current)!=visited.end()) continue;
        visited.push_back(current);
        const View *node=view(c,current);
        if (node) pending.insert(pending.end(),node->children.begin(),node->children.end());
    }
    p->children.push_back(child); return 1;
}
int32_t swan_ui_set_root(swan_ui_handle id,swan_ui_handle root) {
    Context *c=get(id); if(!view(c,root)) return 0; c->root=root; return 1;
}
int32_t swan_ui_set_text(swan_ui_handle id,swan_ui_handle h,const char *s) {
    View *v=view(get(id),h); if(!v) return 0; v->text=s?s:""; return 1;
}
int32_t swan_ui_set_image(swan_ui_handle id,swan_ui_handle h,int64_t image) {
    View *v=view(get(id),h); if(!v) return 0; v->image=image; return 1;
}
int32_t swan_ui_set_background(swan_ui_handle id,swan_ui_handle h,uint32_t color) {
    View *v=view(get(id),h); if(!v) return 0; v->background=color; return 1;
}
int32_t swan_ui_set_foreground(swan_ui_handle id,swan_ui_handle h,uint32_t color) {
    View *v=view(get(id),h); if(!v) return 0; v->foreground=color; return 1;
}
int32_t swan_ui_set_font_size(swan_ui_handle id,swan_ui_handle h,float px) {
    View *v=view(get(id),h); if(!v || !std::isfinite(px) || px<=0.0f) return 0; v->fontSize=px; return 1;
}
int32_t swan_ui_set_padding(swan_ui_handle id,swan_ui_handle h,float t,float r,float b,float l) {
    View *v=view(get(id),h); if(!v) return 0;
    v->padding[0]=clampSize(t); v->padding[1]=clampSize(r); v->padding[2]=clampSize(b); v->padding[3]=clampSize(l); return 1;
}
int32_t swan_ui_set_spacing(swan_ui_handle id,swan_ui_handle h,float px) {
    View *v=view(get(id),h); if(!v || !std::isfinite(px) || px<0.0f) return 0; v->spacing=px; return 1;
}
int32_t swan_ui_set_frame(swan_ui_handle id,swan_ui_handle h,float w,float he) {
    View *v=view(get(id),h); if(!v || !std::isfinite(w) || !std::isfinite(he) || w<0.0f || he<0.0f) return 0;
    v->requestedWidth=w; v->requestedHeight=he; return 1;
}
int32_t swan_ui_set_flex(swan_ui_handle id,swan_ui_handle h,float flex) {
    View *v=view(get(id),h); if(!v || !std::isfinite(flex) || flex<0.0f) return 0; v->flex=flex; return 1;
}
int32_t swan_ui_set_visible(swan_ui_handle id,swan_ui_handle h,int32_t visible) {
    View *v=view(get(id),h); if(!v) return 0; v->visible=visible!=0; return 1;
}
int32_t swan_ui_set_action(swan_ui_handle id,swan_ui_handle h,int64_t action) {
    View *v=view(get(id),h); if(!v || v->kind!=SWAN_UI_BUTTON) return 0; v->action=action; return 1;
}
int32_t swan_ui_layout(swan_ui_handle id,float width,float height,uint32_t background) {
    Context *c=get(id); if(!c || !view(c,c->root) || !std::isfinite(width) || !std::isfinite(height) || width<0 || height<0) return 0;
    c->frame={width,height,background}; c->commands.clear(); c->commandText.clear();
    View *root=view(c,c->root);
    measureAndLayout(c,*root,0,0,width,height);
    if(background) {
        swan_ui_command bg{}; bg.kind=SWAN_UI_DRAW_RECT; bg.width=width; bg.height=height; bg.color=background;
        c->commands.push_back(bg);
    }
    render(c,*root); return 1;
}
int64_t swan_ui_command_count(swan_ui_handle id) {
    Context *c=get(id); return c?static_cast<int64_t>(c->commands.size()):0;
}
int32_t swan_ui_command_kind_at(swan_ui_handle id,int64_t index) {
    Context *c=get(id); if(!c || index<0 || static_cast<size_t>(index)>=c->commands.size()) return 0;
    return c->commands[static_cast<size_t>(index)].kind;
}
float swan_ui_command_number_at(swan_ui_handle id,int64_t index,int32_t field) {
    Context *c=get(id); if(!c || index<0 || static_cast<size_t>(index)>=c->commands.size()) return 0.0f;
    const auto &cmd=c->commands[static_cast<size_t>(index)];
    switch(field) { case 0:return cmd.x; case 1:return cmd.y; case 2:return cmd.width; case 3:return cmd.height; case 4:return cmd.font_size; default:return 0.0f; }
}
uint32_t swan_ui_command_color_at(swan_ui_handle id,int64_t index) {
    Context *c=get(id); return (!c || index<0 || static_cast<size_t>(index)>=c->commands.size())?0:c->commands[static_cast<size_t>(index)].color;
}
const char *swan_ui_command_text_at(swan_ui_handle id,int64_t index) {
    Context *c=get(id); return (!c || index<0 || static_cast<size_t>(index)>=c->commands.size())?nullptr:c->commands[static_cast<size_t>(index)].text;
}
int64_t swan_ui_command_image_at(swan_ui_handle id,int64_t index) {
    Context *c=get(id); return (!c || index<0 || static_cast<size_t>(index)>=c->commands.size())?0:c->commands[static_cast<size_t>(index)].image_id;
}
int64_t swan_ui_command_view_at(swan_ui_handle id,int64_t index) {
    Context *c=get(id); return (!c || index<0 || static_cast<size_t>(index)>=c->commands.size())?0:c->commands[static_cast<size_t>(index)].view;
}
int32_t swan_ui_command_get(swan_ui_handle id,int64_t index,swan_ui_command *out) {
    Context *c=get(id); if(!c || !out || index<0 || static_cast<size_t>(index)>=c->commands.size()) return 0;
    *out=c->commands[static_cast<size_t>(index)]; return 1;
}
int64_t swan_ui_pointer_up(swan_ui_handle id,float x,float y) {
    Context *c=get(id); View *root=c?view(c,c->root):nullptr; if(!root || !std::isfinite(x) || !std::isfinite(y)) return 0;
    View *target=hit(c,*root,x,y); return target?target->action:0;
}
int32_t swan_ui_view_bounds(swan_ui_handle id,swan_ui_handle h,float *x,float *y,float *w,float *he) {
    View *v=view(get(id),h); if(!v || !x || !y || !w || !he) return 0;
    *x=v->x; *y=v->y; *w=v->width; *he=v->height; return 1;
}
}
