#include "stdio.h" // sprintf
#include "ui/ui.h"
#include "knomi.h"
#include "moonraker.h"

/*!
 *  @param  symbol
 *          "": extrude
 *          "-": retract
 */
void extruder_action(const char* symbol) {
    uint16_t len_id = lv_roller_get_selected(ui_roller_set_extrude_length);
    uint16_t speed_id = lv_roller_get_selected(ui_roller_set_extrude_speed);
    const int16_t length[] = {
        EXTRUDE_MM_0, EXTRUDE_MM_1, EXTRUDE_MM_2, EXTRUDE_MM_3, EXTRUDE_MM_4
    };
    const int16_t speed[] = {
        EXTRUDE_MM_S_0, EXTRUDE_MM_S_1, EXTRUDE_MM_S_2, EXTRUDE_MM_S_3, EXTRUDE_MM_S_4
    };
    // one script ("%0A" = newline): no gap between M83 and the move, and the
    // printer's extrusion mode is restored afterwards
    char buf[160];
    snprintf(buf, sizeof(buf),
        "SAVE_GCODE_STATE NAME=_KNOMI_EXTRUDE%%0AM83%%0AG1 E%s%d F%d%%0ARESTORE_GCODE_STATE NAME=_KNOMI_EXTRUDE",
        symbol, length[len_id], MMS_TO_MMM(speed[speed_id]));
    moonraker.post_gcode_to_queue(buf);
}

void lv_btn_extruder_extrude(lv_event_t * e) {
    extruder_action(""); // no "+": a query string decodes it to a space
}
void lv_btn_extruder_retract(lv_event_t * e) {
    extruder_action("-");
}
