/*
 * This software is released under GPL. If you don't know what that is
 * immediately point your webbrowser to  http://www.gnu.org and read
 * all about it.
 *
 * The short version: You can modify the sources for your own purposes
 * but you must include the new sources if you distribute a derived work.
 *
 * (C) 2002, 2003, 2004, 2005, 2006, 2009 Jens M Andreasen <ja@linux.nu>
 *     2009 James Morris <james@jwm-art.net>
 *
 *
 *
 *    (
 *     )
 *   c[]
 *
 *
 */

#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include <gtk/gtk.h>
#include <jack/ringbuffer.h>

/* G_APPLICATION_DEFAULT_FLAGS was added in GLib 2.74 */
#if !GLIB_CHECK_VERSION(2, 74, 0)
#define G_APPLICATION_DEFAULT_FLAGS G_APPLICATION_FLAGS_NONE
#endif

#include "mx44.h"
#include "stateio.h"
#include <math.h>
// hint_t groups
#define MISC 0
#define ENV1 1 /* time  */
#define ENV2 2 /* level */
#define ENV3 3 /* other */
#define MOD1 4 /* phase */
#define MOD2 5 /* amplitude */
#define FREQ 6
#define BIAS 7

#define DELAY 8
#define DIST 9
#define LFO 10

#define CSZ 15 // cell size
//static char * widget_theme = "/usr/share/themes/Ia Ora One/gtk-2.0/gtkrc";


extern Mx44state *      mx44;

static Mx44patch *      mx44patch;      // Stored patches
static char*            mx44patchNo;    // index of patch in use
static Mx44patch*       mx44tmpPatch;   // UI-side shadow (mx44->uiPatch)

/* Finding 4: helpers that write to uiPatch AND queue the change for the JACK thread */
static void _ui_s16(int ch, int16_t *field, int16_t val) {
    *field = val;
    if (!mx44->param_rb) return;
    mx44_param_msg_t m;
    m.channel = (uint8_t)ch;
    m.size    = 2;
    m.offset  = (uint16_t)((char *)field - (char *)&mx44->uiPatch[ch]);
    m.value   = val;
    jack_ringbuffer_write(mx44->param_rb, (const char *)&m, sizeof(m));
}
static void _ui_u8(int ch, uint8_t *field, uint8_t val) {
    *field = val;
    if (!mx44->param_rb) return;
    mx44_param_msg_t m;
    m.channel = (uint8_t)ch;
    m.size    = 1;
    m.offset  = (uint16_t)((char *)field - (char *)&mx44->uiPatch[ch]);
    m.value   = (int16_t)val;
    jack_ringbuffer_write(mx44->param_rb, (const char *)&m, sizeof(m));
}
static void _ui_patch(int ch, const Mx44patch *src) {
    mx44->uiPatch[ch] = *src;
    if (!mx44->param_rb) return;
    mx44_param_msg_t hdr = {0, (uint8_t)ch, 0, 0};
    jack_ringbuffer_write(mx44->param_rb, (const char *)&hdr, sizeof(hdr));
    jack_ringbuffer_write(mx44->param_rb, (const char *)src, sizeof(Mx44patch));
}

static int midichannel = 0;
static int group,bank,patch;
static int patch_change =1;

static int saving;
static int copied = 0;

static const char *op_label[]= {
    "Op 1",
    "Op 2",
    "Op 3",
    "Op 4",
    NULL
};

static const char *od_tips []= {
    "1st",
    "2nd",
    "3rd",
    "4th",
    "5th",
    "6th",
    "7th",
    "8th",
    NULL
};

static const char *temp_tips [] = {
    " Even Tempered (Hammond Tonewheel) ",
    " Well Tempered (Werckmeister IV) ",
    " Mean Tone (Italian Renaisance Cembalo) ",
    " Natural Open D (Modern Indian Shruti) "
};

static const char *shruti_tips [] = {
    /* "'D' tonica (Sa)",  */
    " pythagorean limma | minor diatonic semitone (ri)",
    " minor- | major whole tone (RI)",
    " pythagorean- | just minor third (ga)",
    " just- | pythagorean major third (GA)",
    " perfect- | acute fourth (MA)",
    " just- | pythagorean tritonus (ma)",
    /* "'A' perfect fifth (Pa)",   */
    " pythagorean- | just minor sixth (da)",
    " just- | pythagorean major sixth (DA)",
    " pythagorean- | just minor seventh (ni)",
    " just- | pythagorean major seventh (NI)"
};


static GtkWidget        *window1 = 0, *scale_table;
static GtkWidget        *patchname = 0;
static GtkWidget        *patch_group_1 = 0;
static GtkWidget        *patch_group_2 = 0;
static GtkWidget        *bank_entry = 0, *patch_entry = 0;
static GtkAdjustment    *midichannel_spinner_adj = 0;
static GtkAdjustment    *spin_adj = 0;
static GtkToggleButton  *savebutton = 0;

static struct {
    _Atomic(Mx44patch *) tmp;  /* written by JACK thread, read by GTK thread */
    _Atomic int channel;       /* written by JACK thread, read by GTK thread */
    int number;                /* GTK thread only */
} newpatch;


typedef struct _hint {
    int op;
    int group;
    int index;
    float min;
    float max;
    char * spinlabel;

} hint_t;

static struct mx44patch_edit {
    GtkWidget *pm[4][4]; // [destination] [source]
    GtkWidget *am[4][4];
    GtkWidget *mix[4][2]; // [op] [level/balance]

    GtkWidget *env_level[4][8]; // [op] [stage]
    GtkWidget *env_time[4][8];

    GtkWidget *wheelbutton[4][2];

    GtkWidget *copybutton[4];
    GtkWidget *pastebutton[4];

    GtkWidget *od[4][8];
    GtkWidget *od_group[4];
    GtkWidget *wawebutton[4];
    GtkWidget *lowpassbutton[4];
    GtkWidget *waweshapebutton[4];
    GtkWidget *phasefollowkeybutton[4];
    GtkWidget *magicbutton[4];
    GtkWidget *expressionbutton[4];

    GtkWidget *harmonic[4];
    GtkWidget *detune[4];
    GtkWidget *intonation[4][2];


    GtkWidget *velocityfollow[4];
    // key bias
    GtkWidget *breakpoint[4];    // [op]
    GtkWidget *keybias[4][2];    // [op][hi/lo value]
    // env keyfollow
    GtkWidget *keyfollow[4][2]; // [op][attack/sustain-loop]
    // key velocity
    GtkWidget *velocity[4]; // [op]

    GtkWidget *phase[4][2]; // [op][offset/velocityfollow]

    GtkWidget *temperament[7];
    GtkWidget *shruti[10];

    //GtkWidget  *mod_delay; // delay for am/pm
    //GtkWidget  *mod_keyfollow; // keyfollow
    //GtkWidget  *delay_table;
    //GtkWidget  *
    //GtkWidget  *
    //GtkWidget  *
    //  GtkWidget *spinbutton[4];
    // GtkWidget *spinlabel[4];


    GtkWidget *common_spinbutton;
    GtkWidget *common_spinlabel;
    GtkWidget *common_oplabel;

    GtkWidget *monobutton;
    GtkWidget *lfo[6];
    GtkWidget *lfo_button[2];


    GtkWidget *window;
    GtkWidget *table[4];
    GtkWidget *canvas;
    int op;

} ed;


typedef struct {
    short  pm[4];
    short  am[4];
    short mix[2];
    short  env_level[8];
    short  env_time[8];
    short harmonic;
    short intonation[2];
    short detune;
    short velocityfollow;
    unsigned char od;
    unsigned char button;
    short breakpoint;
    short keybias[2];
    short keyfollow[2];
    short velocity;
    short phase[2];
} mx44op_copypaste_buf;

static mx44op_copypaste_buf mx44op_buf;

static
void set_value(GtkRange* range,double value) {
    if(range) {
        GtkAdjustment *adj = gtk_range_get_adjustment(range);
        gtk_adjustment_set_value(adj,value);
    }

}


