/* SPDX-License-Identifier: GPL-3.0-or-later
 * Experimental downstream JM Libretro host, AI-assisted. Not for upstream submission.
 */
#define _GNU_SOURCE
#include <SDL.h>
#include <SDL_opengles2.h>
#include <libretro.h>
#include <dlfcn.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <signal.h>

#define SDL_FUNCS(X) \
 X(SDL_Init) X(SDL_InitSubSystem) X(SDL_Quit) X(SDL_GetError) \
 X(SDL_CreateWindow) X(SDL_DestroyWindow) X(SDL_GetWindowSize) \
 X(SDL_GL_SetAttribute) X(SDL_GL_CreateContext) X(SDL_GL_DeleteContext) \
 X(SDL_GL_SetSwapInterval) X(SDL_GL_SwapWindow) X(SDL_GL_GetProcAddress) \
 X(SDL_CreateRenderer) X(SDL_DestroyRenderer) X(SDL_CreateTexture) X(SDL_DestroyTexture) \
 X(SDL_UpdateTexture) X(SDL_RenderClear) X(SDL_RenderCopy) X(SDL_RenderPresent) \
 X(SDL_PollEvent) X(SDL_GetKeyboardState) X(SDL_GetMouseState) \
 X(SDL_NumJoysticks) X(SDL_IsGameController) X(SDL_GameControllerOpen) \
 X(SDL_GameControllerClose) X(SDL_GameControllerGetButton) X(SDL_GameControllerGetAxis) \
 X(SDL_GameControllerGetAttached) X(SDL_OpenAudioDevice) X(SDL_CloseAudioDevice) \
 X(SDL_PauseAudioDevice) X(SDL_QueueAudio) X(SDL_GetQueuedAudioSize) \
 X(SDL_GetPerformanceCounter) X(SDL_GetPerformanceFrequency) X(SDL_Delay)
#define CORE_FUNCS(X) \
 X(retro_api_version) X(retro_set_environment) X(retro_set_video_refresh) \
 X(retro_set_audio_sample) X(retro_set_audio_sample_batch) X(retro_set_input_poll) \
 X(retro_set_input_state) X(retro_init) X(retro_deinit) X(retro_load_game) \
 X(retro_unload_game) X(retro_get_system_av_info) X(retro_run) X(retro_set_controller_port_device)
#define DECL(f) static __typeof__(&f) p_##f;
SDL_FUNCS(DECL)
CORE_FUNCS(DECL)
#undef DECL
#define LOAD_SDL(f) do { *(void **)(&p_##f) = dlsym(sdl_lib, #f); \
 if (!p_##f) { fprintf(stderr,"Missing SDL symbol %s\n",#f); goto cleanup; } } while(0);
#define LOAD_CORE(f) do { *(void **)(&p_##f) = dlsym(core_lib, #f); \
 if (!p_##f) { fprintf(stderr,"Missing core symbol %s\n",#f); goto cleanup; } } while(0);

#ifndef GL_READ_FRAMEBUFFER
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_READ_FRAMEBUFFER_BINDING 0x8CAA
#define GL_DRAW_FRAMEBUFFER_BINDING 0x8CA6
#endif
#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_DEPTH24_STENCIL8
#define GL_DEPTH24_STENCIL8 0x88F0
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821A
#endif
#define GL_FUNCS(X) \
 X(void, glGenFramebuffers, (GLsizei, GLuint*)) \
 X(void, glDeleteFramebuffers, (GLsizei, const GLuint*)) \
 X(void, glBindFramebuffer, (GLenum, GLuint)) \
 X(void, glGenTextures, (GLsizei, GLuint*)) \
 X(void, glDeleteTextures, (GLsizei, const GLuint*)) \
 X(void, glBindTexture, (GLenum, GLuint)) \
 X(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)) \
 X(void, glTexParameteri, (GLenum, GLenum, GLint)) \
 X(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
 X(void, glGenRenderbuffers, (GLsizei, GLuint*)) \
 X(void, glDeleteRenderbuffers, (GLsizei, const GLuint*)) \
 X(void, glBindRenderbuffer, (GLenum, GLuint)) \
 X(void, glRenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei)) \
 X(void, glFramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint)) \
 X(GLenum, glCheckFramebufferStatus, (GLenum)) \
 X(void, glGetIntegerv, (GLenum, GLint*)) \
 X(const GLubyte*, glGetString, (GLenum)) \
 X(GLboolean, glIsEnabled, (GLenum)) \
 X(void, glEnable, (GLenum)) \
 X(void, glDisable, (GLenum)) \
 X(void, glBlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum))
