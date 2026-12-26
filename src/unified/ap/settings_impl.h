#include "unified_settings_api.h"
__attribute__((used,noinline)) static u32 settings_get(u32 k){
 switch(k){
 case V2_DURATION:return uprecap_get_enabled()?uprecap_get_win_ms():0;
 case V2_AI:return uai_get_enabled();
 case V2_SUBJECT:return uai_get_menu_mode();
 case V2_SPEED:return uai_get_fast_mode();
 case V2_RT:return uai_get_rt_enabled();
 case V2_INTERP:return uai_get_interp();
 case V2_FTDMF:return uai_get_ftdmf_enabled();
 default:return ~0u;
 }
}
__attribute__((used,noinline)) static int settings_allowed(u32 k,u32 v){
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
 case V2_DURATION:uprecap_on_menu_set(v);break;
 case V2_AI:uai_on_menu_toggle_ai(now);break;
 case V2_SUBJECT:uai_on_menu_select_mode(v,subj,now);break;
 case V2_SPEED:uai_request_profile(v);break;
 case V2_RT:uai_on_menu_toggle_rt(now);break;
 case V2_INTERP:uai_toggle_interp();break;
 case V2_FTDMF:uai_set_ftdmf_enabled(v);break;
 default:return 0;
 }
 return settings_get(k)==v;
}
static const UnifiedSettings settings={settings_get,settings_allowed,settings_set};
__attribute__((used)) const UnifiedSettings *unified_settings(void){return &settings;}