static
void set_widgets(Mx44patch *tmp_patch,int channel,int patchNumber) {
    int i, op;

    patch_change = 1;

    if(midichannel == -1) {
        midichannel = channel;
        gtk_adjustment_set_value((GtkAdjustment*)midichannel_spinner_adj,midichannel+1);
    }
    //if(midichannel != channel)    return;

    tmp_patch = tmp_patch + channel;


    if( patchNumber != -1) {
        group = patchNumber >= 64;
        bank  = (patchNumber & 0x03F)>>3;
        patch = patchNumber & 0x07;

        gtk_drop_down_set_selected(GTK_DROP_DOWN(bank_entry), (guint)bank);

        gtk_drop_down_set_selected(GTK_DROP_DOWN(patch_entry), (guint)patch);

        if(group)
            gtk_check_button_set_active(GTK_CHECK_BUTTON(patch_group_2), TRUE);
        else
            gtk_check_button_set_active(GTK_CHECK_BUTTON(patch_group_1), TRUE);



    }

    //set_value((GtkRange*)ed.mod_delay , tmp_patch->mod_delay/320.0);
    gtk_editable_set_text (GTK_EDITABLE (patchname), tmp_patch->name);
    //printf("name: %s\n", tmp_patch->name);
    for(op = 0; op < 4; ++op) {

        for(i=0; i < 4; ++i) {
            set_value((GtkRange*)ed.pm[op][i], tmp_patch->pm[op][i]/320.0);
            set_value((GtkRange*)ed.am[op][i], tmp_patch->am[op][i]/320.0);
        }
        set_value((GtkRange*)ed.mix[op][0], tmp_patch->mix[op][0]/320.0);
        set_value((GtkRange*)ed.mix[op][1], tmp_patch->mix[op][1]/177.0);

        for(i=0; i < 8; ++i) {
            set_value((GtkRange*)ed.env_level[op][i], tmp_patch->env_level[op][i]/80.0);
            set_value((GtkRange*)ed.env_time[op][i], tmp_patch->env_time[op][i]/320.0);
        }

        gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.od[op][tmp_patch->od[op]&0x07]), TRUE);
        set_value((GtkRange*)ed.harmonic[op], tmp_patch->harmonic[op]/128.0);

        //if(tmp_patch->detune[op] <0)
        set_value((GtkRange*)ed.detune[op], tmp_patch->detune[op]/100.0);
        //else
        //set_value((GtkRange*)ed.detune[op] , pow(tmp_patch->detune[op],1.0/3.0)/3.2);
        set_value((GtkRange*)ed.intonation[op][0], tmp_patch->intonation[op][0]/327.6);
        set_value((GtkRange*)ed.intonation[op][1], tmp_patch->intonation[op][1]/327.6);

        set_value((GtkRange*)ed.velocityfollow[op], tmp_patch->velocityfollow[op]/320.0);
        set_value((GtkRange*)ed.breakpoint[op], tmp_patch->breakpoint[op]);
        set_value((GtkRange*)ed.keybias[op][1], -sqrt(tmp_patch->keybias[op][0]));
        set_value((GtkRange*)ed.keybias[op][0], -sqrt(tmp_patch->keybias[op][1]));
        set_value((GtkRange*)ed.keyfollow[op][0], tmp_patch->keyfollow[op][0]/320.0);
        set_value((GtkRange*)ed.keyfollow[op][1], tmp_patch->keyfollow[op][1]/320.0);
        set_value((GtkRange*)ed.velocity[op], tmp_patch->velocity[op]/320.0);
        set_value((GtkRange*)ed.phase[op][0], tmp_patch->phase[op][0]/320.0);
        set_value((GtkRange*)ed.phase[op][1], tmp_patch->phase[op][1]/320.0);

        if(tmp_patch->button[op]&WAWEBUTTON)
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.wawebutton[op]), TRUE);
        else
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.wawebutton[op]), FALSE);

        if(tmp_patch->button[op]&WHEELBUTTON)
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.wheelbutton[op][0]), TRUE);
        else
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.wheelbutton[op][0]), FALSE);

        if(tmp_patch->button[op]&LOWPASSBUTTON)
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.lowpassbutton[op]), TRUE);
        else
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.lowpassbutton[op]), FALSE);

        if(tmp_patch->button[op]&WAWESHAPEBUTTON)
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.waweshapebutton[op]), TRUE);
        else
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.waweshapebutton[op]), FALSE);

        if(tmp_patch->button[op]&PHASEFOLLOWKEYBUTTON)
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.phasefollowkeybutton[op]), TRUE);
        else
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.phasefollowkeybutton[op]), FALSE);

        if(tmp_patch->button[op]&MAGICBUTTON)
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.magicbutton[op]), TRUE);
        else
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.magicbutton[op]), FALSE);

        if(tmp_patch->button[op]&EXPRESSIONBUTTON)
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.expressionbutton[op]), TRUE);
        else
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.expressionbutton[op]), FALSE);

    }
    for(i = 0; i<6; ++i)
        set_value((GtkRange*)ed.lfo[i], tmp_patch->lfo[i]/320.0);

    for(i = 0; i<2; ++i)
        if(tmp_patch->lfo_button[i])
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.lfo_button[i]), TRUE);
        else
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.lfo_button[i]), FALSE);

    if(mx44->monomode[channel])
        gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (ed.monobutton), TRUE);
    else
        gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (ed.monobutton), FALSE);

    patch_change = 0;
}


void setwidgets(Mx44patch *tmp_patch,int channel,int patchNumber) {
    //  printf("channel: %d midichannel: %d\n",channel,midichannel);
    if(channel == midichannel) {
        newpatch.tmp = tmp_patch;
        newpatch.channel = channel;
    }
}


static
int check_patch(void* data) {
    if(mx44->patchNo[midichannel] != newpatch.number) {
        newpatch.number = mx44->patchNo[midichannel];
        set_widgets(newpatch.tmp, newpatch.channel, newpatch.number);
    }
    return 1;
}


// unique widget names
static char * name_n() {
    static int n =0;
    char tmp[64];
    sprintf(tmp,"%s%d","widget_",n++);
    return strdup(tmp);
}


static
void line(GtkWidget *table,int x,int y,int width,int height) {
    char*name;
    GtkWidget *line = gtk_separator_new (GTK_ORIENTATION_HORIZONTAL);
    name = name_n();
    gtk_widget_set_name (line, name);
    g_object_ref (line);
    g_object_set_data_full (G_OBJECT (ed.window), name, line,
                            (GDestroyNotify) g_object_unref);
    gtk_widget_set_visible(line, TRUE);
    gtk_grid_attach (GTK_GRID (table), line, x, y, width, height);

}


static
GtkWidget *label(GtkWidget *table,int x,int y,int width,char*text) {
    //text= "";
    GtkWidget *label = gtk_label_new (text);
    gtk_widget_set_name (label, text);
    g_object_ref (label);
    g_object_set_data_full (G_OBJECT (table), text, label,
                            (GDestroyNotify) g_object_unref);
    gtk_widget_set_visible(label, TRUE);

    gtk_grid_attach (GTK_GRID (table), label, x, y, width, 1);
    /*
    {
      //gtk_widget_set_visible(label, TRUE);
      GtkRequisition rq;
      gtk_widget_size_request ((GtkWidget *)label,
    		     &rq);

      printf("h: %d w: %d \n",rq.height,rq.width);
    }
    */
    gtk_widget_set_sensitive (label, FALSE);
    gtk_label_set_justify (GTK_LABEL (label), GTK_JUSTIFY_LEFT);
    gtk_widget_set_halign (label, GTK_ALIGN_START);

    return label;
}


static
int  on_focus( GtkRange *range, hint_t* hint) {
    GtkAdjustment *adj  = gtk_range_get_adjustment(range);
    if(patch_change)
        return 0;
    if(spin_adj != adj) {
        spin_adj = adj;
        /*
        gtk_label_set_text((GtkLabel*)ed.spinlabel[hint->op],hint->spinlabel);
        gtk_spin_button_set_adjustment( (GtkSpinButton*)ed.spinbutton[hint->op], adj);
        gtk_spin_button_set_value ((GtkSpinButton*)ed.spinbutton[hint->op],gtk_adjustment_get_value(adj));

             */
        gtk_label_set_text((GtkLabel*)ed.common_spinlabel,hint->spinlabel);
        if(hint->op <0)
            gtk_label_set_text((GtkLabel*)ed.common_oplabel,"Mx44");
        else
            gtk_label_set_text((GtkLabel*)ed.common_oplabel,op_label[hint->op]);
        gtk_spin_button_set_adjustment( (GtkSpinButton*)ed.common_spinbutton, adj);
        gtk_spin_button_set_value ((GtkSpinButton*)ed.common_spinbutton,gtk_adjustment_get_value(adj));
    }
    return 0;
}


static
int  on_range( GtkRange *range, hint_t* hint) {
    if(patch_change)
        return 1;
    on_focus(range,hint);
    gtk_widget_grab_focus((GtkWidget*)ed.common_spinbutton);

    return 0;
}


static
void on_value_changed( GtkAdjustment *adj, hint_t* hint) {
    double value = gtk_adjustment_get_value(adj);
    if(patch_change)
        return;
    if(spin_adj != adj) {
        spin_adj = adj;
        /*
        gtk_label_set_text((GtkLabel*)ed.spinlabel[hint->op],hint->spinlabel);
        gtk_spin_button_set_adjustment( (GtkSpinButton*)ed.spinbutton[hint->op],
        adj);
             */
        //gtk_label_set_text((GtkLabel*)ed.common_spinlabel,hint->spinlabel);
        //gtk_spin_button_set_adjustment( (GtkSpinButton*)ed.common_spinbutton,adj);
    }

    switch(hint->group) {
    case MISC:
        if(hint->index == 0) // phase init
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].phase[hint->op][0], value * 320);
        else if(hint->index == 1) // phase velocity
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].phase[hint->op][1], value * 320);
        else if(hint->index == 2) // velocity sensitivity
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].velocity[hint->op], value * 320);
        else if(hint->index == 3) // output volume
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].mix[hint->op][0], value * 320);
        else if(hint->index == 4)  // output balance
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].mix[hint->op][1], value * 177);
        break;
    case ENV1: // envelope time
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].env_time[hint->op][hint->index], value * 320);
        break;
    case ENV2: // envelope level
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].env_level[hint->op][hint->index], value * 80);
        break;
    case ENV3:
        if(hint->index == 0) // attacktime velocityfollow
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].velocityfollow[hint->op], value * 320);
        else if(hint->index == 1) // attack/release keyfollow
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].keyfollow[hint->op][0], value * 320);
        else if(hint->index == 2) // sustainloop keyfollow
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].keyfollow[hint->op][1], value * 320);
        break;
    case FREQ:
        if(hint->index == 0) // frequency course
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].harmonic[hint->op], value * 128);
        else if(hint->index == 2) // frequency offset
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].detune[hint->op], value * 100);
        else if(hint->index == 3) // intonation amount
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].intonation[hint->op][0], value * 327.6);
        else if(hint->index == 4) // intonation decay
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].intonation[hint->op][1], value * 327.6);
        break;
    case BIAS:
        if(hint->index == 0) // breakpoint
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].breakpoint[hint->op], value);
        else if(hint->index == 1) // bias low
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].keybias[hint->op][1], value * value);
        else if(hint->index == 2) // bias high
            _ui_s16(midichannel, &mx44tmpPatch[midichannel].keybias[hint->op][0], value * value);
        break;
    case MOD1:
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].pm[hint->op][hint->index], value * 320);
        break;
    case MOD2:
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].am[hint->op][hint->index], value * 320);
        break;
    case DELAY:
        puts("no delay yet");
        break;
    case DIST:
        puts("no overdrive yet");
        break;
    case LFO:
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].lfo[hint->index], value * 320);
        break;
    }
    if (copied && hint->group != DELAY && hint->group != DIST && hint->group != LFO) {
        gtk_widget_set_sensitive((GtkWidget*)ed.copybutton[hint->op], TRUE);
        gtk_widget_set_sensitive((GtkWidget*)ed.pastebutton[hint->op], TRUE);
    }
}


/*
static
void on_delay( GtkAdjustment *adj, hint_t* hint)
{
  double value = gtk_adjustment_get_value(adj);
  printf("delay: %f\n",value);
  switch(((int)hint))
    {
    case 0:
      mx44tmpPatch[ midichannel ].mod_delay = value * 320;
      break;

    case 1:
      mx44tmpPatch[ midichannel ].mod_keyfollow = value * 320;
      break;
    }
}
*/