#define GL_DECL(ret,name,args) static ret (*p_##name) args;
GL_FUNCS(GL_DECL)
#undef GL_DECL
#define GL_LOAD(ret,name,args) do { *(void**)(&p_##name)=p_SDL_GL_GetProcAddress(#name); \
 if(!p_##name){fprintf(stderr,"Missing GLES symbol %s\n",#name);return false;} }while(0);

static SDL_Window *window;
static SDL_GLContext context;
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static SDL_GameController *pad;
static SDL_AudioDeviceID audio;
static struct retro_hw_render_callback hw;
static struct retro_system_av_info av;
static const struct retro_core_option_v2_definition *options;
static const struct retro_core_option_definition *options_v1;
static char data_dir[PATH_MAX];
static const char *graphics = "OpenGL";
static volatile sig_atomic_t stopped;
static bool failed, hw_requested, presented;
static GLuint fbo, color, depth;
static unsigned fbw, fbh, texw, texh;
static unsigned frame_w = 400, frame_h = 480;
static SDL_Rect output_rect;

static void on_signal(int sig) { (void)sig; stopped=1; }
static void core_log(enum retro_log_level level,const char *fmt,...) {
    (void)level;
    va_list args; va_start(args,fmt); vfprintf(stderr,fmt,args); va_end(args);
}
static retro_proc_address_t get_proc(const char *name) {
    return (retro_proc_address_t)p_SDL_GL_GetProcAddress(name);
}
static bool load_gl(void) {
    GL_FUNCS(GL_LOAD)
    const GLubyte *version=p_glGetString(GL_VERSION);
    const GLubyte *gpu=p_glGetString(GL_RENDERER);
    fprintf(stderr,"GLES: %s; GPU: %s\n",version?(const char*)version:"?",gpu?(const char*)gpu:"?");
    return true;
}
static uintptr_t get_framebuffer(void) {
    unsigned w=frame_w,h=frame_h;
    if (!w || !h || w>4096 || h>4096) { failed=true; stopped=1; return 0; }
    if (fbo && w==fbw && h==fbh) return fbo;
    GLint read=0,draw=0,tex=0,rb=0;
    p_glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);
    p_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
    p_glGetIntegerv(GL_TEXTURE_BINDING_2D,&tex);
    p_glGetIntegerv(GL_RENDERBUFFER_BINDING,&rb);
    if (!fbo) {
        p_glGenFramebuffers(1,&fbo);
        p_glGenTextures(1,&color);
        p_glGenRenderbuffers(1,&depth);
    }
    p_glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    p_glBindTexture(GL_TEXTURE_2D,color);
    p_glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,(GLsizei)w,(GLsizei)h,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
    p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    p_glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color,0);
    p_glBindRenderbuffer(GL_RENDERBUFFER,depth);
    p_glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH24_STENCIL8,(GLsizei)w,(GLsizei)h);
    p_glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_STENCIL_ATTACHMENT,GL_RENDERBUFFER,depth);
    if (p_glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr,"Incomplete JM GLES framebuffer\n"); failed=true; stopped=1;
    }
    p_glBindTexture(GL_TEXTURE_2D,(GLuint)tex);
    p_glBindRenderbuffer(GL_RENDERBUFFER,(GLuint)rb);
    p_glBindFramebuffer(GL_READ_FRAMEBUFFER,(GLuint)read);
    p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER,(GLuint)draw);
    fbw=w; fbh=h;
    return fbo;
}
static void set_geometry(const struct retro_game_geometry *g) {
    if (g->base_width && g->base_height) { frame_w=g->base_width; frame_h=g->base_height; }
}
static bool environment(unsigned cmd,void *data) {
    switch(cmd) {
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char**)data=data_dir; return true;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback*)data)->log=core_log; return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
        *(unsigned*)data=2; return true;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
        options=((struct retro_core_options_v2*)data)->definitions; return true;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
        options_v1=data; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v=data; v->value=NULL;
        if (!strcmp(v->key,"citra_graphics_api")) v->value=graphics;
        else if (!strcmp(v->key,"citra_use_cpu_jit")) v->value="enabled";
        else if(options) {
            for (const struct retro_core_option_v2_definition *o=options;o->key;o++)
                if(!strcmp(o->key,v->key)){v->value=o->default_value?o->default_value:o->values[0].value;break;}
        } else if(options_v1) {
            for (const struct retro_core_option_definition *o=options_v1;o->key;o++)
                if(!strcmp(o->key,v->key)){v->value=o->default_value?o->default_value:o->values[0].value;break;}
        }
        return v->value!=NULL;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool*)data=false; return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool*)data=true; return true;
    case RETRO_ENVIRONMENT_GET_LANGUAGE: *(unsigned*)data=RETRO_LANGUAGE_ENGLISH; return true;
    case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE: *(int*)data=3; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return *(enum retro_pixel_format*)data==RETRO_PIXEL_FORMAT_XRGB8888;
    case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:
        *(enum retro_hw_context_type*)data=RETRO_HW_CONTEXT_OPENGLES3; return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER: {
        struct retro_hw_render_callback *h=data;
        if (!context || (h->context_type!=RETRO_HW_CONTEXT_OPENGLES3 &&
                         h->context_type!=RETRO_HW_CONTEXT_OPENGLES_VERSION)) return false;
        h->get_current_framebuffer=get_framebuffer; h->get_proc_address=get_proc;
        hw=*h; hw_requested=true; return true;
    }
    case RETRO_ENVIRONMENT_SET_GEOMETRY: set_geometry(data); return true;
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: av=*(struct retro_system_av_info*)data; set_geometry(&av.geometry);return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE:
        fprintf(stderr,"Azahar: %s\n",((struct retro_message*)data)->msg); return true;
    case RETRO_ENVIRONMENT_SHUTDOWN: stopped=1; return true;
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
    case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS:
    case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
    case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL: return true;
    default: return false;
    }
}
static SDL_Rect fit_rect(unsigned w,unsigned h) {
    int sw=0,sh=0;
    p_SDL_GetWindowSize(window,&sw,&sh);
    if (!w || !h || sw<=0 || sh<=0) return (SDL_Rect){0,0,sw,sh};
    int dw=sw,dh=(int)((uint64_t)sw*h/w);
    if(dh>sh){dh=sh;dw=(int)((uint64_t)sh*w/h);}
    return (SDL_Rect){(sw-dw)/2,(sh-dh)/2,dw,dh};
}
static void video(const void *pixels,unsigned w,unsigned h,size_t pitch) {
    if (!pixels || !w || !h || stopped) return;
    output_rect=fit_rect(w,h);
    if(pixels==RETRO_HW_FRAME_BUFFER_VALID) {
        if (!fbo || w>fbw || h>fbh) return;
        GLint read=0,draw=0;
        p_glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);
        p_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
        GLboolean scissor=p_glIsEnabled(GL_SCISSOR_TEST);
        p_glDisable(GL_SCISSOR_TEST);
        p_glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);
        p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
        int sw=0,sh=0; p_SDL_GetWindowSize(window,&sw,&sh); (void)sw;
        int y=sh-output_rect.y-output_rect.h;
        p_glBlitFramebuffer(0,hw.bottom_left_origin?0:(GLint)h,(GLint)w,hw.bottom_left_origin?(GLint)h:0,
            output_rect.x,y,output_rect.x+output_rect.w,y+output_rect.h,GL_COLOR_BUFFER_BIT,GL_LINEAR);
        p_SDL_GL_SwapWindow(window);
        p_glBindFramebuffer(GL_READ_FRAMEBUFFER,(GLuint)read);
        p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER,(GLuint)draw);
        if(scissor) p_glEnable(GL_SCISSOR_TEST);
    } else if(renderer) {
        if(!texture || w!=texw || h!=texh) {
            if(texture) p_SDL_DestroyTexture(texture);
            texture=p_SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGB888,SDL_TEXTUREACCESS_STREAMING,(int)w,(int)h);
            texw=w;texh=h;
        }
        if(!texture || p_SDL_UpdateTexture(texture,NULL,pixels,(int)pitch)<0) {failed=true;stopped=1;return;}
        p_SDL_RenderClear(renderer);
        p_SDL_RenderCopy(renderer,texture,NULL,&output_rect);
        p_SDL_RenderPresent(renderer);
    }
    presented=true;
}
static size_t audio_batch(const int16_t *samples,size_t frames) {
    if(audio && frames<=UINT32_MAX/4 && p_SDL_GetQueuedAudioSize(audio)<48000u)
        p_SDL_QueueAudio(audio,samples,(Uint32)(frames*4));
    return frames;
}
static void audio_sample(int16_t l,int16_t r) { int16_t s[2]={l,r};audio_batch(s,1); }
static void scan_pad(void) {
    if(pad && !p_SDL_GameControllerGetAttached(pad)){p_SDL_GameControllerClose(pad);pad=NULL;}
    if(!pad) for(int i=0;i<p_SDL_NumJoysticks();i++)
        if(p_SDL_IsGameController(i) && (pad=p_SDL_GameControllerOpen(i))) break;
}
static void input_poll(void) {
    SDL_Event ev;
    while(p_SDL_PollEvent(&ev)) {
        if(ev.type==SDL_QUIT || (ev.type==SDL_KEYDOWN && ev.key.keysym.sym==SDLK_ESCAPE))stopped=1;
        if(ev.type==SDL_CONTROLLERDEVICEADDED || ev.type==SDL_CONTROLLERDEVICEREMOVED)scan_pad();
    }
    if(pad && p_SDL_GameControllerGetButton(pad,SDL_CONTROLLER_BUTTON_START)
           && p_SDL_GameControllerGetButton(pad,SDL_CONTROLLER_BUTTON_BACK)) stopped=1;
}
static int16_t input_state(unsigned port,unsigned device,unsigned index,unsigned id) {
    if(port) return 0;
    if(device==RETRO_DEVICE_JOYPAD) {
        static const int btn[16]={
            [RETRO_DEVICE_ID_JOYPAD_B]=SDL_CONTROLLER_BUTTON_A,
            [RETRO_DEVICE_ID_JOYPAD_Y]=SDL_CONTROLLER_BUTTON_X,
            [RETRO_DEVICE_ID_JOYPAD_SELECT]=SDL_CONTROLLER_BUTTON_BACK,
            [RETRO_DEVICE_ID_JOYPAD_START]=SDL_CONTROLLER_BUTTON_START,
            [RETRO_DEVICE_ID_JOYPAD_UP]=SDL_CONTROLLER_BUTTON_DPAD_UP,
            [RETRO_DEVICE_ID_JOYPAD_DOWN]=SDL_CONTROLLER_BUTTON_DPAD_DOWN,
            [RETRO_DEVICE_ID_JOYPAD_LEFT]=SDL_CONTROLLER_BUTTON_DPAD_LEFT,
            [RETRO_DEVICE_ID_JOYPAD_RIGHT]=SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
            [RETRO_DEVICE_ID_JOYPAD_A]=SDL_CONTROLLER_BUTTON_B,
            [RETRO_DEVICE_ID_JOYPAD_X]=SDL_CONTROLLER_BUTTON_Y,
            [RETRO_DEVICE_ID_JOYPAD_L]=SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
            [RETRO_DEVICE_ID_JOYPAD_R]=SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
            [RETRO_DEVICE_ID_JOYPAD_L2]=-1,[RETRO_DEVICE_ID_JOYPAD_R2]=-1,
            [RETRO_DEVICE_ID_JOYPAD_L3]=SDL_CONTROLLER_BUTTON_LEFTSTICK,
            [RETRO_DEVICE_ID_JOYPAD_R3]=SDL_CONTROLLER_BUTTON_RIGHTSTICK};
        static const SDL_Scancode keys[16]={
            SDL_SCANCODE_Z,SDL_SCANCODE_A,SDL_SCANCODE_BACKSPACE,SDL_SCANCODE_RETURN,
            SDL_SCANCODE_UP,SDL_SCANCODE_DOWN,SDL_SCANCODE_LEFT,SDL_SCANCODE_RIGHT,
            SDL_SCANCODE_X,SDL_SCANCODE_S,SDL_SCANCODE_Q,SDL_SCANCODE_W,
            SDL_SCANCODE_1,SDL_SCANCODE_2,SDL_SCANCODE_UNKNOWN,SDL_SCANCODE_UNKNOWN};
        if(id>=16)return 0;
        const Uint8 *k=p_SDL_GetKeyboardState(NULL);
        if(keys[id]!=SDL_SCANCODE_UNKNOWN && k[keys[id]])return 1;
        if(!pad)return 0;
        if(id==RETRO_DEVICE_ID_JOYPAD_L2 || id==RETRO_DEVICE_ID_JOYPAD_R2)
            return p_SDL_GameControllerGetAxis(pad,id==RETRO_DEVICE_ID_JOYPAD_L2?SDL_CONTROLLER_AXIS_TRIGGERLEFT:SDL_CONTROLLER_AXIS_TRIGGERRIGHT)>16000;
        return btn[id]>=0 && p_SDL_GameControllerGetButton(pad,(SDL_GameControllerButton)btn[id]);
    }
    if(device==RETRO_DEVICE_ANALOG && pad && id<=1 && index<=1)
        return p_SDL_GameControllerGetAxis(pad,(SDL_GameControllerAxis)(index*2+id));
    if(device==RETRO_DEVICE_POINTER && index==0 && output_rect.w>0 && output_rect.h>0) {
        int x,y;Uint32 buttons=p_SDL_GetMouseState(&x,&y);
        int dx=x-output_rect.x,dy=y-output_rect.y;
        bool inside=dx>=0&&dy>=0&&dx<output_rect.w&&dy<output_rect.h;
        if(id==RETRO_DEVICE_ID_POINTER_PRESSED)return inside&&(buttons&SDL_BUTTON_LMASK);
        if(!inside)return 0;
        if(id==RETRO_DEVICE_ID_POINTER_X)return (int16_t)(dx*65534/output_rect.w-32767);
        if(id==RETRO_DEVICE_ID_POINTER_Y)return (int16_t)(dy*65534/output_rect.h-32767);
    }
    return 0;
}
int main(int argc,char **argv) {
    int rc=1;bool sdl_ready=false,core_ready=false,game_loaded=false;
    void *sdl_lib=NULL,*core_lib=NULL;
    char executable[PATH_MAX],core_path[PATH_MAX];
    if(argc!=2){fprintf(stderr,"Usage: azahar_jm ROM\n");return 2;}
    if(access(argv[1],R_OK)!=0){perror(argv[1]);return 2;}
    ssize_t n=readlink("/proc/self/exe",executable,sizeof(executable)-1);
    if(n<=0 || n>=(ssize_t)sizeof(executable)-1)return 2;
    executable[n]=0;char *slash=strrchr(executable,'/');if(!slash)return 2;*slash=0;
    if(snprintf(core_path,sizeof(core_path),"%s/azahar_libretro.so",executable)>=(int)sizeof(core_path))return 2;
    const char *data=getenv("AZAHAR_JM_DATA");
    int len=data?snprintf(data_dir,sizeof(data_dir),"%s",data):snprintf(data_dir,sizeof(data_dir),"%s/azahar_data",executable);
    if(len<0 || len>=(int)sizeof(data_dir))return 2;
    mkdir(data_dir,0755);
    if(access(data_dir,W_OK)!=0){perror(data_dir);return 2;}
    const char *mode=getenv("AZAHAR_JM_RENDERER");
    if(mode && !strcmp(mode,"Software"))graphics="Software";
    else if(mode && strcmp(mode,"OpenGL")){fprintf(stderr,"Unsupported renderer: %s\n",mode);return 2;}
    signal(SIGTERM,on_signal);signal(SIGINT,on_signal);
    const char *sdl=getenv("AZAHAR_JM_SDL");
    sdl_lib=dlopen(sdl?sdl:"libSDL2-2.0.so.0",RTLD_NOW|RTLD_LOCAL);
    if(!sdl_lib && !sdl)sdl_lib=dlopen("libSDL2.so",RTLD_NOW|RTLD_LOCAL);
    if(!sdl_lib){fprintf(stderr,"Firmware SDL2: %s\n",dlerror());goto cleanup;}
    SDL_FUNCS(LOAD_SDL)
    if(p_SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER)<0){fprintf(stderr,"SDL init: %s\n",p_SDL_GetError());goto cleanup;}
    sdl_ready=true;scan_pad();
    bool want_gl=strcmp(graphics,"Software")!=0;
    if(want_gl){
        p_SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES);
        p_SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);
        p_SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,2);
        p_SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);
    }
    window=p_SDL_CreateWindow("Azahar JM",SDL_WINDOWPOS_UNDEFINED,SDL_WINDOWPOS_UNDEFINED,400,480,
        SDL_WINDOW_FULLSCREEN_DESKTOP|(want_gl?SDL_WINDOW_OPENGL:0));
    if(!window){fprintf(stderr,"SDL window: %s\n",p_SDL_GetError());goto cleanup;}
    if(want_gl) {
        context=p_SDL_GL_CreateContext(window);
        if(!context){fprintf(stderr,"SDL GLES context: %s\n",p_SDL_GetError());goto cleanup;}
        if(!load_gl())goto cleanup;
        p_SDL_GL_SetSwapInterval(1);
    }else{
        renderer=p_SDL_CreateRenderer(window,-1,SDL_RENDERER_ACCELERATED);
        if(!renderer)renderer=p_SDL_CreateRenderer(window,-1,SDL_RENDERER_SOFTWARE);
        if(!renderer){fprintf(stderr,"SDL renderer: %s\n",p_SDL_GetError());goto cleanup;}
    }
    core_lib=dlopen(core_path,RTLD_NOW|RTLD_LOCAL);
    if(!core_lib){fprintf(stderr,"Core: %s\n",dlerror());goto cleanup;}
    CORE_FUNCS(LOAD_CORE)
    if(p_retro_api_version()!=RETRO_API_VERSION){fprintf(stderr,"Incompatible core API\n");goto cleanup;}
    p_retro_set_environment(environment);p_retro_set_video_refresh(video);
    p_retro_set_audio_sample(audio_sample);p_retro_set_audio_sample_batch(audio_batch);
    p_retro_set_input_poll(input_poll);p_retro_set_input_state(input_state);
    p_retro_init();core_ready=true;
    struct retro_game_info info={.path=argv[1]};
    if(!p_retro_load_game(&info)){fprintf(stderr,"ROM load rejected\n");goto cleanup;}
    game_loaded=true;
    p_retro_get_system_av_info(&av);set_geometry(&av.geometry);
    if(hw_requested){if(!hw.context_reset)goto cleanup;hw.context_reset();}
    else if(want_gl){fprintf(stderr,"Core did not negotiate GLES\n");goto cleanup;}
    p_retro_get_system_av_info(&av);set_geometry(&av.geometry);
    p_retro_set_controller_port_device(0,RETRO_DEVICE_JOYPAD);
    if(p_SDL_InitSubSystem(SDL_INIT_AUDIO)==0){
        SDL_AudioSpec spec={0};spec.freq=av.timing.sample_rate>0?(int)av.timing.sample_rate:32768;
        spec.format=AUDIO_S16SYS;spec.channels=2;spec.samples=1024;
        audio=p_SDL_OpenAudioDevice(NULL,0,&spec,NULL,0);
        if(audio)p_SDL_PauseAudioDevice(audio,0);else fprintf(stderr,"SDL audio: %s\n",p_SDL_GetError());
    }
    double fps=av.timing.fps>0?av.timing.fps:60.0;
    double freq=(double)p_SDL_GetPerformanceFrequency(),next=(double)p_SDL_GetPerformanceCounter();
    double start=next;
    while(!stopped){
        input_poll();if(stopped)break;
        p_retro_run();
        double now=(double)p_SDL_GetPerformanceCounter();
        if(!presented && now-start>freq*30.0){fprintf(stderr,"No first frame after 30 seconds\n");failed=true;break;}
        next+=freq/fps;
        if(next>now)p_SDL_Delay((Uint32)((next-now)*1000.0/freq));
        else if(now-next>freq/fps*2)next=now;
    }
    rc=failed?1:0;
cleanup:
    if(game_loaded)p_retro_unload_game();
    if(core_ready)p_retro_deinit();
    if(audio)p_SDL_CloseAudioDevice(audio);
    if(pad)p_SDL_GameControllerClose(pad);
    if(texture)p_SDL_DestroyTexture(texture);
    if(renderer)p_SDL_DestroyRenderer(renderer);
    if(context){
        if(fbo){p_glDeleteFramebuffers(1,&fbo);p_glDeleteTextures(1,&color);p_glDeleteRenderbuffers(1,&depth);}
        p_SDL_GL_DeleteContext(context);
    }
    if(window)p_SDL_DestroyWindow(window);
    if(sdl_ready)p_SDL_Quit();
    if(core_lib)dlclose(core_lib);
    if(sdl_lib)dlclose(sdl_lib);
    return rc;
}
