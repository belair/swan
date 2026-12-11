#include "swan/ui.h"
#include <cassert>
#include <cmath>

int main() {
    const auto context=swan_ui_create();
    assert(context!=0);
    const auto root=swan_ui_view_create(context,SWAN_UI_VSTACK);
    const auto title=swan_ui_view_create(context,SWAN_UI_TEXT);
    const auto button=swan_ui_view_create(context,SWAN_UI_BUTTON);
    assert(root && title && button);
    assert(swan_ui_set_text(context,title,"Swan OS"));
    assert(swan_ui_set_text(context,button,"Open settings"));
    assert(swan_ui_set_background(context,button,0xff336699u));
    assert(swan_ui_set_action(context,button,42));
    assert(swan_ui_set_frame(context,button,180,48));
    assert(swan_ui_set_padding(context,root,12,12,12,12));
    assert(swan_ui_set_spacing(context,root,8));
    assert(swan_ui_view_add(context,root,title));
    assert(swan_ui_view_add(context,root,button));
    assert(swan_ui_set_root(context,root));
    assert(swan_ui_layout(context,{640,480,0xff101820u}));
    assert(swan_ui_command_count(context)>=4);
    float x=0,y=0,w=0,h=0;
    assert(swan_ui_view_bounds(context,button,&x,&y,&w,&h));
    assert(w==180 && h==48);
    assert(swan_ui_pointer_up(context,x+2,y+2)==42);
    assert(swan_ui_pointer_up(context,639,479)==0);
    swan_ui_command cmd{};
    assert(swan_ui_command_get(context,0,&cmd));
    assert(!swan_ui_command_get(context,-1,&cmd));
    assert(!swan_ui_set_font_size(context,title,-1));
    swan_ui_destroy(context);
    assert(swan_ui_command_count(context)==0);
}
