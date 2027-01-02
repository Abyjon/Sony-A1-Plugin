#define EXT_BULB 10u
#define EXT_CLICK 11u
#define EXT_LOOP 12u
#define EXT_TIMER 13u
#define EXT_MIN 14u
#define EXT_SEC 15u
#if ENABLE_PTP_TURBO
#define EXT_PTP_TURBO 16u
#endif
u32 a1_timer_on, a1_bulb_choice=900, a1_sound_choice, a1_loop_choice=1, a1_sound_menu_seq;
#define EXT_R21 9u
static u32 burst_choice=1u;extern int r30_allow(u32);extern int r30_request(u32);
u32 ext_trigger=2;
#define EXT_TRIGGER 8u
#include "unified_settings_api.h"
__attribute__((used,noinline)) static u32 settings_get(u32 k){
 switch(k){
 case EXT_TIMER:return a1_timer_on;
 case EXT_MIN:return a1_bulb_choice/60;
 case EXT_SEC:return a1_bulb_choice%60;
 case EXT_BULB:return a1_bulb_choice;
 case EXT_CLICK:return a1_sound_choice;
 case EXT_LOOP:return __atomic_load_n(&a1_loop_choice,__ATOMIC_ACQUIRE);
 case EXT_R21:return burst_choice;
 case EXT_TRIGGER:return ext_trigger;
 case V2_DURATION:return uprecap_get_enabled()?uprecap_get_win_ms():0;
 case V2_AI:return uai_get_enabled();
 case V2_SUBJECT:return uai_get_menu_mode();
 case V2_SPEED:return uai_get_fast_mode();
 case V2_RT:return uai_get_rt_enabled();
 case V2_INTERP:return uai_get_interp();
 case V2_FTDMF:return uai_get_ftdmf_enabled();
#if ENABLE_PTP_TURBO
 case EXT_PTP_TURBO:return uptp_get_enabled();
#endif
 default:return ~0u;
 }
}
__attribute__((used,noinline)) static int settings_allowed(u32 k,u32 v){
 if(k==EXT_BULB)return v>=2 && v<=900;
 if(k==EXT_MIN)return v<=15;
 if(k==EXT_SEC){
    u32 m=a1_bulb_choice/60;
    return v<60 && (m || v>=2) && (m<15 || !v);
 }
 if(k==EXT_CLICK)return v<=4;
 if(k==EXT_TIMER||k==EXT_LOOP)return v<=1;
#if ENABLE_PTP_TURBO
 if(k==EXT_PTP_TURBO)return v<=1u;
#endif
 if(k==EXT_R21)return v==1u || (!v && r30_allow(0));
 if(k==EXT_TRIGGER)return v<=2u;
 if(k==V2_DURATION){
  for(int i=0;i<6;i++)if(v==durations[i])return 1;
  return 0;
 }
 if(k==V2_FTDMF)return v<=1u;
 if(k==V2_AI)return v==0 || (v==1 && umenu_item_selectable(UM_AI_TOGGLE));
 if(k==V2_SPEED && v==0)return 1;
 if(!uai_get_enabled())return 0;
 if(k==V2_SUBJECT)return v<=8 && umenu_item_selectable(UM_AI_ALL+v);
 if(k==V2_SPEED)return v==2 && uai_has_large();
 return (k==V2_RT || k==V2_INTERP) && v<=1 && umenu_item_selectable(UM_AI_RT);
}
__attribute__((used,noinline)) static int settings_set(u32 k,u32 v,u32 subj,uint64_t now){
 if(!settings_allowed(k,v))return 0;
 if(settings_get(k)==v)return 1;
 switch(k){
 case EXT_TIMER:a1_timer_on=v;break;
 case EXT_MIN:{
    u32 s=60*v+a1_bulb_choice%60;
    a1_bulb_choice=s<2?2:s>900?900:s;
    break;
 }
 case EXT_SEC:a1_bulb_choice=60*(a1_bulb_choice/60)+v;break;
 case EXT_BULB:a1_bulb_choice=v;break;
 case EXT_CLICK:a1_sound_choice=v;break;
 case EXT_LOOP:__atomic_store_n(&a1_loop_choice,v,__ATOMIC_RELEASE);break;
 case EXT_R21:if(!v && !r30_request(0))return 0;burst_choice=v;break;
 case EXT_TRIGGER:ext_trigger=v;break;
 case V2_DURATION:uprecap_on_menu_set(v);break;
 case V2_AI:uai_on_menu_toggle_ai(now);break;
 case V2_SUBJECT:uai_on_menu_select_mode(v,subj,now);break;
 case V2_SPEED:uai_request_profile(v);break;
 case V2_RT:uai_on_menu_toggle_rt(now);break;
 case V2_INTERP:uai_toggle_interp();break;
 case V2_FTDMF:uai_set_ftdmf_enabled(v);break;
#if ENABLE_PTP_TURBO
 case EXT_PTP_TURBO:uptp_set_enabled(v);break;
#endif
 default:return 0;
 }
 return settings_get(k)==v;
}
static const UnifiedSettings settings={settings_get,settings_allowed,settings_set};
__attribute__((used)) const UnifiedSettings *unified_settings(void){return &settings;}
