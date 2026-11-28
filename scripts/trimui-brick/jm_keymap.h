/* SPDX-License-Identifier: GPL-3.0-or-later
 * Downstream handheld shared input map; included by azahar_jm.c.
 */
enum { MAP_COUNT=17, KEY_BASE=1, JOY_BASE=1000, HAT_BASE=2000, AXIS_BASE=3000 };
static int map_codes[MAP_COUNT];
static const unsigned map_order[]={4,5,6,7,8,0,9,1,10,11,2,3,16,12,13,14,15};
static const char *map_names[]={"D-PAD UP","D-PAD DOWN","D-PAD LEFT","D-PAD RIGHT","A","B","X","Y","L","R","SELECT","START","MENU","L2 / ZL","R2 / ZR","L3","R3"};
static void scan_pad(void) {
    if(pad && !p_SDL_GameControllerGetAttached(pad)){p_SDL_GameControllerClose(pad);pad=NULL;}
    if(raw_pad && !p_SDL_JoystickGetAttached(raw_pad)){p_SDL_JoystickClose(raw_pad);raw_pad=NULL;}
    if(!raw_pad) for(int i=0;i<p_SDL_NumJoysticks();i++) if((raw_pad=p_SDL_JoystickOpen(i))) {
        if(!pad && p_SDL_IsGameController(i))pad=p_SDL_GameControllerOpen(i);
        break;
    }
}
static bool jm_physical(int code) {
    if(code>=AXIS_BASE && raw_pad){
        int axis=(code-AXIS_BASE)/2;
        if(axis>=p_SDL_JoystickNumAxes(raw_pad))return false;
        int v=p_SDL_JoystickGetAxis(raw_pad,axis);
        return (code-AXIS_BASE)%2?v>18000:v< -18000;
    }
    if(code>=HAT_BASE && code<AXIS_BASE && raw_pad){
        int hat=(code-HAT_BASE)/4, bit=(code-HAT_BASE)%4;
        return hat<p_SDL_JoystickNumHats(raw_pad) && (p_SDL_JoystickGetHat(raw_pad,hat)&(1<<bit));
    }
    if(code>=JOY_BASE && code<HAT_BASE && raw_pad)
        return code-JOY_BASE<p_SDL_JoystickNumButtons(raw_pad) && p_SDL_JoystickGetButton(raw_pad,code-JOY_BASE);
    if(code>=KEY_BASE && code<KEY_BASE+SDL_NUM_SCANCODES){
        const Uint8 *keys=p_SDL_GetKeyboardState(NULL);return keys[code-KEY_BASE]!=0;
    }
    return false;
}
static bool jm_button(unsigned id){
    if(id>=MAP_COUNT)return false;
    if(id>=4 && id<=7 && jm_physical(map_codes[16]))return false;
    return jm_physical(map_codes[id]);
}
static int jm_one_key(void){
    int found=0,count=0;
    #define CHECK(k) do{int code=(k);if(jm_physical(code)){found=code;count++;}}while(0)
    for(int i=1;i<SDL_NUM_SCANCODES;i++)CHECK(KEY_BASE+i);
    if(raw_pad){
        for(int i=0;i<p_SDL_JoystickNumButtons(raw_pad)&&i<1000;i++)CHECK(JOY_BASE+i);
        for(int i=0;i<p_SDL_JoystickNumHats(raw_pad)&&i<250;i++)for(int b=0;b<4;b++)CHECK(HAT_BASE+i*4+b);
        for(int i=0;i<p_SDL_JoystickNumAxes(raw_pad)&&i<32;i++)for(int b=0;b<2;b++)CHECK(AXIS_BASE+i*2+b);
    }
    #undef CHECK
    return count==1?found:count? -1:0;
}
static void input_poll(void){
    SDL_Event ev;
    while(p_SDL_PollEvent(&ev)){
        if(ev.type==SDL_QUIT || (ev.type==SDL_KEYDOWN && ev.key.keysym.sym==SDLK_ESCAPE))stopped=1;
        if(ev.type==SDL_JOYDEVICEADDED || ev.type==SDL_JOYDEVICEREMOVED)scan_pad();
    }
    if(jm_button(16)&&jm_button(RETRO_DEVICE_ID_JOYPAD_START))stopped=1;
}
static bool jm_map_path(char *path,size_t size,const char *suffix){
    int n=snprintf(path,size,"%s/input-map.txt%s",data_dir,suffix);
    return n>0 && (size_t)n<size;
}
static bool jm_load_map(void){
    char path[PATH_MAX],magic[32];int values[MAP_COUNT];
    if(!jm_map_path(path,sizeof(path),""))return false;
    FILE *file=fopen(path,"r");if(!file)return false;
    bool ok=fscanf(file,"%31s",magic)==1 && !strcmp(magic,"JM_INPUT_V1");
    for(int i=0;i<MAP_COUNT && ok;i++){
        ok=fscanf(file,"%d",&values[i])==1 && values[i]>=0 && values[i]<3064;
        for(int j=0;j<i && ok;j++)if(values[i] && values[i]==values[j])ok=false;
    }
    fclose(file);if(ok)memcpy(map_codes,values,sizeof(values));return ok;
}
static bool jm_save_map(const int *values){
    char path[PATH_MAX],tmp[PATH_MAX];
    if(!jm_map_path(path,sizeof(path),"")||!jm_map_path(tmp,sizeof(tmp),".tmp"))return false;
    FILE *file=fopen(tmp,"w");if(!file)return false;
    bool ok=fprintf(file,"JM_INPUT_V1\n")>0;
    for(int i=0;i<MAP_COUNT;i++)if(fprintf(file,"%d\n",values[i])<0)ok=false;
    if(fflush(file)||fsync(fileno(file)))ok=false;
    if(fclose(file))ok=false;
    if(!ok||rename(tmp,path)){unlink(tmp);return false;}
    memcpy(map_codes,values,sizeof(map_codes));return true;
}
/* Small original 5x7 bitmap glyphs: uppercase and decimal digits. */
static const uint8_t glyphs[36][7]={
 {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
 {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
 {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
 {7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
 {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
 {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
 {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
 {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
 {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
 {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
 {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
 {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
 {14,17,17,15,1,1,14}};
static void jm_text(SDL_Renderer *r,const char *s,int x,int y,int scale){
    for(;*s;s++,x+=6*scale){
        int i=*s>='A'&&*s<='Z'?*s-'A':*s>='0'&&*s<='9'?26+*s-'0':-1;
        for(int row=0;row<7;row++)for(int col=0;col<5;col++){
            bool on=i>=0?(glyphs[i][row]&(16>>col)):(*s=='-'&&row==3)||(*s=='/'&&col==4-row*5/7)||(*s==':'&&col==2&&(row==2||row==5));
            if(on){SDL_Rect p={x+col*scale,y+row*scale,scale,scale};p_SDL_RenderFillRect(r,&p);}
        }
    }
}
static bool jm_mapping_wizard(void){
    SDL_Window *w=p_SDL_CreateWindow("Azahar input mapping",SDL_WINDOWPOS_UNDEFINED,SDL_WINDOWPOS_UNDEFINED,400,480,SDL_WINDOW_FULLSCREEN_DESKTOP);
    if(!w){fprintf(stderr,"Mapping window: %s\n",p_SDL_GetError());return false;}
    SDL_Renderer *r=p_SDL_CreateRenderer(w,-1,SDL_RENDERER_SOFTWARE);
    if(!r)r=p_SDL_CreateRenderer(w,-1,0);
    if(!r){p_SDL_DestroyWindow(w);return false;}
    int values[MAP_COUNT]={0},index=0,held=0;bool armed=false,ok=false;
    const char *note="";uint64_t begin=0,freq=p_SDL_GetPerformanceFrequency();
    while(!stopped){
        SDL_Event e;while(p_SDL_PollEvent(&e)){
            if(e.type==SDL_QUIT)stopped=1;
            if(e.type==SDL_JOYDEVICEADDED||e.type==SDL_JOYDEVICEREMOVED){scan_pad();held=0;armed=false;}
        }
        if(stopped)break;
        int key=jm_one_key();uint64_t now=p_SDL_GetPerformanceCounter();
        if(index==MAP_COUNT){
            if(jm_save_map(values)){ok=true;break;}note="CANNOT SAVE MAPPING";
        }else if(key==0){
            if(held>0){
                bool skip=now-begin>=freq*2,dup=false;
                for(int i=0;i<MAP_COUNT;i++)if(values[i]==held)dup=true;
                if(skip||!dup){values[map_order[index++]]=skip?0:held;note="";}
                else note="BUTTON ALREADY ASSIGNED";
                held=0;
            }
            armed=true;
        }else if(key<0 || (held>0&&key!=held)){held=0;armed=false;}
        else if(armed && !held){held=key;begin=now;}
        int sw,sh;p_SDL_GetWindowSize(w,&sw,&sh);
        int scale=sw/190;if(scale<1)scale=1;
        p_SDL_SetRenderDrawColor(r,12,18,29,255);p_SDL_RenderClear(r);
        p_SDL_SetRenderDrawColor(r,35,48,65,255);SDL_Rect panel={sw/20,sh/5,sw*9/10,sh*3/5};p_SDL_RenderFillRect(r,&panel);
        p_SDL_SetRenderDrawColor(r,232,240,248,255);
        jm_text(r,"SHARED INPUT MAPPING",panel.x+scale*3,panel.y+scale*4,scale);
        jm_text(r,index<MAP_COUNT?"PRESS AND RELEASE:":"SAVING MAPPING",panel.x+scale*3,panel.y+scale*18,scale);
        if(index<MAP_COUNT)jm_text(r,map_names[index],panel.x+scale*3,panel.y+scale*30,scale*2);
        char progress[32];snprintf(progress,sizeof(progress),"%d / %d",index<MAP_COUNT?index+1:index,MAP_COUNT);
        jm_text(r,progress,panel.x+scale*3,panel.y+scale*50,scale);
        jm_text(r,"HOLD 2 SEC TO SKIP",panel.x+scale*3,panel.y+scale*62,scale);
        jm_text(r,"ALL AZAHAR 3DS GAMES",panel.x+scale*3,panel.y+scale*74,scale);
        p_SDL_SetRenderDrawColor(r,255,190,86,255);
        jm_text(r,note,panel.x+scale*3,panel.y+scale*86,scale);
        p_SDL_RenderPresent(r);p_SDL_Delay(20);
    }
    p_SDL_DestroyRenderer(r);p_SDL_DestroyWindow(w);return ok;
}
