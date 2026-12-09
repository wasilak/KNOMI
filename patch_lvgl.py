# Pre-build script: fixes lv_scr_load_anim() in the LVGL copy PlatformIO
# downloaded. Without it, an instant screen change (time == 0) during a
# running fade leaves disp->prev_scr and disp->scr_to_load set, LVGL keeps
# treating a screen animation as active, and touch input stays dead.
#  1. lvgl PR #4487 (early return for the current/pending screen); upstream
#     since 8.3.11, so only applied when missing.
#  2. clear prev_scr/scr_to_load on the immediate-load shortcut; still
#     missing in 8.4.0.
# Idempotent: a patched file is left alone.
import os
Import("env")

path = os.path.join(env.subst("$PROJECT_LIBDEPS_DIR"), env.subst("$PIOENV"),
                    "lvgl", "src", "core", "lv_disp.c")


def replace_once(src, old, new):
    if src.count(old) != 1:
        raise SystemExit("patch_lvgl.py: anchor not found in %s: %r" % (path, old))
    return src.replace(old, new)


if not os.path.isfile(path):
    print("patch_lvgl.py: WARNING: %s not found yet, LVGL screen-load fix NOT applied" % path)
else:
    src = open(path, encoding="utf-8").read()
    if "KNOMI_PATCHED" not in src:
        if "if(act_scr == new_scr || d->scr_to_load == new_scr)" not in src:
            src = replace_once(src,
                "    if(d->scr_to_load && act_scr != d->scr_to_load) {",
                "    if(act_scr == new_scr || d->scr_to_load == new_scr) {\n"
                "        return;\n"
                "    }\n\n"
                "    if(d->scr_to_load) {")
        src = replace_once(src,
            "    if(time == 0 && delay == 0) {\n        scr_load_internal(new_scr);\n",
            "    if(time == 0 && delay == 0) {\n"
            "        scr_load_internal(new_scr);\n"
            "        /* KNOMI_PATCHED: no screen animation is running any more */\n"
            "        d->scr_to_load = NULL;\n"
            "        d->prev_scr = NULL;\n")
        open(path, "w", encoding="utf-8").write(src)
        print("patch_lvgl.py: patched", path)
