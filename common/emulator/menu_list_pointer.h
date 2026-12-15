/* GPL-2.0-or-later. Cold list pointer input, shared by all eight frontends. */
static unsigned drag_active,drag_moved,drag_mode,drag_id;
static int drag_x,drag_y;static uint64_t drag_top;
static __attribute__((noinline,cold)) void list_pointer(const pxa_ui_pointer_data_t *p,int x,int y) {
    if((mode==MENU && (scan_pending || import_pending)) || (mode==STATES && slot_phase))return;
#ifdef EMU_MENU_CHROME
    if (mode == STATES && slot_delete_pending) return;
    const unsigned top = mode == PAUSED ? PAUSE_TOP : MENU_LIST_TOP;
    const unsigned pitch = mode == PAUSED ? PAUSE_PITCH : MENU_LIST_PITCH;
    const unsigned rows = mode == PAUSED ? pause_rows() :
        (mode == STATES ? snapshot_rows() : library_rows());
    const int left = menu_margin();
    const unsigned first = mode == PAUSED ? 1 : 0;
    const unsigned hit_height = mode == PAUSED ? PAUSE_PITCH - 2 : MENU_ROW_HEIGHT;
#else
    unsigned top=mode==PAUSED?PAUSE_TOP:64,pitch=mode==PAUSED?PAUSE_PITCH:22;
    unsigned rows=mode==PAUSED?pause_rows():list_rows(top,(mode==STATES?114:108)-top,pitch);
    const int left=mode==PAUSED?32:24;
    const unsigned first = 0;
    const unsigned hit_height = mode == PAUSED ? 25 : 20;
#endif
    if(p->phase==PXA_POINTER_DOWN) {
        if(drag_active && drag_mode!=mode)drag_active=0;
        if(drag_active || x<left || x>=(int)menu_width()-left || y<(int)top || y>=(int)(top+rows*pitch))return;
        drag_active=1;drag_moved=0;drag_x=x;drag_y=y;drag_mode=mode;drag_id=p->pointer_id;
        drag_top=mode==MENU?page:(mode==PAUSED?pause_top:slot_top);return;
    }
    if(!drag_active || drag_id!=p->pointer_id || drag_mode!=mode)return;
    int delta=drag_y-y;if(delta>6 || delta< -6 || x-drag_x>6 || x-drag_x< -6)drag_moved=1;
    if(drag_moved) {
        int64_t n=(int64_t)drag_top+delta/(int)pitch;if(n<0)n=0;
        if(mode==MENU) {
            const unsigned max=count>rows?count-rows:0;
            const unsigned next=n>max?max:n;
            if(page!=next){page=next;menu_focus=MENU_FOCUS_LIST;redraw=1;}
        } else if(mode==PAUSED) {
            const unsigned max=PAUSE_CHOICES-first>rows?PAUSE_CHOICES-first-rows:0;
            const unsigned next=n>max?max:n;
            if(pause_top!=next){pause_top=next;redraw=1;}
        } else {
#ifndef EMU_MENU_CHROME
            if(slot_delete_pending){slot_delete_pending=0;slot_status=UI_STATES;redraw=1;}
#endif
            slots_scroll(n);
        }
    }
    if(p->phase==PXA_POINTER_UP) {
        drag_active=0;
        if(drag_moved || x<left || x>=(int)menu_width()-left || y<(int)top || y>=(int)(top+rows*pitch))return;
        unsigned row=(y-top)/pitch;
        if(row!=(drag_y-top)/pitch || (y-top)%pitch>=hit_height || (drag_y-top)%pitch>=hit_height)return;
        if(mode==MENU){menu_focus=MENU_FOCUS_LIST;select_rom(page+row);}
        else if(mode==PAUSED) {
            if(pause_top+row+first<PAUSE_CHOICES){pause_selected=pause_top+row+first;pause_action(pause_selected);}
        }
        else {
#ifdef EMU_MENU_CHROME
            if(slot_top+row<slot_total) {
                slot_focus=0;
                slot_selected=slot_top+row;
                slot_delete_pending=0;
                slot_status=UI_STATES;
                redraw=1;
            }
#else
            slot_focus=0;
            slot_load(slot_top+row);
#endif
        }
    }
}
