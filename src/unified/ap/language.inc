/* Check the same live language slot and active resource bank as the menu. */
static u32 notice_locale(void) {
    if (!g_nr_lang_ptr || !g_nr_libobj_base || g_nr_libobj_base!=g_hud_libobj_base) return 34;
    u32 lang=__atomic_load_n(g_nr_lang_ptr,__ATOMIC_ACQUIRE);
    if(lang>=34 || !nr_active_font(0x02066000u+notice_faces[lang],notice_banks[lang]))return 34;
    return lang;
}