static void on_motion_enter(GtkEventControllerMotion *motion, double x, double y, hint_t *hint) {
    GtkRange *range = GTK_RANGE(gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(motion)));
    on_range(range, hint);
}

static void on_focus_enter(GtkEventControllerFocus *focus, hint_t *hint) {
    GtkRange *range = GTK_RANGE(gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(focus)));
    on_focus(range, hint);
}

static void on_click_released(GtkGestureClick *gesture, int n_press, double x, double y, hint_t *hint) {
    GtkRange *range = GTK_RANGE(gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture)));
    on_range(range, hint);
}


static
GtkWidget *scale(GtkWidget *table,int x,int y,int width,int height,
                 float min, float max,int op,int group,int groupindex,char*help) {
    GtkAdjustment *adj;
    GtkWidget *widget;
    hint_t *hint = malloc(sizeof(hint_t));


    char*name = name_n();

    hint->spinlabel=help;
    hint->op = op;
    hint->group = group;
    hint->index = groupindex;
    hint->min = min;
    hint->max = max;

    adj = (GtkAdjustment*)gtk_adjustment_new (0, min, max, 0.1,
          1.0, 0.0);

    g_signal_connect (adj, "value_changed",
                      G_CALLBACK(on_value_changed), hint);


    if(width > height) {
        //widget = gtk_hscrollbar_new (GTK_ADJUSTMENT (adj));
        widget = gtk_scale_new (GTK_ORIENTATION_HORIZONTAL, GTK_ADJUSTMENT (adj));
    } else {
        //widget = gtk_vscrollbar_new (GTK_ADJUSTMENT (adj));
        widget = gtk_scale_new (GTK_ORIENTATION_VERTICAL, GTK_ADJUSTMENT (adj));
        gtk_range_set_inverted ((GtkRange*)widget, 1);
    }

    GtkEventController *motion = gtk_event_controller_motion_new();
    g_signal_connect(motion, "enter", G_CALLBACK(on_motion_enter), hint);
    gtk_widget_add_controller(widget, motion);

    GtkEventController *focus_ctrl = gtk_event_controller_focus_new();
    g_signal_connect(focus_ctrl, "enter", G_CALLBACK(on_focus_enter), hint);
    gtk_widget_add_controller(widget, focus_ctrl);

    GtkGesture *click = gtk_gesture_click_new();
    g_signal_connect(click, "released", G_CALLBACK(on_click_released), hint);
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(click));

    gtk_widget_set_name (widget,name);
    g_object_ref (widget);
    g_object_set_data_full (G_OBJECT (ed.window),name, widget,
                            (GDestroyNotify) g_object_unref);
    gtk_widget_set_visible(widget, TRUE);
    gtk_grid_attach (GTK_GRID (table), widget, x, y, width, height);
    gtk_widget_set_hexpand(widget, TRUE);
    gtk_widget_set_vexpand(widget, TRUE);
    gtk_scale_set_draw_value (GTK_SCALE (widget), FALSE);
    gtk_scale_set_has_origin (GTK_SCALE (widget), FALSE);
    if (min < 0.0f && max > 0.0f) {
        GtkPositionType pos = (width > height) ? GTK_POS_BOTTOM : GTK_POS_RIGHT;
        gtk_scale_add_mark (GTK_SCALE (widget), 0.0, pos, NULL);
    }
    return widget;
}


static
void mk_envelope(GtkWidget *table,int x,int y,int op,char*name) {
    int h = 8;
    int i;
    int index = 0;
    int size = 6;
    char*time_help[]= {"  attack time 1","  attack time 2","  attack time 3","  attack time 4",
                       "  sustainloop time 1","  sustainloop time 2",
                       "  release time 1","  release time 2"
                      };
    char*level_help[]= {"  startlevel","  attack level 1","  attack level 2","  attack level 3",
                        "  sustainloop level 1","  sustainloop level 2",
                        "  release level 1","  release level 2"
                       };

    for(i = 0; i<4; ++i,--h) {
        //printf("index: %d\n",index);
        ed.env_time[op][index] = scale(table,x+i+1,y+h,size-1,1,
                                       0,100,op,ENV1,index,time_help[index]);
        if(i)
            ed.env_level[op][index] = scale(table,x+i+size-1,y+h+1,1,size -2,
                                            0,100,op,ENV2,index,level_help[index]);
        else
            ed.env_level[op][index] = scale(table,x,y+h,1,size -2,
                                            0,100,op,ENV2,index,level_help[index]);

        index++;
    }

    label(table,h-2,i,size+6,name);

    while(h-->0) {
        ++i;
        //printf("index: %d\n",index);
        ed.env_time[op][index] = scale(table,x+i+1,y+h,size-1,1,
                                       0,100,op,ENV1,index,time_help[index ]);

        if(h>1)
            ed.env_level[op][index] = scale(table,x+i+size-1,y+h+1,1,size -2,
                                            0,100,op,ENV2,index,level_help[index ]);
        else if(h == 1)
            ed.env_level[op][index+1] = scale(table,x+i+size,y+h,1,size -2,
                                              0,100,op,ENV2,index+1,level_help[index ]);
        index++;
    }

    ed.velocityfollow[op] = scale(table,
                                  6+x,12+y,3,1,
                                  0,100,op,ENV3,0,"  attacktime velocityfollow");
    label(ed.table[op],9+x,10+y,5,"Keyfollow");
    ed.keyfollow[op][0] = scale(table,
                                9+x,9+y,3,1,
                                0,100,op,ENV3,1,"  attack/release keyfollow");
    ed.keyfollow[op][1] = scale(table,
                                10+x,8+y,3,1,
                                0,100,op,ENV3,2,"  sustainloop keyfollow");
}



static
void mk_patchbay(GtkWidget *table,int x,int y,int op,char*name) {

    int i;
    char*am_help[]= {"  op 1 amplitude modulation","  op 2 amplitude modulation",
                     "  op 3 amplitude modulation","  op 4 amplitude modulation"
                    };
    char*pm_help[]= {"  op 1 phase modulation","  op 2 phase modulation",
                     "  op 3 phase modulation","  op 4 phase modulation"
                    };
    for(i = 0; i<8; ++i) {
        int x2=0;

        if(i&2) {
            x2 = 2;
        }

        if(i&1) {
            ed.am[op][i>>1] = scale(table,x+x2,y+i,4,1,
                                    -100,100,op,MOD2,i>>1,am_help[i>>1]);
        } else {
            ed.pm[op][i>>1] = scale(table,x+x2,y+i,4,1,
                                    -100,100,op,MOD1,i>>1,pm_help[i>>1]);
        }
    }
    label(table,x,y+2,3," fm");
    label(table,x,y+3,3," am");
}


static
GtkWidget* tab_label(GtkWidget *window,char *name) {
    GtkWidget *label;
    label = gtk_label_new (name);
    g_object_ref (label);
    g_object_set_data_full (G_OBJECT (window), name_n(), label,
                            (GDestroyNotify) g_object_unref);
    gtk_widget_set_visible(label, TRUE);
    return label;
}


static
void on_od_clicked (GtkButton *button,
                    void*  user_data) {
    int value = ((long)user_data)&0x0F;
    int op = ((long)user_data)>>4;
    _ui_u8(midichannel, &mx44tmpPatch[midichannel].od[op], (uint8_t)value);
    gtk_widget_set_sensitive((GtkWidget*)ed.copybutton[op], TRUE);
    if (copied)
        gtk_widget_set_sensitive((GtkWidget*)ed.pastebutton[op], TRUE);
}


static
void on_temperament_clicked (GtkButton *button,
                             void*  user_data) {
    int value = (intptr_t)user_data;
    mx44->temperament = value;
//  printf("temperament: %d\n",value);
}


static
void on_shruti_button_clicked (GtkCheckButton *button,
                               void*  user_data) {
    int data = (intptr_t)user_data;
    int tmp = 0;
    //  printf("%d\n",data);
    if(gtk_check_button_get_active(GTK_CHECK_BUTTON(ed.shruti[data])))
        tmp = 1;

    data +=1;
    data += (data > 6);
//  printf("shruti[%d] = %d\n",data,tmp);
    mx44->shruti[data] = tmp;

}


static
void on_lfo_button_clicked (GtkCheckButton *button,
                            void*  user_data) {

    if(button == (GtkCheckButton*)ed.lfo_button[0])
        _ui_u8(midichannel, (uint8_t*)&mx44tmpPatch[midichannel].lfo_button[0],
               gtk_check_button_get_active(button));
    else if(button == (GtkCheckButton*)ed.lfo_button[1])
        _ui_u8(midichannel, (uint8_t*)&mx44tmpPatch[midichannel].lfo_button[1],
               gtk_check_button_get_active(button));
}


static
void on_button_clicked (GtkCheckButton *button,
                        void*  user_data) {
    int op = ((long)user_data)&0x0F;
    int number = ((long)user_data)>>4;
    uint8_t b = mx44tmpPatch[midichannel].button[op];
    _ui_u8(midichannel, (uint8_t*)&mx44tmpPatch[midichannel].button[op],
           gtk_check_button_get_active(button) ? (b | number) : (b & ~number));
    gtk_widget_set_sensitive((GtkWidget*)ed.copybutton[op], TRUE);
    if (copied)
        gtk_widget_set_sensitive((GtkWidget*)ed.pastebutton[op], TRUE);
}


static
void  patch_changed(void) {
    int midipatch = group*64+bank*8+patch;
    if(midipatch < 0 || midipatch > 127)
        return;
    mx44patchNo [midichannel] = midipatch;
    newpatch.number = midipatch;
    if(patch_change)
        return;

    if(!saving)
        if(midichannel != -1) {

            //puts("patch_changed");

            _ui_patch(midichannel, &mx44patch[midipatch]);

            set_widgets(mx44tmpPatch,midichannel,-1);
        }

}


static
void on_patch_group_1_clicked (GtkCheckButton *button,
                               void*  user_data) {
    if (!gtk_check_button_get_active(button)) return;
    group = 0;
    patch_changed();
    int i;
    for (i = 0; i < 4; ++i) {
        gtk_widget_set_sensitive((GtkWidget*)ed.copybutton[i],  TRUE);
        if (copied)
            gtk_widget_set_sensitive((GtkWidget*)ed.pastebutton[i], TRUE);
    }
}


