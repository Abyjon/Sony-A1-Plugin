/* RT913, first dirty boundary. Do not restore the old selection over a
 * confirmed live one. No new file names, versions or storage primitives. */
static int import_base(u32 generation){
    FlUi *a=&g_fl_ui;
    if(a->first || g_fl_sd_saves)return 1;
    FlRecord slot[2]={{0}};
    int x=fl_storage_read(NULL,0,slot),y=fl_storage_read(NULL,1,slot+1);
    ++health.card_attempts;
    if(x<0 || y<0)return 0;
    FlUi copy;
    if(!fl_init(&copy,&fl23_at_publish.look[0],1))return io_failure(10,1);
    if(!fl_restore(&copy,x?slot:NULL,y?slot+1:NULL)){
        /* A split pair with the same generation or an exhausted generation
         * is not an empty card. Do not overwrite either side. */
        for(u32 i=0;i<2;i++){
            FlRecord *r=slot+i;
            if((i?y:x) && r->magic==FL_MAGIC && r->version==1 &&
               r->checksum==fl_crc(r,offsetof(FlRecord,checksum)) &&
               (r->generation>=~0u-1u || fl_restore(&copy,r,NULL)))
                return io_failure(10,2);
        }
        if(!g_fl_loaded_sd){health.card_result=2;g_fl_loaded_sd=1;}
        return 1;
    }
    if(copy.first>=~0u-generation-2u)return io_failure(10,3);
    if(a->generation!=generation || a->opened || !a->ready || a->flags ||
       !idle_boundary() || fl_compute_flags() || !fl_is_standby_scene(fn_scene()))
        return io_failure(11,1);
    FlState s=a->current;
    u32 mask=0;
    for(u32 i=0;i<3;i++)for(u32 k=0;k<8;k++){
        u32 bit=1u<<(i*8+k);
        if((changed&bit) || s.look[i].p[k]!=fl23_at_publish.look[i].p[k])continue;
        if(s.look[i].p[k]!=copy.draft.look[i].p[k]){
            s.look[i].p[k]=copy.draft.look[i].p[k];mask|=bit;
        }
    }
    int active=fl_index(s.selected);
    if(active<0)return io_failure(11,2);
    if((a->active&8u) && ((mask>>(8*active))&255)){
        if(fl_cb_get_stock()!=5 || a->movie!=fl_cur_movie() || menu_locks())
            return io_failure(11,3);
        int rc=apply_state(&s,a->movie);
        if(rc!=FL_OK)return io_failure(11,4);
        ++g_fl_commits_ok;
    }else{
        a->current=s;fl_cancel(a);
    }
    a->first=copy.first;
    ++resume_log.late;resume_log.base=copy.first;resume_log.imported=mask;
    health.card_uid=copy.draft.selected;health.card_result=7;
    g_fl_loaded_sd=1;
    return 1;
}
