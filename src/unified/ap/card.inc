/* Same drive convention as FL23, distinct slots. Never remove the selected valid slot. */
static u8 ext_drive;
static u32 ext_seen;
static const char *ext_file(u32 i){return i>=2?(i==3?"A1EXTB.CFG":"A1EXTA.CFG"):(i?"A1EX2B.CFG":"A1EX2A.CFG");}
int ext_available(void){
    if(!g_appfw_base || g_test_mode || g_fl_suspended || g_wake_pending || uprecap_is_busy() ||
       !fl_is_standby_scene(fn_scene()) || (fl_compute_flags()&(FL_SLEEP|FL_BURST|FL_RECORDING|FL_PRECAP)) ||
       g_fl_ui.opened || __atomic_load_n(&routing,__ATOMIC_ACQUIRE))return 0;
    u8 drive=fl_pick_card_drive();
    if(!ext_drive)ext_drive=drive;
    return drive && drive==ext_drive;
}
__attribute__((noinline)) int ext_read(u32 i,void *buf,u32 len){
    fl_fsys_open_fn fo=(fl_fsys_open_fn)dlsym(RTLD_DEFAULT,"Fsys_Open");
    fl_fsys_read_fn fr=(fl_fsys_read_fn)dlsym(RTLD_DEFAULT,"Fsys_Read");
    fl_fsys_close_fn fc=(fl_fsys_close_fn)dlsym(RTLD_DEFAULT,"Fsys_Close");
    if(!fo||!fr||!fc||i>3||!ext_drive||fl_pick_card_drive()!=ext_drive)return -1;
    char path[32];void *h=0;
    fl_build_slot_path(path,ext_drive,ext_file(i));
    ext_seen&=~(1u<<i);
    if(fo(path,&h,FL_FSYS_READ_FLAG)||!h)return 0;
    ext_seen|=1u<<i;
    u8 raw[53];
    i32 got=fr(h,raw,sizeof raw);
    if(fc(h)||got<0||len!=52)return -1;
    if(got!=52)return 0;
    memcpy(buf,raw,len);
    return 1;
}
__attribute__((noinline)) int ext_replace(u32 i,const void *buf,u32 len){
    fl_fsys_open_fn fo=(fl_fsys_open_fn)dlsym(RTLD_DEFAULT,"Fsys_Open");
    fl_fsys_write_fn fw=(fl_fsys_write_fn)dlsym(RTLD_DEFAULT,"Fsys_Write");
    fl_fsys_close_fn fc=(fl_fsys_close_fn)dlsym(RTLD_DEFAULT,"Fsys_Close");
    fl_fsys_flush_fn ff=(fl_fsys_flush_fn)dlsym(RTLD_DEFAULT,"Fsys_Flush");
    fl_fsys_rename_fn rn=(fl_fsys_rename_fn)dlsym(RTLD_DEFAULT,"Fsys_Rename");
    fl_fsys_remove_fn rm=(fl_fsys_remove_fn)dlsym(RTLD_DEFAULT,"Fsys_Remove");
    if(!fo||!fw||!fc||!ff||!rn||!rm||i>1||len!=52||!ext_available())return 0;
    char tmp[32],dst[32];void *h=0;
    fl_build_slot_path(tmp,ext_drive,"A1EX2.TMP");
    fl_build_slot_path(dst,ext_drive,ext_file(i));
    if(fo(tmp,&h,FL_FSYS_WRITE_TRUNC_FLAG)||!h)return 0;
    i32 n=fw(h,buf,len),flush=ff(h),close=fc(h);
    if(n!=52||flush||close||!ext_available()){(void)rm(tmp);return 0;}
    if((ext_seen&(1u<<i)) && rm(dst)){(void)rm(tmp);return 0;}
    if(rn(tmp,ext_file(i))){(void)rm(tmp);return 0;}
    return 1;
}