static
void on_patch_group_2_clicked (GtkCheckButton *button,
                               void* user_data) {
    if (!gtk_check_button_get_active(button)) return;
    group = 1;
    patch_changed();
    int i;
    for (i = 0; i < 4; ++i) {
        gtk_widget_set_sensitive((GtkWidget*)ed.copybutton[i],  TRUE);
        if (copied)
            gtk_widget_set_sensitive((GtkWidget*)ed.pastebutton[i], TRUE);
    }
}


static
void on_bank_entry_changed (GtkDropDown *combo,
                            GParamSpec *pspec,
                            void* user_data) {
    bank = (int)gtk_drop_down_get_selected(combo);
    patch_changed();
}


static
void on_patch_entry_changed (GtkDropDown *combo,
                             GParamSpec *pspec,
                             void* user_data) {
    patch = (int)gtk_drop_down_get_selected(combo);
    patch_changed();
}


static
void on_save_button_toggled (GtkToggleButton *togglebutton,
                             void* user_data) {

    if(gtk_toggle_button_get_active(togglebutton))
        saving = TRUE;
    else {
        if(savebutton) {
            printf("patch: %i channel %i\n",mx44patchNo [midichannel],midichannel);
            strncpy(mx44tmpPatch[midichannel].name,
                    gtk_editable_get_text(GTK_EDITABLE(patchname)),
                    sizeof(mx44tmpPatch[midichannel].name) - 1);
            mx44tmpPatch[midichannel].name[sizeof(mx44tmpPatch[midichannel].name) - 1] = '\0'; /* Finding 6 */
            mx44patch[(unsigned)mx44patchNo[midichannel]]
                = mx44tmpPatch[midichannel];
        }

        saving = FALSE;
    }

    savebutton = togglebutton;

}

static
void on_copy_button_pressed (GtkButton * button,
                             void * user_data) {
    if (midichannel == -1)
        return;
    int op = ((long)user_data)>>4;

    int i;

    for (i = 0; i < 8; ++i) {
        mx44op_buf.env_level[i] = mx44tmpPatch[midichannel].env_level[op][i];
        mx44op_buf.env_time[i] =  mx44tmpPatch[midichannel].env_time[op][i];
    }
    for (i = 0; i < 4; ++i) {
        mx44op_buf.pm[i] = mx44tmpPatch[midichannel].pm[op][i];
        mx44op_buf.am[i] = mx44tmpPatch[midichannel].am[op][i];
    }
    for (i = 0; i < 2; ++i) {
        mx44op_buf.mix[i] =        mx44tmpPatch[midichannel].mix[op][i];
        mx44op_buf.intonation[i] = mx44tmpPatch[midichannel].intonation[op][i];
        mx44op_buf.keybias[i] =    mx44tmpPatch[midichannel].keybias[op][i];
        mx44op_buf.keyfollow[i] =  mx44tmpPatch[midichannel].keyfollow[op][i];
        mx44op_buf.phase[i] =      mx44tmpPatch[midichannel].phase[op][i];
    }
    mx44op_buf.harmonic =       mx44tmpPatch[midichannel].harmonic[op];
    mx44op_buf.detune =         mx44tmpPatch[midichannel].detune[op];
    mx44op_buf.velocityfollow = mx44tmpPatch[midichannel].velocityfollow[op];
    mx44op_buf.od =             mx44tmpPatch[midichannel].od[op];
    mx44op_buf.button =         mx44tmpPatch[midichannel].button[op];
    mx44op_buf.breakpoint =     mx44tmpPatch[midichannel].breakpoint[op];
    mx44op_buf.velocity =       mx44tmpPatch[midichannel].velocity[op];

    gtk_widget_set_sensitive((GtkWidget*)button, FALSE);

    for (i = 0; i < 4; ++i) {
        if (i == op)
            gtk_widget_set_sensitive((GtkWidget*)ed.pastebutton[op],FALSE);
        else {
            gtk_widget_set_sensitive((GtkWidget*)ed.pastebutton[i], TRUE);
            gtk_widget_set_sensitive((GtkWidget*)ed.copybutton[i],  TRUE);
        }
    }
    copied = 1;
}


static
void on_paste_button_pressed (GtkButton * button,
                              void * user_data) {
    if (midichannel == -1)
        return;
    int op = ((long)user_data)>>4;
    int i;
    for (i = 0; i < 8; ++i) {
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].env_level[op][i], mx44op_buf.env_level[i]);
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].env_time[op][i],  mx44op_buf.env_time[i]);
    }
    for (i = 0; i < 4; ++i) {
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].pm[op][i], mx44op_buf.pm[i]);
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].am[op][i], mx44op_buf.am[i]);
    }
    for (i = 0; i < 2; ++i) {
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].mix[op][i],        mx44op_buf.mix[i]);
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].intonation[op][i], mx44op_buf.intonation[i]);
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].keybias[op][i],    mx44op_buf.keybias[i]);
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].keyfollow[op][i],  mx44op_buf.keyfollow[i]);
        _ui_s16(midichannel, &mx44tmpPatch[midichannel].phase[op][i],      mx44op_buf.phase[i]);
    }
    _ui_s16(midichannel, &mx44tmpPatch[midichannel].harmonic[op],       mx44op_buf.harmonic);
    _ui_s16(midichannel, &mx44tmpPatch[midichannel].detune[op],         mx44op_buf.detune);
    _ui_s16(midichannel, &mx44tmpPatch[midichannel].velocityfollow[op], mx44op_buf.velocityfollow);
    _ui_u8 (midichannel, &mx44tmpPatch[midichannel].od[op],             mx44op_buf.od);
    _ui_u8 (midichannel, (uint8_t*)&mx44tmpPatch[midichannel].button[op], mx44op_buf.button);
    _ui_s16(midichannel, &mx44tmpPatch[midichannel].breakpoint[op],     mx44op_buf.breakpoint);
    _ui_s16(midichannel, &mx44tmpPatch[midichannel].velocity[op],       mx44op_buf.velocity);

    set_widgets(mx44tmpPatch,midichannel,mx44patchNo[midichannel]);

    gtk_widget_set_sensitive((GtkWidget*)ed.copybutton[op],  FALSE);
    gtk_widget_set_sensitive((GtkWidget*)ed.pastebutton[op], FALSE);

}


static
void on_esc_save_button_pressed (GtkButton *button,
                                 void* user_data) {
    GtkToggleButton *sb = savebutton;
    savebutton = 0;
    if(sb)
        gtk_toggle_button_set_active(sb,FALSE);
}


static
void on_monobutton_toggled (GtkToggleButton *togglebutton,
                            void* user_data) {
    mx44->monomode[midichannel] = gtk_toggle_button_get_active(togglebutton);
}


static
void on_ch_combo(GtkDropDown *combo, GParamSpec *pspec, void* user_data) {
    midichannel = (int)gtk_drop_down_get_selected(combo);
    set_widgets(mx44tmpPatch, midichannel, mx44patchNo[midichannel]);
    newpatch.number = mx44->patchNo[midichannel];
}


static
GtkWidget* create_window (int has_rc) {

    GtkWidget  *frame,*basetable = 0;

    ed.window = gtk_window_new ();

    /* Compact CSS: GTK4 Adwaita has larger minimum sizes than GTK2.
     * Reduce scale/checkbutton/button sizes to restore GTK2 proportions.
     * Unchecked indicators are made transparent so they don't show as gray
     * squares; only checked/active buttons show a filled indicator. */
    {
        static const char compact_css[] =
            /* ── Trough ────────────────────────────────────────────────────────
             * GTK4 Adwaita uses alpha(currentColor,0.15) for the trough and a
             * gradient background-image for the highlight — both near-white or
             * accented.  GTK2 had a thin (~4 px), uniform medium-gray trough.
             * background-image:none is essential to kill the Adwaita gradient. */
            "scale trough { min-height:2px; min-width:2px;"
            "  background-color:#c0c0c0; background-image:none;"
            "  border-radius:1px; border:none; outline:none; }"
            /* Lock trough size on hover — Adwaita can increase min-height on :hover */
            "scale trough:hover         { min-height:2px; min-width:2px;"
            "  background-color:#c0c0c0; background-image:none; }"
            "scale.vertical trough:hover { min-height:2px; min-width:2px;"
            "  background-color:#c0c0c0; background-image:none; }"
            /* Suppress both 'highlight' (GTK ≥ 4.8 Adwaita) and 'fill'
             * (older builds) sub-nodes so no accent stripe shows. */
            "scale trough highlight { background-color:#c0c0c0;"
            "  background-image:none; border-radius:2px; }"
            "scale trough fill      { background-color:#c0c0c0;"
            "  background-image:none; border-radius:2px; }"
            "scale.vertical trough highlight { background-color:#c0c0c0;"
            "  background-image:none; }"
            "scale.vertical trough fill      { background-color:#c0c0c0;"
            "  background-image:none; }"
            /* ── Slider thumb ───────────────────────────────────────────────────
             * Plain gray circle matching GTK2.  border-color is set on every
             * pseudo-class so Adwaita's accent-color border never shows through. */
            "scale slider { min-height:14px; min-width:14px; margin:-6px;"
            "  background-color:#f0f0f0; background-image:none;"
            "  border:1px solid #909090; border-radius:50%; box-shadow:none; }"
            "scale slider:hover  { min-height:14px; min-width:14px; margin:-6px;"
            "  background-color:#ffffff; background-image:none;"
            "  border:1px solid #707070; box-shadow:none; }"
            "scale slider:active { min-height:14px; min-width:14px; margin:-6px;"
            "  background-color:#d8d8d8; background-image:none;"
            "  border:1px solid #606060; box-shadow:none; }"
            /* Kill focus-ring on the slider and on the scale track itself. */
            "scale slider:focus { border:1px solid #909090;"
            "  box-shadow:none; outline:none; }"
            "scale:focus slider  { border:1px solid #909090;"
            "  box-shadow:none; outline:none; }"
            "scale         { padding:0px; outline:none; }"
            "scale:hover   { padding:0px; outline:none; }"
            "scale:focus        { padding:0px; outline:none; }"
            "scale:focus-within { padding:0px; outline:none; }"
            /* ── Checkbuttons ──────────────────────────────────────────────── */
            "checkbutton check { min-width:10px; min-height:10px; border-radius:2px; }"
            "checkbutton:not(:checked) check { background-color:transparent; }"
            "checkbutton:hover  check { min-width:10px; min-height:10px; }"
            "checkbutton:active check { min-width:10px; min-height:10px; }"
            "checkbutton.radio check { border-radius:50%; }"
            "checkbutton               { padding:0px; min-height:0px; min-width:0px; }"
            "checkbutton:hover         { padding:0px; min-height:0px; min-width:0px; }"
            "checkbutton:active        { padding:0px; min-height:0px; min-width:0px; }"
            "checkbutton:focus         { padding:0px; min-height:0px; min-width:0px; outline:none; }"
            "checkbutton:focus-visible { padding:0px; min-height:0px; min-width:0px; outline:none; }"
            /* ── Buttons — lock sizes in all states to prevent layout shifts ── */
            "button               { padding:1px 3px; min-height:0px; min-width:0px; }"
            "button:hover         { padding:1px 3px; min-height:0px; min-width:0px; }"
            "button:active        { padding:1px 3px; min-height:0px; min-width:0px; }"
            "button:focus         { padding:1px 3px; min-height:0px; min-width:0px; }"
            "button:focus-visible { padding:1px 3px; min-height:0px; min-width:0px; outline:none; }"
            /* ── Spinbutton ───────────────────────────────────────────────── */
            "spinbutton              { padding:1px; min-height:0px; }"
            "spinbutton:hover        { padding:1px; min-height:0px; }"
            "spinbutton:focus        { padding:1px; min-height:0px; }"
            "spinbutton:focus-within { padding:1px; min-height:0px; }"
            "spinbutton > text              { padding:0px; min-height:0px; }"
            "spinbutton > text:focus        { padding:0px; min-height:0px; }"
            "spinbutton > text:focus-within { padding:0px; min-height:0px; }"
            "spinbutton button              { min-width:12px; padding:0px 2px; min-height:0px; }"
            "spinbutton button:hover        { min-width:12px; padding:0px 2px; min-height:0px; }"
            "spinbutton button:active       { min-width:12px; padding:0px 2px; min-height:0px; }"
            "spinbutton button:focus        { min-width:12px; padding:0px 2px; min-height:0px; }"
            "spinbutton button:focus-visible{ min-width:12px; padding:0px 2px; min-height:0px; }"
            /* ── Entry / Dropdown ─────────────────────────────────────────── */
            "entry              { min-height:0px; }"
            "entry:focus        { min-height:0px; }"
            "entry:hover        { min-height:0px; }"
            "entry:focus-within { min-height:0px; }"
            "dropdown              { min-height:0px; }"
            "dropdown:hover        { min-height:0px; }"
            "dropdown:focus        { min-height:0px; }"
            "dropdown:focus-within { min-height:0px; }"
            "dropdown > button              { padding:1px 4px; min-height:0px; }"
            "dropdown > button:hover        { padding:1px 4px; min-height:0px; }"
            "dropdown > button:active       { padding:1px 4px; min-height:0px; }"
            "dropdown > button:focus        { padding:1px 4px; min-height:0px; }"
            "dropdown > button:focus-visible{ padding:1px 4px; min-height:0px; }"
            /* In homogeneous grids GtkSeparator fills its entire allocated cell
             * with background-color, producing a gray patch. Replace the fill
             * with a 1 px border so only the line itself is visible. */
            "separator.horizontal { background-color:transparent; min-height:0px;"
            "  border-top:1px solid rgba(0,0,0,0.2); padding:0px; }"
            "separator.vertical   { background-color:transparent; min-width:0px;"
            "  border-left:1px solid rgba(0,0,0,0.2); padding:0px; }"
            /* ── Frame borders — prevent hover from changing border thickness ── */
            "frame > border       { padding:0px; }"
            "frame > border:hover { padding:0px; }"
            /* ── Boxes — prevent hover from adding padding (e.g. ch_box) ─────── */
            "box       { padding:0px; }"
            "box:hover { padding:0px; }"
            /* Center-reference tick marks on bipolar sliders */
            "scale marks indicator { background-color:#808080;"
            "  background-image:none; border-radius:0; }"
            "scale.vertical marks.left indicator,"
            "scale.vertical marks.right indicator"
            "  { min-height:1px; min-width:6px; }"
            "scale.horizontal marks.top indicator,"
            "scale.horizontal marks.bottom indicator"
            "  { min-height:6px; min-width:1px; }";
        GtkCssProvider *css = gtk_css_provider_new();
#if GTK_CHECK_VERSION(4, 12, 0)
        gtk_css_provider_load_from_string(css, compact_css);
#else
        G_GNUC_BEGIN_IGNORE_DEPRECATIONS
        gtk_css_provider_load_from_data(css, compact_css, -1);
        G_GNUC_END_IGNORE_DEPRECATIONS
#endif
        gtk_style_context_add_provider_for_display(
            gdk_display_get_default(),
            GTK_STYLE_PROVIDER(css),
            GTK_STYLE_PROVIDER_PRIORITY_USER);
        g_object_unref(css);
    }

    char *name = name_n();

    gtk_widget_set_margin_start(ed.window, 1);
    gtk_widget_set_margin_end(ed.window, 1);
    gtk_widget_set_margin_top(ed.window, 1);
    gtk_widget_set_margin_bottom(ed.window, 1);
    gtk_window_set_title (GTK_WINDOW (ed.window), "Mx44.2");

    window1=ed.window;
    gtk_widget_set_name (ed.window, name);
    g_object_set_data (G_OBJECT (ed.window), name, ed.window);

    {
        GtkWidget *patch_table,*fx_table;

        GtkWidget *bank_combo;
        GtkWidget *patch_combo;

        GtkWidget *save_button;

        GtkWidget *esc_save_button;

        GtkWidget *ch_combo;

        basetable = gtk_grid_new();


        g_object_ref (basetable);
        gtk_widget_set_visible(basetable, TRUE);

        patch_table = gtk_grid_new();
        gtk_grid_set_row_homogeneous(GTK_GRID(patch_table), TRUE);
        gtk_grid_set_column_homogeneous(GTK_GRID(patch_table), TRUE);
        g_object_ref (patch_table);
        g_object_set_data_full (G_OBJECT (window1), "patch_table", patch_table,
                                (GDestroyNotify) g_object_unref);
        gtk_widget_set_visible(patch_table, TRUE);

        gtk_grid_attach (GTK_GRID (basetable), patch_table, 0, 1, 2, 1);


        patch_group_1 = gtk_check_button_new();
        patch_group_2 = gtk_check_button_new();
        gtk_check_button_set_group(GTK_CHECK_BUTTON(patch_group_2), GTK_CHECK_BUTTON(patch_group_1));

        g_object_ref (patch_group_1);
        g_object_set_data_full (G_OBJECT (window1), "patch_group_1", patch_group_1,
                                (GDestroyNotify) g_object_unref);
        gtk_widget_set_visible(patch_group_1, TRUE);

        gtk_grid_attach (GTK_GRID (patch_table), patch_group_1, 1, 0, 2, 1);

        gtk_widget_set_tooltip_text (patch_group_1, "patch group 1");

        g_object_ref (patch_group_2);
        g_object_set_data_full (G_OBJECT (window1), "patch_group_2", patch_group_2,
                                (GDestroyNotify) g_object_unref);
        gtk_widget_set_visible(patch_group_2, TRUE);
        gtk_grid_attach (GTK_GRID (patch_table), patch_group_2, 3, 0, 2, 1);

        gtk_widget_set_tooltip_text (patch_group_2, "patch group 2");

        {
            static const char *bank_strings[] = {
                "A", "B", "C", "D", "E", "F", "G", "H", NULL
            };
            bank_combo = gtk_drop_down_new_from_strings(bank_strings);
        }
        g_object_ref (bank_combo);
        g_object_set_data_full (G_OBJECT (window1), "bank_combo", bank_combo,
                                (GDestroyNotify) g_object_unref);
        gtk_widget_set_tooltip_text (bank_combo, "bank selection");
        gtk_grid_attach (GTK_GRID (patch_table), bank_combo, 5, 0, 4, 1);
        gtk_widget_set_hexpand(bank_combo, TRUE);
        gtk_widget_set_focusable (bank_combo, TRUE);
        gtk_drop_down_set_selected(GTK_DROP_DOWN(bank_combo), 0);

        bank_entry = bank_combo;

        {
            static const char *patch_strings[] = {
                "1", "2", "3", "4", "5", "6", "7", "8", NULL
            };
            patch_combo = gtk_drop_down_new_from_strings(patch_strings);
        }
        g_object_ref (patch_combo);
        g_object_set_data_full (G_OBJECT (window1), "patch_combo", patch_combo,
                                (GDestroyNotify) g_object_unref);
        gtk_grid_attach (GTK_GRID (patch_table), patch_combo, 9, 0, 4, 1);
        gtk_widget_set_hexpand(patch_combo, TRUE);
        gtk_drop_down_set_selected(GTK_DROP_DOWN(patch_combo), 0);

        patch_entry = patch_combo;

        gtk_widget_set_tooltip_text (patch_combo, "patch selection");

        patchname = gtk_entry_new();
        gtk_entry_set_max_length(GTK_ENTRY(patchname),31);
        g_object_ref (patchname);
        g_object_set_data_full (G_OBJECT (window1), "patchname", patchname,
                                (GDestroyNotify) g_object_unref);
        gtk_widget_set_visible(patchname, TRUE);
        gtk_widget_set_tooltip_text(patchname, get_patch_filename());
        gtk_grid_attach (GTK_GRID (patch_table), patchname, 13, 0, 14, 1);
        gtk_widget_set_hexpand(patchname, TRUE);

        save_button = gtk_toggle_button_new_with_label ("SAVE");
        g_object_ref (save_button);
        g_object_set_data_full (G_OBJECT (window1), "save_button", save_button,
                                (GDestroyNotify) g_object_unref);
        gtk_widget_set_visible(save_button, TRUE);
        gtk_grid_attach (GTK_GRID (patch_table), save_button, 27, 0, 4, 1);
        gtk_widget_set_hexpand(save_button, TRUE);
        gtk_widget_set_tooltip_text (save_button,
                                     "select patch to save in, then release button");


        esc_save_button = gtk_button_new_with_label ("Esc");
        g_object_ref (esc_save_button);
        g_object_set_data_full (G_OBJECT (window1), "esc_save_button", esc_save_button,
                                (GDestroyNotify) g_object_unref);
        gtk_widget_set_visible(esc_save_button, TRUE);
        gtk_grid_attach (GTK_GRID (patch_table), esc_save_button, 31, 0, 3, 1);
        gtk_widget_set_tooltip_text (esc_save_button, "cancel save procedure");

        //--

        ed.common_oplabel = tab_label(ed.window, "Mx44");
        gtk_label_set_justify (GTK_LABEL (ed.common_oplabel), GTK_JUSTIFY_LEFT);
        gtk_widget_set_halign (ed.common_oplabel, GTK_ALIGN_START);
        gtk_widget_set_size_request (ed.common_oplabel,20, -1);
        gtk_grid_attach (GTK_GRID (patch_table), ed.common_oplabel, 36, 0, 3, 1);
        gtk_widget_set_hexpand(ed.common_oplabel, TRUE);
        gtk_widget_set_vexpand(ed.common_oplabel, TRUE);
        gtk_widget_set_visible(ed.common_oplabel, TRUE);


        ed.common_spinbutton = gtk_spin_button_new (GTK_ADJUSTMENT (NULL), 1, 2);
        g_object_ref(ed.common_spinbutton);
        gtk_spin_button_set_numeric ((GtkSpinButton*)ed.common_spinbutton,1 );
        gtk_editable_set_alignment (GTK_EDITABLE(ed.common_spinbutton), 1.0f);
        gtk_widget_set_size_request (ed.common_spinbutton,80, -1);
        g_object_set(G_OBJECT(ed.common_spinbutton), "width-chars", 9, NULL);
        gtk_widget_set_visible(ed.common_spinbutton, TRUE);
        gtk_grid_attach (GTK_GRID (patch_table), ed.common_spinbutton, 39, 0, 5, 1);


        ed.common_spinlabel = tab_label(ed.window, "  (C) Jens M Andreasen, 2009");
        gtk_label_set_xalign (GTK_LABEL (ed.common_spinlabel), 0.0);
        gtk_widget_set_halign (ed.common_spinlabel, GTK_ALIGN_START);
        gtk_label_set_single_line_mode (GTK_LABEL (ed.common_spinlabel), TRUE);
        gtk_label_set_ellipsize (GTK_LABEL (ed.common_spinlabel), PANGO_ELLIPSIZE_END);
        gtk_widget_set_hexpand (ed.common_spinlabel, FALSE);
        gtk_widget_set_overflow (ed.common_spinlabel, GTK_OVERFLOW_HIDDEN);
        /* cols 44-58: after spinbutton, within the main area (patch_table no longer spans fx_frame col) */
        gtk_grid_attach (GTK_GRID (patch_table), ed.common_spinlabel, 44, 0, 15, 1);
        gtk_widget_set_visible(ed.common_spinlabel, TRUE);

        // ----

        ed.monobutton = gtk_toggle_button_new_with_label ("M");

        g_object_ref (ed.monobutton);
        g_object_set_data_full (G_OBJECT (window1), "monobutton", ed.monobutton,
                                (GDestroyNotify) g_object_unref);


        // ----

        {
            static const char *ch_strings[] = {
                "Ch 1", "Ch 2", "Ch 3", "Ch 4", "Ch 5", "Ch 6", "Ch 7", "Ch 8",
                "Ch 9", "Ch10", "Ch11", "Ch12", "Ch13", "Ch14", "Ch15", "Ch16", NULL
            };
            ch_combo = gtk_drop_down_new_from_strings(ch_strings);
        }
        g_object_ref (ch_combo);
        g_object_set_data_full (G_OBJECT (window1), "ch_combo", ch_combo,
                                (GDestroyNotify) g_object_unref);
        gtk_widget_set_focusable (ch_combo, TRUE);
        gtk_widget_set_visible (ch_combo, TRUE);
        gtk_widget_set_hexpand (ch_combo, TRUE);
        gtk_drop_down_set_selected(GTK_DROP_DOWN(ch_combo), 0);


        g_signal_connect (ch_combo, "notify::selected",
                          G_CALLBACK (on_ch_combo), NULL);


        g_signal_connect (bank_combo, "notify::selected",
                          G_CALLBACK (on_bank_entry_changed),
                          NULL);
        g_signal_connect (patch_entry, "notify::selected",
                          G_CALLBACK (on_patch_entry_changed),
                          NULL);
        g_signal_connect (save_button, "toggled",
                          G_CALLBACK (on_save_button_toggled),
                          NULL);
        g_signal_connect (esc_save_button, "clicked",
                          G_CALLBACK (on_esc_save_button_pressed),
                          NULL);

        g_signal_connect (ed.monobutton, "toggled",
                          G_CALLBACK (on_monobutton_toggled),
                          NULL);

        g_signal_connect (patch_group_1, "toggled",
                          G_CALLBACK (on_patch_group_1_clicked),
                          NULL);
        g_signal_connect (patch_group_2, "toggled",
                          G_CALLBACK (on_patch_group_2_clicked),
                          NULL);


        gtk_widget_grab_focus((GtkWidget*)ed.common_spinbutton);

        {
            GtkWidget *widget;
            widget = gtk_frame_new(NULL);
            gtk_widget_set_margin_start(widget, 1);
            gtk_widget_set_margin_end(widget, 1);
            gtk_widget_set_margin_top(widget, 1);
            gtk_widget_set_margin_bottom(widget, 1);
            gtk_widget_set_visible(widget, TRUE);

            //gtk_container_set_border_width (GTK_CONTAINER (ed.table[ed.op]), 6);



            scale_table = gtk_grid_new();
            g_object_ref (scale_table);
            g_object_set_data_full (G_OBJECT (window1), "scale_table", scale_table,
                                    (GDestroyNotify) g_object_unref);
            gtk_widget_set_visible(scale_table, TRUE);
            gtk_frame_set_child (GTK_FRAME (widget), scale_table);


            gtk_grid_attach (GTK_GRID (basetable), widget, 0, 3, 2, 1);

            widget = gtk_frame_new(NULL);
            gtk_widget_set_margin_start(widget, 2);
            gtk_widget_set_margin_end(widget, 2);
            gtk_widget_set_margin_top(widget, 2);
            gtk_widget_set_margin_bottom(widget, 2);
            gtk_widget_set_visible(widget, TRUE);

            //label(scale_table,0,0,9,"Temperament");



            fx_table = gtk_grid_new();
            gtk_grid_set_row_homogeneous(GTK_GRID(fx_table), TRUE);
            gtk_grid_set_column_homogeneous(GTK_GRID(fx_table), TRUE);
            g_object_ref (fx_table);
            g_object_set_data_full (G_OBJECT (window1), "fx_table", fx_table,
                                    (GDestroyNotify) g_object_unref);
            gtk_widget_set_visible(fx_table, TRUE);
            gtk_widget_set_margin_start(fx_table, 6);
            gtk_widget_set_margin_end(fx_table, 6);
            gtk_widget_set_margin_top(fx_table, 6);
            gtk_widget_set_margin_bottom(fx_table, 6);
            gtk_widget_set_size_request(fx_table, 130, -1);
            gtk_frame_set_child (GTK_FRAME (widget), fx_table);

            gtk_grid_attach (GTK_GRID (basetable), widget, 2, 0, 1, 3);

            /* Ch selector: wrap in a stretch box so the box height is driven by
             * the fx_frame row allocation, not by ch_combo's hover-state size. */
            {
                GtkWidget *ch_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
                gtk_widget_set_hexpand(ch_box, TRUE);
                gtk_widget_set_vexpand(ch_box, TRUE);
                gtk_widget_set_halign(ch_box, GTK_ALIGN_FILL);
                gtk_widget_set_valign(ch_box, GTK_ALIGN_FILL);
                gtk_widget_set_halign(ch_combo, GTK_ALIGN_FILL);
                gtk_widget_set_valign(ch_combo, GTK_ALIGN_CENTER);
                gtk_widget_set_vexpand(ch_combo, FALSE);
                gtk_box_append(GTK_BOX(ch_box), ch_combo);
                gtk_grid_attach(GTK_GRID(basetable), ch_box, 2, 1, 1, 1);
            }

            {
                int i;
                for (i=0; i < 3; ++i)
                    line(fx_table,1,0+i,3,1);
            }

            /* rate and amount sliders (rows 3-4, height=2) */
            ed.lfo[0] = scale(fx_table,
                              1,3,1,2,
                              0,100,-1,LFO,0,"  LFO rate 1");
            ed.lfo[1] = scale(fx_table,
                              2,3,1,2,
                              0,100,-1,LFO,1,"  LFO rate 2");
            ed.lfo[2] = scale(fx_table,
                              4,3,1,2,
                              0,100,-1,LFO,2,"  LFO amount 1");
            ed.lfo[3] = scale(fx_table,
                              5,3,1,2,
                              0,100,-1,LFO,3,"  LFO amount 2");
            /* Sync/Wheel (rows 5-6) */
            label(fx_table,1,5,4," Sync");
            label(fx_table,1,6,4," Wheel");

            //-------------

            widget = gtk_check_button_new();
            g_object_ref(widget);
            g_object_set_data_full (G_OBJECT (window1), "loopbutton", widget,
                                    (GDestroyNotify) g_object_unref);

            g_signal_connect (widget, "toggled",
                              G_CALLBACK (on_lfo_button_clicked),
                              NULL);

            gtk_widget_set_visible(widget, TRUE);
            gtk_grid_attach (GTK_GRID (fx_table), widget, 0, 5, 1, 1);
            gtk_widget_set_size_request (widget, CSZ, CSZ);

            ed.lfo_button[0] = widget;
            //-------------

            widget = gtk_check_button_new();
            g_object_ref(widget);
            g_object_set_data_full (G_OBJECT (window1), "touchbutton", widget,
                                    (GDestroyNotify) g_object_unref);
            g_signal_connect (widget, "toggled",
                              G_CALLBACK (on_lfo_button_clicked),
                              GINT_TO_POINTER(1));
            gtk_widget_set_visible(widget, TRUE);
            gtk_grid_attach (GTK_GRID (fx_table), widget, 0, 6, 1, 1);
            gtk_widget_set_size_request (widget, CSZ, CSZ);

            /* time sliders above toolbar (rows 7-8) */
            ed.lfo[4] = scale(fx_table,
                              0,7,5,1,
                              0,100,-1,LFO,4,"  LFO time 1");
            ed.lfo[5] = scale(fx_table,
                              1,8,5,1,
                              0,100,-1,LFO,5,"  LFO time 2");

            ed.lfo_button[1] = widget;
            //---------------
            {
                int i;
                for (i=0; i < 10; ++i)
                    line(fx_table,1,22+i,3,1);
            }
        }
    }


    gtk_window_set_child (GTK_WINDOW (ed.window), basetable);

    for(ed.op = 0; op_label[ed.op]; ++ed.op) {

        name = name_n();
        ed.table[ed.op] = gtk_grid_new();
        gtk_grid_set_row_homogeneous(GTK_GRID(ed.table[ed.op]), TRUE);
        gtk_grid_set_column_homogeneous(GTK_GRID(ed.table[ed.op]), TRUE);


        gtk_widget_set_name (ed.table[ed.op], name);
        g_object_ref (ed.table[ed.op]);

        g_object_set_data_full (G_OBJECT (ed.window), name, ed.table[ed.op],
                                (GDestroyNotify) g_object_unref);


        mk_envelope(ed.table[ed.op],0,0,ed.op," Envelope  time / level");

        label(ed.table[ed.op],13,7,4," Wheel");

        ed.wheelbutton[ed.op][0] = gtk_check_button_new();
        g_object_ref(ed.wheelbutton[ed.op][0]);
        g_object_set_data_full (G_OBJECT (window1), "wheelbutton", ed.wheelbutton[ed.op][0],
                                (GDestroyNotify) g_object_unref);
        g_signal_connect (ed.wheelbutton[ed.op][0], "toggled",
                          G_CALLBACK (on_button_clicked),
                          (NULL+(WHEELBUTTON<<4))+ed.op);
        gtk_widget_set_tooltip_text (ed.wheelbutton[ed.op][0], "modulation source");
        gtk_widget_set_visible(ed.wheelbutton[ed.op][0], TRUE);
        gtk_grid_attach (GTK_GRID (ed.table[ed.op]), ed.wheelbutton[ed.op][0], 12, 7, 1, 1);
        gtk_widget_set_size_request (ed.wheelbutton[ed.op][0], CSZ, CSZ);


        label(ed.table[ed.op],0,1,5,"Keybias");
        ed.breakpoint[ed.op] = scale(ed.table[ed.op],
                                     0,0,5,1,
                                     0,128,ed.op,BIAS,0, "  bias breakpoint");
        ed.keybias[ed.op][0] = scale(ed.table[ed.op],
                                     0,2,1,4,
                                     -100,0,ed.op,BIAS,1,"  bias low");
        ed.keybias[ed.op][1] = scale(ed.table[ed.op],
                                     1,2,1,4,
                                     -100,0,ed.op,BIAS,2,"  bias high");



        label(ed.table[ed.op],0,14,3,"Phase");
        ed.phase[ed.op][0] = scale(ed.table[ed.op],
                                   2,11,1,4,
                                   0,100,ed.op,MISC,0,"  phase init");
        ed.phase[ed.op][1] = scale(ed.table[ed.op],
                                   3,11,1,4,
                                   0,100,ed.op,MISC,1,"  phase velocity / keyfollow");

        label(ed.table[ed.op],6,14,5,"Velocity");
        ed.velocity[ed.op] = scale(ed.table[ed.op],
                                   4,10,2,5,
                                   -100,100,ed.op,MISC,2,"  velocity sensitivity");

        label(ed.table[ed.op],15,13,3,"Out");
        ed.mix[ed.op][0] = scale(ed.table[ed.op],
                                 14,9,1,5,
                                 0,100,ed.op,MISC,3,"  output volume");
        ed.mix[ed.op][1] = scale(ed.table[ed.op],
                                 12,14,5,1,
                                 -180,180,ed.op,MISC,4,"  output balance");

        ed.expressionbutton[ed.op] = gtk_check_button_new();
        g_object_ref(ed.expressionbutton[ed.op]);
        gtk_widget_set_tooltip_text (ed.expressionbutton[ed.op], "expression-pedal inversion");
        gtk_widget_set_visible(ed.expressionbutton[ed.op], TRUE);
        g_object_set_data_full (G_OBJECT (window1), "expression", ed.expressionbutton[ed.op],
                                (GDestroyNotify) g_object_unref);
        gtk_grid_attach (GTK_GRID (ed.table[ed.op]), ed.expressionbutton[ed.op], 13, 13, 1, 1);
        gtk_widget_set_size_request (ed.expressionbutton[ed.op], CSZ, CSZ);

        g_signal_connect (ed.expressionbutton[ed.op], "toggled",
                          G_CALLBACK (on_button_clicked),
                          (NULL+(EXPRESSIONBUTTON<<4))+ed.op);



        /*----------------------------------------------------*/
        /*----------------------------------------------------*/
        /*----------------------------------------------------*/
        /*----------------------------------------------------*/
        /*----------------------------------------------------*/


        ed.copybutton[ed.op] = gtk_button_new_with_label ("C");
        g_object_ref(ed.copybutton[ed.op]);

        g_object_set_data_full (G_OBJECT (window1), "copy_button", ed.copybutton[ed.op],
                                (GDestroyNotify) g_object_unref);

        g_signal_connect (ed.copybutton[ed.op], "clicked",
                          G_CALLBACK(on_copy_button_pressed), (void*)((long)ed.op<<4));
        gtk_widget_set_visible(ed.copybutton[ed.op], TRUE);


        gtk_grid_attach (GTK_GRID (ed.table[ed.op]), ed.copybutton[ed.op], 10, 12, 1, 2);


        gtk_widget_set_tooltip_text (ed.copybutton[ed.op], "copy this op");

        ed.pastebutton[ed.op] = gtk_button_new_with_label ("P");
        g_object_ref(ed.pastebutton[ed.op]);

        /*
        g_object_set_data_full (G_OBJECT (window1), "paste_button", ed.pastebutton[ed.op],
                                (GDestroyNotify) g_object_unref);
        */
        g_signal_connect (ed.pastebutton[ed.op], "clicked",
                          G_CALLBACK(on_paste_button_pressed), (void*)((long)ed.op<<4));
        gtk_widget_set_visible(ed.pastebutton[ed.op], TRUE);

        gtk_grid_attach (GTK_GRID (ed.table[ed.op]), ed.pastebutton[ed.op], 11, 12, 1, 2);

        gtk_widget_set_tooltip_text (ed.pastebutton[ed.op], "paste to this op");

        gtk_widget_set_sensitive((GtkWidget*)ed.pastebutton[ed.op], FALSE);

        /*----------------------------------------------------*/
        /*----------------------------------------------------*/
        /*----------------------------------------------------*/
        /*----------------------------------------------------*/
        /*----------------------------------------------------*/




        {
            int x;

            for(x=0; x<8; ++x) {
                ed.od[ed.op][x] = gtk_check_button_new();
                if (x > 0)
                    gtk_check_button_set_group(GTK_CHECK_BUTTON(ed.od[ed.op][x]),
                                               GTK_CHECK_BUTTON(ed.od[ed.op][0]));
                g_object_ref (ed.od[ed.op][x]);

                g_object_set_data_full (G_OBJECT (window1), "wawe 0", ed.od[ed.op][x],
                                        (GDestroyNotify) g_object_unref);
                gtk_widget_set_tooltip_text (ed.od[ed.op][x], od_tips[x]);
                gtk_widget_set_size_request (ed.od[ed.op][x], CSZ, CSZ);
                gtk_widget_set_visible(ed.od[ed.op][x], TRUE);

                if(x <4)
                    gtk_grid_attach (GTK_GRID (ed.table[ed.op]), ed.od[ed.op][x], x+15, 0, 1, 1);
                else
                    gtk_grid_attach (GTK_GRID (ed.table[ed.op]), ed.od[ed.op][x], x+14, 1, 1, 1);


                g_signal_connect (ed.od[ed.op][x], "toggled",
                                  G_CALLBACK (on_od_clicked),
                                  (NULL+x)+(ed.op<<4));

            }

            ed.wawebutton[ed.op] = gtk_check_button_new();
            g_object_ref(ed.wawebutton[ed.op]);
            gtk_widget_set_tooltip_text (ed.wawebutton[ed.op], "cross mod");
            gtk_widget_set_visible(ed.wawebutton[ed.op], TRUE);
            g_object_set_data_full (G_OBJECT (window1), "complex", ed.wawebutton[ed.op],
                                    (GDestroyNotify) g_object_unref);
            gtk_grid_attach (GTK_GRID (ed.table[ed.op]), ed.wawebutton[ed.op], 20, 0, 1, 1);
            gtk_widget_set_size_request (ed.wawebutton[ed.op], CSZ, CSZ);

            g_signal_connect (ed.wawebutton[ed.op], "toggled",
                              G_CALLBACK (on_button_clicked),
                              (NULL+(WAWEBUTTON<<4))+ed.op);


            ed.lowpassbutton[ed.op] = gtk_check_button_new();
            g_object_ref(ed.lowpassbutton[ed.op]);
            gtk_widget_set_tooltip_text (ed.lowpassbutton[ed.op], "lowpass");
            gtk_widget_set_visible(ed.lowpassbutton[ed.op], TRUE);
            g_object_set_data_full (G_OBJECT (window1), "lowpass", ed.lowpassbutton[ed.op],
                                    (GDestroyNotify) g_object_unref);
            gtk_grid_attach (GTK_GRID (ed.table[ed.op]), ed.lowpassbutton[ed.op], 21, 0, 1, 1);
            gtk_widget_set_size_request (ed.lowpassbutton[ed.op], CSZ, CSZ);

            g_signal_connect (ed.lowpassbutton[ed.op], "toggled",
                              G_CALLBACK (on_button_clicked),
                              (NULL+(LOWPASSBUTTON<<4))+ed.op);


            ed.waweshapebutton[ed.op] = gtk_check_button_new();
            g_object_ref(ed.waweshapebutton[ed.op]);
            gtk_widget_set_tooltip_text (ed.waweshapebutton[ed.op], "env wave shaping");
            gtk_widget_set_visible(ed.waweshapebutton[ed.op], TRUE);

            g_object_set_data_full (G_OBJECT (window1), "waweshape", ed.waweshapebutton[ed.op],
                                    (GDestroyNotify) g_object_unref);
            gtk_grid_attach (GTK_GRID (ed.table[ed.op]), ed.waweshapebutton[ed.op], 14, 0, 1, 2);
            gtk_widget_set_size_request (ed.waweshapebutton[ed.op], CSZ, CSZ);

            g_signal_connect (ed.waweshapebutton[ed.op], "toggled",
                              G_CALLBACK (on_button_clicked),
                              (NULL+(WAWESHAPEBUTTON<<4))+ed.op);


            ed.phasefollowkeybutton[ed.op] = gtk_check_button_new();
            g_object_ref(ed.phasefollowkeybutton[ed.op]);
            gtk_widget_set_tooltip_text (ed.phasefollowkeybutton[ed.op], "phase follow key");
            gtk_widget_set_visible(ed.phasefollowkeybutton[ed.op], TRUE);

            g_object_set_data_full (G_OBJECT (window1), "complex", ed.phasefollowkeybutton[ed.op],
                                    (GDestroyNotify) g_object_unref);
            gtk_grid_attach (GTK_GRID (ed.table[ed.op]), ed.phasefollowkeybutton[ed.op], 3, 10, 1, 1);
            gtk_widget_set_size_request (ed.phasefollowkeybutton[ed.op], CSZ, CSZ);

            g_signal_connect (ed.phasefollowkeybutton[ed.op], "toggled",
                              G_CALLBACK (on_button_clicked),
                              (NULL+(PHASEFOLLOWKEYBUTTON<<4))+ed.op);


            ed.magicbutton[ed.op] = gtk_check_button_new();
            g_object_ref(ed.magicbutton[ed.op]);
            gtk_widget_set_tooltip_text (ed.magicbutton[ed.op], "internal detune");
            gtk_widget_set_visible(ed.magicbutton[ed.op], TRUE);

            g_object_set_data_full (G_OBJECT (window1), "magic", ed.magicbutton[ed.op],
                                    (GDestroyNotify) g_object_unref);
            gtk_grid_attach (GTK_GRID (ed.table[ed.op]), ed.magicbutton[ed.op], 21, 2, 1, 1);
            gtk_widget_set_size_request (ed.magicbutton[ed.op], CSZ, CSZ);

            g_signal_connect (ed.magicbutton[ed.op], "toggled",
                              G_CALLBACK (on_button_clicked),
                              (NULL+(MAGICBUTTON<<4))+ed.op);



            //label(ed.table[ed.op],15,1,3," Wawe &");

            label(ed.table[ed.op],16,2,4," Oscillator");
            ed.harmonic[ed.op] = scale(ed.table[ed.op],
                                       16,4,5,2,
                                       0,100,ed.op,FREQ,0,"  frequency multiplyer");

            ed.detune[ed.op] = scale(ed.table[ed.op],
                                     21,3,1,4,
                                     -100,100,ed.op,FREQ,2,"  frequency offset");

            ed.intonation[ed.op][0] = scale(ed.table[ed.op],
                                            15,2,1,4,
                                            -100,100,ed.op,FREQ,3,"  intonation amount");
            ed.intonation[ed.op][1] = scale(ed.table[ed.op],
                                            16,3,4,2,
                                            0,100,ed.op,FREQ,4,"  intonation decay");

        }

        mk_patchbay(ed.table[ed.op],16,7,ed.op,"Modulation");

        /* Create a Frame */
        frame = gtk_frame_new(NULL);
        //      gtk_container_add(GTK_CONTAINER(notebook), frame);

        switch(ed.op) {
        case 0:
            gtk_grid_attach (GTK_GRID (basetable), frame,
                             0, 0, 1, 1);
            gtk_widget_set_hexpand(frame, TRUE);
            gtk_widget_set_vexpand(frame, TRUE);
            break;

        case 1:
            gtk_grid_attach (GTK_GRID (basetable), frame,
                             1, 0, 1, 1);
            gtk_widget_set_hexpand(frame, TRUE);
            gtk_widget_set_vexpand(frame, TRUE);
            break;
        case 2:
            gtk_grid_attach (GTK_GRID (basetable), frame,
                             0, 2, 1, 1);
            gtk_widget_set_hexpand(frame, TRUE);
            gtk_widget_set_vexpand(frame, TRUE);
            break;
        case 3:
            gtk_grid_attach (GTK_GRID (basetable), frame,
                             1, 2, 1, 1);
            gtk_widget_set_hexpand(frame, TRUE);
            gtk_widget_set_vexpand(frame, TRUE);

        }

        /* Set the style of the frame */
        gtk_widget_set_margin_start(frame, 1);
        gtk_widget_set_margin_end(frame, 1);
        gtk_widget_set_margin_top(frame, 1);
        gtk_widget_set_margin_bottom(frame, 1);
        gtk_widget_set_visible(frame, TRUE);

        gtk_widget_set_margin_start(ed.table[ed.op], 6);
        gtk_widget_set_margin_end(ed.table[ed.op], 6);
        gtk_widget_set_margin_top(ed.table[ed.op], 6);
        gtk_widget_set_margin_bottom(ed.table[ed.op], 6);
        gtk_frame_set_child (GTK_FRAME (frame), ed.table[ed.op]);
        gtk_widget_set_visible(ed.table[ed.op], TRUE);

    }

    ///////////////////////////////////////////////////////////
    //////////////////////////////////////////////////////////
    {
        int x = 1;
        int t;
        label(scale_table,0,0,1," Temperament ");

        for(t=0; t < 4; ++t) {
            ed.temperament[t] = gtk_check_button_new();
            if (t > 0)
                gtk_check_button_set_group(GTK_CHECK_BUTTON(ed.temperament[t]),
                                           GTK_CHECK_BUTTON(ed.temperament[0]));
            g_object_ref (ed.temperament[t]);
            g_object_set_data_full (G_OBJECT (window1), "temperament",
                                    ed.temperament[t],
                                    (GDestroyNotify) g_object_unref);
            gtk_widget_set_tooltip_text (ed.temperament[t], temp_tips[t]);
            gtk_widget_set_visible(ed.temperament[t], TRUE);

            if(t < 3)
                gtk_grid_attach (GTK_GRID (scale_table), ed.temperament[t],
                                 x, 0, 1, 1);
            else
                gtk_grid_attach (GTK_GRID (scale_table), ed.temperament[t],
                                 x, 0, 2, 1);

            gtk_widget_set_size_request (ed.temperament[t], CSZ, CSZ);
            g_signal_connect (ed.temperament[t], "toggled",
                              G_CALLBACK (on_temperament_clicked),
                              (NULL+t));

            if (t == mx44->temperament)
                gtk_check_button_set_active(GTK_CHECK_BUTTON(ed.temperament[t]), TRUE);
            ++x;
        }
        x++;

        for ( t = 0; t < 10; ++t) {
            GtkWidget *gw;

            if (t == 0) {
                gw = label(scale_table, x, 0, 1, ":  D ");
                gtk_widget_set_tooltip_text (gw," tonica (SA)");
                gtk_widget_set_sensitive (gw, TRUE);
                ++x;
            } else if (t == 6) {
                gw = label(scale_table, x, 0, 1, " A ");
                gtk_widget_set_tooltip_text (gw," perfect fifth (PA)");
                gtk_widget_set_sensitive (gw, TRUE);
                ++x;
            }

            ed.shruti[t] = gtk_check_button_new();
            g_object_ref(ed.shruti[t]);
            g_object_set_data_full (G_OBJECT (window1), "", ed.shruti[t],
                                    (GDestroyNotify) g_object_unref);
            g_signal_connect (ed.shruti[t], "toggled",
                              G_CALLBACK (on_shruti_button_clicked),
                              NULL+t);
            gtk_widget_set_visible(ed.shruti[t], TRUE);

            if(t < 6)
                gtk_grid_attach (GTK_GRID (scale_table), ed.shruti[t],
                                 x, 0, 1, 1);
            else {
                gtk_grid_attach (GTK_GRID (scale_table), ed.shruti[t],
                                 x, 0, 2, 1);
                ++x;
            }
            gtk_widget_set_size_request (ed.shruti[t], CSZ, CSZ);
            gtk_widget_set_tooltip_text (ed.shruti[t], shruti_tips[t]);
            ++x;
        }

    }

    //set_widgets(mx44tmpPatch,midichannel,mx44patchNo[midichannel]);
    gtk_widget_set_visible(window1, TRUE);

    return NULL;
}


static void
on_app_activate (GtkApplication *app, gpointer user_data) {
    (void)user_data;

    create_window (FALSE);
    gtk_window_set_application (GTK_WINDOW (ed.window), app);

    set_widgets(mx44tmpPatch, 0, mx44patchNo[0]);

    int i, x;
    for (i = 0, x = 0; i < 12; ++i) {
        if (i == 0 || i == 7)
            continue;
        if (mx44->shruti[i])
            gtk_check_button_set_active (GTK_CHECK_BUTTON (ed.shruti[x]), TRUE);
        ++x;
    }
    g_timeout_add (50, check_patch, NULL);
    gtk_window_present (GTK_WINDOW (ed.window));
}

int
main_interface (int argc, char *argv[]) {
    mx44patch =   mx44->patch;
    mx44patchNo = mx44->patchNo;
    /* UI owns uiPatch; JACK thread owns tmpPatch (updated via param_rb) */
    memcpy(mx44->uiPatch, mx44->tmpPatch, sizeof(mx44->uiPatch));
    mx44tmpPatch = newpatch.tmp = mx44->uiPatch;

    memset(&mx44op_buf, 0, sizeof(mx44op_copypaste_buf));

    GtkApplication *app = gtk_application_new ("net.jwm-art.mx44",
                          G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect (app, "activate", G_CALLBACK (on_app_activate), NULL);
    int status = g_application_run (G_APPLICATION (app), argc, argv);
    g_object_unref (app);
    return status;
}
