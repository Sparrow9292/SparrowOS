/* Sparrow OS kernel, original implementation (no linked runtime). */
#include "boot.h"
#include "font.h"
#include "editor_font.h"
#include "dot_font.h"
#include "memory.h"
#include "exceptions.h"
#include "gdt.h"
#include "paging.h"
#include "scheduler.h"
#include "user.h"
#include "disk.h"
#include "fat.h"
#include "app.h"
#include "usb.h"
#include "ramformat.h"
#include "settings.h"
#include "archive.h"
#include "service.h"
#include "editor.h"
#include "compiler.h"

static BootInfo hw;
static unsigned view=0, shift_down=0, e0=0, theme=0, ctrl_down=0;
static unsigned editor_top,editor_left;
static char editor_notice[72];
static u8 compiler_source[COMPILER_SOURCE_MAX],compiler_output[COMPILER_FILE_MAX],compiler_saved[COMPILER_FILE_MAX];
static char file_result[72],file_preview[72];
static char file_dir[RAM_PATH_CAP]="/";
static u8 file_buffer[RAM_FILE_BYTES];
static int memory_ok,break_ok,gdt_ok,vm_ok,ist_ok,sched_ok,user_ok;
static u64 last_tasks_draw,last_users_draw,last_manager_draw,idle_wakes;
static char manager_result[72];
static FatVolume volumes[DISK_MAX];
static unsigned selected_disk;
static int disk_test_ok,disk_app_ok;
static char disk_preview[72],fragment_preview[72];
static FatPathEntry path_rows[FAT_LIST_LIMIT];
static unsigned path_count,path_mode;
static int path_more;
static char path_label[72],path_notice[72],path_preview[72];
static u8 path_buffer[RAM_FILE_BYTES];
static u8 disk_buffer[APP_HEADER+2*APP_PAGE];
static char vendor[13], cpu_brand[49];
static char cmd[80]; static unsigned cmdlen;
#define LINES 10
#define LINE_CAP 72
static char lines[LINES][LINE_CAP]; static unsigned line_count;
static const u32 ink=0xe7f0ff, muted=0x9caec8, teal=0x52e3c2, deep=0x0b1325, panel=0x192940, border=0x354966;
static inline void outb(u16 p,u8 v){__asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p));}
static inline u8 inb(u16 p){u8 v;__asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p));return v;}
static void serial_init(void){outb(0x3f9,0);outb(0x3fb,0x80);outb(0x3f8,1);outb(0x3f9,0);outb(0x3fb,3);outb(0x3fa,0xc7);outb(0x3fc,3);}
static void uart(char c){for(unsigned n=0;n<100000;n++)if(inb(0x3fd)&0x20){outb(0x3f8,(u8)c);return;}}
static void serial(const char*s){while(*s){if(*s=='\n')uart('\r');uart(*s++);}}
static void copy(char*d,const char*s,unsigned cap){unsigned i=0;if(!cap)return;for(;i+1<cap&&s[i];i++)d[i]=s[i];d[i]=0;}
static int eq(const char*a,const char*b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
static void number(char*out,u64 n){char tmp[24];unsigned i=0;do{tmp[i++]=(char)('0'+n%10);n/=10;}while(n);unsigned j=0;while(i)out[j++]=tmp[--i];out[j]=0;}
static void append(char*d,const char*s,unsigned cap){unsigned n=0;while(n<cap&&d[n])n++;if(n<cap)copy(d+n,s,cap-n);}
static u32 component(u8 v,u32 mask){if(!mask)return 0;unsigned sh=0;while((mask&1)==0){sh++;mask>>=1;}return ((u32)((u64)v*mask/255)<<sh);}
/* Original Sparrow appearance palettes, selected at run time. */
static const char *theme_names[]={"DARK","LIGHT","OCEAN","SUNSET","GRAPHITE"};
static const u32 theme_source[]={0xe7f0ff,0x9caec8,0x52e3c2,0x0b1325,0x192940,0x354966,0x102337,0x254557,0x29495b,0x0c182b,0x0a1424,0x0b1323,0x8ff8e1,0x493722,0xffd18a,0xffaaaa,0x211522};
static const u32 theme_colors[4][17]={
    {0x162b3c,0x465c70,0x006e5c,0xe9f1f7,0xf7fbfd,0xc0d0da,0xe3edf3,0xc5e5e1,0xc4e4df,0xf4f8fc,0xe6eef4,0xffffff,0x007e69,0xffe6b9,0x854700,0xa62b35,0xfbe9ed},
    {0xe4faf7,0xa1d2d7,0x5ff6da,0x081d2a,0x133543,0x29606a,0x10414d,0x21646c,0x245e68,0x092a37,0x082535,0x0a2737,0xb0fff1,0x4d402b,0xffdc9e,0xffb3bc,0x342332},
    {0xfff0e2,0xe0b6a3,0xffba70,0x261726,0x412c38,0x7d5356,0x503642,0x754856,0x7c4c4a,0x301f2c,0x291e2a,0x281b29,0xffd5ab,0x6a4328,0xffd794,0xffb9b6,0x42242d},
    {0xf6f7fa,0xb5b9c3,0xc0e4ff,0x15171d,0x262a32,0x515965,0x343941,0x49515e,0x434d5b,0x20232b,0x1b1e24,0x171a20,0xe8f5ff,0x514735,0xffdc9e,0xffb2b2,0x32232a}
};
static u32 themed(u32 c){
    if(theme>0&&theme<5)for(unsigned i=0;i<17;i++)if(c==theme_source[i])return theme_colors[theme-1][i];
    return c;
}
static u32 color(u32 c){
    c=themed(c);
    u8 r=c>>16,g=c>>8,b=c;
    if(hw.pixel_format==0)return (u32)r|((u32)g<<8)|((u32)b<<16);
    if(hw.pixel_format==1)return (u32)b|((u32)g<<8)|((u32)r<<16);
    return component(r,hw.masks.red)|component(g,hw.masks.green)|component(b,hw.masks.blue);
}
static void box(int x,int y,int w,int h,u32 rgb){
    if(!hw.frame||w<=0||h<=0)return;
    if(x<0){w+=x;x=0;}if(y<0){h+=y;y=0;}
    if(x>=(int)hw.width||y>=(int)hw.height)return;
    if(x+w>(int)hw.width)w=hw.width-x;
    if(y+h>(int)hw.height)h=hw.height-y;
    if(w<=0||h<=0)return;
    volatile u32 *fb=(volatile u32*)hw.frame;u32 px=color(rgb);
    for(int j=0;j<h;j++){volatile u32 *row=fb+(u64)(y+j)*hw.pitch+x;for(int i=0;i<w;i++)row[i]=px;}
}
typedef struct {int x,y;} LogoPoint;
static void polygon(int x,int y,const LogoPoint *v,unsigned count,u32 rgb){
    for(int sy=0;sy<32;sy++)for(int sx=0;sx<32;sx++){
        int px=(sx*104+52)/32,py=(sy*104+52)/32,inside=0;
        for(unsigned i=0,j=count-1;i<count;j=i++){
            int ay=v[i].y,by=v[j].y,ax=v[i].x,bx=v[j].x;
            if((ay>py)!=(by>py)){
                int lhs=(px-ax)*(by-ay),rhs=(bx-ax)*(py-ay);
                if((by>ay&&lhs<rhs)||(by<ay&&lhs>rhs))inside=!inside;
            }
        }
        if(inside)box(x+sx,y+sy,1,1,rgb);
    }
}
static void sparrow_logo(int x,int y){
    static const LogoPoint body[]={{3,43},{26,48},{39,27},{58,13},{78,17},{85,33},{99,40},{84,47},{78,65},{62,81},{43,84},{27,72},{4,73},{16,59}};
    static const LogoPoint wing[]={{30,54},{55,36},{70,48},{56,65},{41,68}};
    static const LogoPoint facet[]={{39,27},{58,13},{78,17},{63,31}};
    static const LogoPoint foot1[]={{42,78},{39,91},{56,91},{56,96},{33,96},{37,78}};
    static const LogoPoint foot2[]={{58,77},{64,86},{76,86},{76,91},{60,91},{53,81}};
    polygon(x,y,body,sizeof(body)/sizeof(body[0]),teal);
    polygon(x,y,wing,sizeof(wing)/sizeof(wing[0]),0x102337);
    polygon(x,y,facet,sizeof(facet)/sizeof(facet[0]),0x8ff8e1);
    /* Eye stays readable when the approved vector is rasterised at 32 pixels. */
    box(x+23,y+9,2,2,0x102337);
    polygon(x,y,foot1,sizeof(foot1)/sizeof(foot1[0]),teal);
    polygon(x,y,foot2,sizeof(foot2)/sizeof(foot2[0]),teal);
}
static const u8* glyph(char c){
    if(c>='a'&&c<='z')c-=32;
    for(unsigned i=0;i<sizeof(glyphs)/sizeof(glyphs[0]);i++)if(glyphs[i].letter==c)return glyphs[i].rows;
    return glyphs[sizeof(glyphs)/sizeof(glyphs[0])-1].rows;
}
static void text(int x,int y,const char*s,unsigned scale,u32 rgb){
    for(;*s;s++,x+=6*scale){
        const u8*r=glyph(*s);
        for(unsigned j=0;j<7;j++)for(unsigned i=0;i<5;i++)if(r[j]&(16>>i))box(x+i*scale,y+j*scale,scale,scale,rgb);
    }
}
/* Original Sparrow Dot display style derived from our own 5x7 matrix. */
static void dot_text(int x,int y,const char*s,int step,u32 rgb){
    int rad=step/3;
    while(*s){
        unsigned c=(u8)*s++;const u8*r;
        if((c&0xe0)==0xc0&&((u8)*s&0xc0)==0x80){c=((c&31)<<6)|((u8)*s&63);s++;}
        if(c>=0x430&&c<=0x44f)c-=32;
        if(c==0x401||c==0x451)r=dot_yo;
        else if(c>=0x410&&c<=0x42f)r=dot_cyrillic[c-0x410];
        else r=glyph(c<128?(char)c:'?');
        for(unsigned j=0;j<7;j++)for(unsigned i=0;i<5;i++)if(r[j]&(16>>i))
            for(int dy=-rad;dy<=rad;dy++)for(int dx=-rad;dx<=rad;dx++)
                if(dx*dx+dy*dy<=rad*rad)box(x+(int)i*step+dx,y+(int)j*step+dy,1,1,rgb);
        x+=6*step;
    }
}
static void card(int x,int y,int w,int h,const char*title,const char*value,const char*sub){
    box(x,y,w,h,border);box(x+1,y+1,w-2,h-2,panel);
    text(x+12,y+12,title,1,muted);text(x+12,y+32,value,2,ink);text(x+12,y+54,sub,1,teal);
}
static void cpu_detect(void){
    u32 a,b,c,d;__asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"0"(0u));
    u32 words[3]={b,d,c};
    for(unsigned i=0;i<3;i++)for(unsigned j=0;j<4;j++)vendor[i*4+j]=(char)(words[i]>>(j*8));
    vendor[12]=0;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"0"(0x80000000u));
    if(a>=0x80000004u)for(unsigned i=0;i<3;i++){
        __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"0"(0x80000002u+i));
        u32 v[4]={a,b,c,d};for(unsigned k=0;k<4;k++)for(unsigned j=0;j<4;j++)cpu_brand[i*16+k*4+j]=(char)(v[k]>>(j*8));
    }
    cpu_brand[48]=0;
}
static void logline(const char*s){
    if(line_count==LINES){for(unsigned j=1;j<LINES;j++)copy(lines[j-1],lines[j],LINE_CAP);line_count--;}
    copy(lines[line_count++],s,LINE_CAP);serial(s);serial("\n");
}
static void hex(char*out,u64 n){
    const char*digits="0123456789ABCDEF";
    for(unsigned i=0;i<16;i++)out[i]=digits[(n>>(60-4*i))&15];
    out[16]=0;
}
static void diagnostic_line(const char*label,u64 value){
    char num[17];hex(num,value);serial(label);serial(num);serial("\n");
}
void kernel_exception(u64 vector,u64 error,u64 rip,u64 cr2){
    serial("SPARROW: PANIC - CPU EXCEPTION\n");
    diagnostic_line("VECTOR: ",vector);diagnostic_line("ERROR: ",error);
    diagnostic_line("RIP: ",rip);
    if(vector==14)diagnostic_line("CR2: ",cr2);
    if(hw.frame){
        int w=hw.width,h=hw.height;char a[72],n[24];
        box(0,0,w,h,0x211522);
        text(32,42,"SPARROW OS / KERNEL STOP",3,0xffaaaa);
        text(32,92,"CPU EXCEPTION DETECTED",2,ink);
        copy(a,"VECTOR: ",72);number(n,vector);append(a,n,72);text(32,144,a,2,ink);
        copy(a,"ERROR: ",72);hex(n,error);append(a,n,72);text(32,180,a,1,muted);
        copy(a,"INSTRUCTION: ",72);hex(n,rip);append(a,n,72);text(32,205,a,1,muted);
        if(vector==14){copy(a,"FAULT ADDRESS: ",72);hex(n,cr2);append(a,n,72);text(32,230,a,1,muted);}
        text(32,276,"EXECUTION HALTED. RESTART THE MACHINE.",1,teal);
    }
    for(;;)__asm__ volatile("cli; hlt");
}
static int memory_test(void){
    PhysStats before=phys_stats();
    if(before.free_pages<3)return 0;
    u64 a=phys_alloc(1),b=phys_alloc(2);
    int ok=a&&b&&a%PAGE_SIZE==0&&b%PAGE_SIZE==0&&
        (a+PAGE_SIZE<=b||b+2*PAGE_SIZE<=a)&&
        !phys_alloc(0)&&!phys_alloc(before.total_pages+1);
    PhysStats mid=phys_stats();
    ok=ok&&mid.free_pages+3==before.free_pages&&mid.live_allocations==before.live_allocations+2;
    if(a){ok=(!phys_free(a,2))&&ok;ok=phys_free(a,1)&&ok;ok=(!phys_free(a,1))&&ok;}
    if(b)ok=phys_free(b,2)&&ok;
    PhysStats after=phys_stats();
    return ok&&after.free_pages==before.free_pages&&after.live_allocations==before.live_allocations;
}
static void memory_info(void){
    PhysStats p=phys_stats();char line[72],n[24];
    copy(line,"MANAGED PAGES: ",72);number(n,p.total_pages);append(line,n,72);logline(line);
    copy(line,"FREE PAGES: ",72);number(n,p.free_pages);append(line,n,72);logline(line);
    copy(line,"LIVE ALLOCATIONS: ",72);number(n,p.live_allocations);append(line,n,72);logline(line);
}
static void vm_info(void){
    VmStats p=vm_stats();char line[72],n[24];
    copy(line,"OWN PAGE TABLES: ",72);number(n,p.tables);append(line,n,72);logline(line);
    copy(line,"MAPPED PAGES: ",72);number(n,p.mapped_pages);append(line,n,72);logline(line);
    copy(line,"RO / NX / ABSENT FAULTS: ",72);
    number(n,p.ro_faults);append(line,n,72);append(line," / ",72);
    number(n,p.nx_faults);append(line,n,72);append(line," / ",72);
    number(n,p.absent_faults);append(line,n,72);logline(line);
    copy(line,"STACK GUARD FAULTS: ",72);number(n,p.guard_faults);append(line,n,72);logline(line);
}
static void task_info(void){
    ScheduleStats q=scheduler_stats();char line[72],n[24];
    copy(line,"TIMER TICKS: ",72);number(n,q.ticks);append(line,n,72);logline(line);
    copy(line,"CONTEXT SWITCHES: ",72);number(n,q.switches);append(line,n,72);logline(line);
    for(unsigned i=0;i<WORKER_COUNT;i++){
        copy(line,i?"WORKER B: ":"WORKER A: ",72);number(n,q.work[i]);append(line,n,72);logline(line);
    }
    logline(q.enabled?"WORKERS: RUNNABLE":"WORKERS: PAUSED");
    copy(line,"CONTEXT ERRORS: ",72);number(n,q.faults);append(line,n,72);logline(line);
}
static void draw_tasks(void){
    if(!hw.frame)return;
    const int w=hw.width,h=hw.height,small=w<800,m=small?16:32,y=small?78:94;
    ScheduleStats q=scheduler_stats();last_tasks_draw=q.ticks;
    box(m,y-4,w-2*m,h-y-54,panel);
    text(m+16,y+15,"TASK MONITOR",2,ink);
    text(m+16,y+43,"NATIVE KERNEL TASKS / ROUND ROBIN / IRQ0",1,teal);
    char n[32],tmp[24];int cw=(w-2*m-48)/3;
    number(n,q.ticks);card(m+16,y+62,cw,84,"TIMER TICKS",n,"PIT ~100 HZ");
    number(n,q.switches);card(m+24+cw,y+62,cw,84,"SWITCHES",n,"PREEMPTIVE");
    number(n,q.faults);card(m+32+2*cw,y+62,cw,84,"CONTEXT ERRORS",n,q.faults?"FAILED":"REGISTER / STACK OK");
    int rows=y+171;
    text(m+16,rows,"TASK / STATE",1,muted);
    text(m+(w-2*m)*42/100,rows,"CPU TICKS",1,muted);
    text(m+(w-2*m)*60/100,rows,"DISPATCHES",1,muted);
    text(m+(w-2*m)*78/100,rows,"ITERATIONS",1,muted);
    const char* names[]={"0  DESKTOP","1  WORKER A","2  WORKER B"};
    for(unsigned i=0;i<TASK_COUNT;i++){
        int ry=rows+22+i*66;box(m+16,ry,w-2*m-32,58,0x102337);
        text(m+26,ry+9,names[i],small?1:2,ink);
        text(m+26,ry+33,i&& !q.enabled?"PAUSED":i==q.running?"RUNNING":"READY",1,i&&!q.enabled?muted:teal);
        number(n,q.task_ticks[i]);text(m+(w-2*m)*42/100,ry+12,n,1,ink);
        number(n,q.dispatches[i]);text(m+(w-2*m)*60/100,ry+12,n,1,ink);
        if(i){number(n,q.work[i-1]);text(m+(w-2*m)*78/100,ry+12,n,1,teal);}
        else text(m+(w-2*m)*78/100,ry+12,"--",1,muted);
        int bw=(w-2*m)*35/100;
        box(m+(w-2*m)*42/100,ry+35,bw,6,0x29495b);
        unsigned share=q.ticks?(unsigned)(q.task_ticks[i]*100/q.ticks):0;
        box(m+(w-2*m)*42/100,ry+35,bw*share/100,6,teal);
        number(tmp,share);append(tmp,"%",sizeof(tmp));text(m+(w-2*m)*78/100,ry+31,tmp,1,muted);
    }
    text(m+16,rows+235,"P: PAUSE / RESUME WORKERS   /   F2: TASKS, SCHEDTEST",1,teal);
    text(m+16,rows+258,"KERNEL THREADS SHARE ONE ADDRESS SPACE. F5: USER PROCESS LAB.",1,muted);
}
static void user_info(void){
    UserStats q=user_stats();char line[72],n[24];
    copy(line,"USER RUNS: ",72);number(n,q.runs);append(line,n,72);logline(line);
    copy(line,"SYSTEM CALLS: ",72);number(n,q.syscalls);append(line,n,72);logline(line);
    copy(line,"KERNEL READS DENIED: ",72);number(n,q.denied_reads);append(line,n,72);logline(line);
    copy(line,"USER FAULTS CONTAINED: ",72);number(n,q.contained_faults);append(line,n,72);logline(line);
    for(unsigned i=0;i<2;i++){
        copy(line,i?"PID 2 MARKER: ":"PID 1 MARKER: ",72);number(n,q.markers[i]);append(line,n,72);logline(line);
    }
}
static void process_info(void){
    UserStats q=user_stats();char line[72],n[24];
    copy(line,"PROCESSES CREATED: ",72);number(n,q.created);append(line,n,72);logline(line);
    copy(line,"PROCESSES REAPED: ",72);number(n,q.reaped);append(line,n,72);logline(line);
    copy(line,"READY JOBS: ",72);number(n,q.live);append(line,n,72);logline(line);
    copy(line,"CANCELLED JOBS: ",72);number(n,q.cancelled);append(line,n,72);logline(line);
    copy(line,"LIFECYCLE PASSES: ",72);number(n,q.cycles);append(line,n,72);logline(line);
}
static void preempt_info(void){
    UserStats q=user_stats();char line[72],n[24];
    copy(line,"USER TIMER TICKS: ",72);number(n,q.preempt_ticks);append(line,n,72);logline(line);
    copy(line,"USER CR3 SWITCHES: ",72);number(n,q.preempt_switches);append(line,n,72);logline(line);
    for(unsigned i=0;i<2;i++){
        copy(line,i?"USER B COUNTER: ":"USER A COUNTER: ",72);number(n,q.preempt_work[i]);append(line,n,72);logline(line);
        copy(line,i?"USER B ADVANCING SLICES: ":"USER A ADVANCING SLICES: ",72);number(n,q.preempt_advances[i]);append(line,n,72);logline(line);
    }
    copy(line,"PREEMPTION PASSES: ",72);number(n,q.preempt_passes);append(line,n,72);logline(line);
}
static void bg_info(void){
    UserStats q=user_stats();char line[72],n[24];
    logline(q.bg_enabled?"BACKGROUND ON":"BACKGROUND OFF");
    for(unsigned j=0;j<2;j++){
        copy(line,j?"BG B TICKS: ":"BG A TICKS: ",72);number(n,q.bg_ticks[j]);append(line,n,72);logline(line);
        copy(line,j?"BG B WORK: ":"BG A WORK: ",72);number(n,q.bg_work[j]);append(line,n,72);logline(line);
        copy(line,j?"BG B SLICES: ":"BG A SLICES: ",72);number(n,q.bg_slices[j]);append(line,n,72);logline(line);
    }
    copy(line,"BG FAULTS: ",72);number(n,q.bg_faults);append(line,n,72);logline(line);
    copy(line,"BG MAIN TICKS: ",72);number(n,q.bg_main_ticks);append(line,n,72);logline(line);
    for(unsigned j=0;j<2;j++){
        copy(line,j?"BG KERNEL B WORK: ":"BG KERNEL A WORK: ",72);number(n,q.bg_kernel_work[j]);append(line,n,72);logline(line);
    }
    copy(line,"BG PASSES: ",72);number(n,q.bg_passes);append(line,n,72);logline(line);
}
static void bg_command(int action){
    if(action==2){logline(user_bg_start(1)?"BACKGROUND FAULT TEST STARTED":"BACKGROUND START REQUIRES EMPTY JOB QUEUE");return;}
    if(action==1||user_bg_enabled()){
        if(!user_bg_enabled()){logline("BACKGROUND ALREADY OFF");return;}
        logline(user_bg_stop()?"BACKGROUND STOP / VERIFY: PASS":"BACKGROUND STOP / VERIFY: FAIL");
        bg_info();return;
    }
    logline(user_bg_start(0)?"BACKGROUND PAIR STARTED":"BACKGROUND START REQUIRES EMPTY JOB QUEUE");
}
static void process_command(char action){
    u64 pid=0;char line[72],n[24];
    if(action=='b'){bg_command(0);return;}
    if(action=='x'){bg_command(2);return;}
    if(user_bg_enabled()){logline("STOP BACKGROUND FIRST (B)");return;}
    if(action=='u'){logline(user_preempt_test()?"USER PREEMPTION TEST: PASS":"USER PREEMPTION TEST: FAIL (REQUIRES EMPTY JOB QUEUE)");preempt_info();return;}
    if(action=='t'){logline(user_lifecycle_test()?"PROCESS LIFECYCLE TEST: PASS":"PROCESS LIFECYCLE TEST: FAIL (REQUIRES EMPTY JOB QUEUE)");return;}
    if(action=='n'){pid=user_spawn();copy(line,"CREATED PID: ",72);}
    else if(action=='r'){pid=user_run_next();copy(line,"RAN AND REAPED PID: ",72);}
    else{pid=user_stop_next();copy(line,"CANCELLED PID: ",72);}
    if(!pid){logline("NO JOB AVAILABLE OR JOB LIMIT REACHED");return;}
    number(n,pid);append(line,n,72);logline(line);
}
static void draw_users(void){
    const int w=hw.width,h=hw.height,small=w<800,m=small?16:32,y=small?78:94;
    UserStats q=user_stats();last_users_draw=scheduler_stats().ticks;char line[72],n[24];int cw=(w-2*m-48)/3;
    box(m,y-4,w-2*m,h-y-54,panel);
    text(m+16,y+15,"USER PROCESS MANAGER",2,ink);
    text(m+16,y+43,"UNIFIED CPL0 + CPL3 SCHEDULER / ISOLATED MEMORY",1,teal);
    number(n,q.created);card(m+16,y+62,cw,84,"CREATED",n,"DYNAMIC JOBS");
    number(n,q.reaped);card(m+24+cw,y+62,cw,84,"REAPED",n,"PAGES + TABLES FREED");
    number(n,q.live);card(m+32+2*cw,y+62,cw,84,"READY JOBS",n,"6 JOB SLOTS");
    int rows=y+165;
    text(m+16,rows,"N NEW   R RUN   S CANCEL   T STRESS   U BOUNDED   B BACKGROUND   X FAULT",1,muted);
    for(unsigned i=0;i<6;i++){
        int x=m+16+(i%3)*(cw+8),ry=rows+22+(i/3)*58;
        box(x,ry,cw,48,0x102337);
        copy(line,q.bg_enabled&&i<2?(q.bg_alive[i]?"BG RUNNABLE PID ":"FAULTED PID "):q.pid[i]?"READY  PID ":"EMPTY SLOT ",72);number(n,q.pid[i]?q.pid[i]:i+1);append(line,n,72);
        text(x+10,ry+16,line,1,q.pid[i]?teal:muted);
    }
    copy(line,"LAST REAPED PID: ",72);number(n,q.last_pid);append(line,n,72);append(line,"   EXIT: ",72);number(n,q.last_exit);append(line,n,72);text(m+16,rows+148,line,1,ink);
    copy(line,"LIFECYCLE PASSES: ",72);number(n,q.cycles);append(line,n,72);append(line,"   CANCELLED: ",72);number(n,q.cancelled);append(line,n,72);text(m+16,rows+170,line,1,teal);
    copy(line,"RING 3 RUNS: ",72);number(n,q.runs);append(line,n,72);append(line,"   FAULTS CONTAINED: ",72);number(n,q.contained_faults);append(line,n,72);text(m+16,rows+192,line,1,teal);
    text(m+16,rows+219,q.lifecycle_ok?"[ PASS ] 128 CREATE / RUN / REAP CYCLES; NO LEAKS":"[ PENDING / FAIL ] LIFECYCLE TEST",1,q.lifecycle_ok?teal:0xffaaaa);
    text(m+16,rows+239,user_ok?"[ PASS ] PRIVATE ADDRESS SPACES / HARDWARE ISOLATION":"[ FAIL ] ISOLATION",1,user_ok?teal:0xffaaaa);
    text(m+16,rows+259,q.preempt_ok?"[ PASS ] TIMER PREEMPTION / NO VOLUNTARY YIELD":"[ PENDING / FAIL ] TIMER PREEMPTION",1,q.preempt_ok?teal:0xffaaaa);
    copy(line,"USER IRQ TICKS: ",72);number(n,q.preempt_ticks);append(line,n,72);append(line,"   CR3 SWITCHES: ",72);number(n,q.preempt_switches);append(line,n,72);text(m+16,rows+281,line,1,ink);
    copy(line,"WORKER A: ",72);number(n,q.preempt_work[0]);append(line,n,72);append(line,"   WORKER B: ",72);number(n,q.preempt_work[1]);append(line,n,72);text(m+16,rows+303,line,1,teal);
    copy(line,"ADVANCING SLICES A/B: ",72);number(n,q.preempt_advances[0]);append(line,n,72);append(line," / ",72);number(n,q.preempt_advances[1]);append(line,n,72);text(m+16,rows+325,line,1,teal);
    text(m+16,rows+347,q.bg_enabled?"BACKGROUND PAIR ACTIVE / DESKTOP AND KERNEL TASKS RUN":"BACKGROUND PAIR STOPPED",1,q.bg_enabled?teal:muted);
    copy(line,"BG A WORK: ",72);number(n,q.bg_work[0]);append(line,n,72);append(line,"   BG B WORK: ",72);number(n,q.bg_work[1]);append(line,n,72);text(m+16,rows+369,line,1,teal);
    copy(line,"BG SLICES A/B: ",72);number(n,q.bg_slices[0]);append(line,n,72);append(line," / ",72);number(n,q.bg_slices[1]);append(line,n,72);append(line,"   FAULTS: ",72);number(n,q.bg_faults);append(line,n,72);text(m+16,rows+391,line,1,ink);
    text(m+16,rows+413,q.bg_ok?"[ PASS ] BACKGROUND STOP / MEMORY RECLAIM":"B: START / STOP   X: FAULT TEST",1,q.bg_ok?teal:muted);
}
static void app_info(void){
    AppStats q=user_app_stats();char line[72],n[24];
    copy(line,"APP LOADED: ",72);number(n,q.loaded);append(line,n,72);logline(line);
    copy(line,"APP FINISHED: ",72);number(n,q.finished);append(line,n,72);logline(line);
    copy(line,"FORMAT REJECTIONS: ",72);number(n,q.rejected);append(line,n,72);logline(line);
    copy(line,"BAD USER POINTERS: ",72);number(n,q.bad_pointers);append(line,n,72);logline(line);
    copy(line,"APP TIMEOUTS: ",72);number(n,q.timeouts);append(line,n,72);logline(line);
    copy(line,"APP FAULTS: ",72);number(n,q.faults);append(line,n,72);logline(line);
    copy(line,"APP TEST PASSES: ",72);number(n,q.test_passes);append(line,n,72);logline(line);
    copy(line,"APP OUTPUT: ",72);append(line,q.output,72);logline(line);
    copy(line,"APP EXIT STATUS: ",72);number(n,q.last_status);append(line,n,72);logline(line);
}
static void app_command(char c){
    if(c=='t'){logline(user_app_selftest()?"SPX LOADER TEST: PASS":"SPX LOADER TEST: FAIL");app_info();return;}
    unsigned index=c=='h'?0:c=='c'?1:c=='s'?2:3;
    logline(user_app_launch(index)?"SPX APP RUN: PASS":"SPX APP RUN: FAIL");app_info();
}
static void draw_apps(void){
    int w=hw.width,h=hw.height,m=w<800?16:32,y=w<800?78:94,cw=(w-2*m-48)/3;
    AppStats q=user_app_stats();char n[24],line[72];
    box(m,y-4,w-2*m,h-y-54,panel);
    text(m+16,y+15,"SPARROW APPLICATION CENTER",2,ink);
    text(m+16,y+43,"SPX1 / NATIVE X86-64 / SEPARATE EXECUTABLE PACKAGES",1,teal);
    number(n,q.loaded);card(m+16,y+62,cw,84,"LOADED",n,"VALIDATED SPX PACKAGES");
    number(n,q.finished);card(m+24+cw,y+62,cw,84,"FINISHED",n,"ADDRESS SPACES REAPED");
    number(n,q.rejected);card(m+32+2*cw,y+62,cw,84,"REJECTED FILES",n,"INVALID FORMAT / CRC");
    int rows=y+165;
    text(m+16,rows,"BOOT APPLICATION CATALOG  /  KEYBOARD",1,muted);
    box(m+16,rows+22,cw+cw/2,80,0x102337);text(m+28,rows+35,"H  HELLO.SPX",2,ink);text(m+28,rows+63,"GREETING + ZERO-FILLED DATA",1,teal);
    int xx=m+24+cw+cw/2;
    box(xx,rows+22,cw+cw/2,80,0x102337);text(xx+12,rows+35,"C  CALC.SPX",2,ink);text(xx+12,rows+63,"INTEGER CALCULATION + COPY CHECK",1,teal);
    text(m+16,rows+118,"T: FULL LOADER TEST    S: TIMER LIMIT    F: ISOLATED FAULT",1,muted);
    copy(line,"LAST APP: ",72);append(line,q.name[0]?q.name:"NONE",72);append(line,"   PID: ",72);number(n,q.last_pid);append(line,n,72);text(m+16,rows+149,line,1,ink);
    box(m+16,rows+172,w-2*m-32,72,0x102337);
    text(m+28,rows+185,"APPLICATION OUTPUT",1,muted);text(m+28,rows+208,q.output[0]?q.output:"(NO OUTPUT)",2,teal);
    copy(line,"INVALID POINTER REQUESTS: ",72);number(n,q.bad_pointers);append(line,n,72);text(m+16,rows+262,line,1,teal);
    copy(line,"TIMER STOPS: ",72);number(n,q.timeouts);append(line,n,72);append(line,"   USER FAULTS: ",72);number(n,q.faults);append(line,n,72);text(m+16,rows+284,line,1,ink);
    copy(line,"LAST EXIT: ",72);number(n,q.last_status);append(line,n,72);append(line,"   LOADER TEST PASSES: ",72);number(n,q.test_passes);append(line,n,72);text(m+16,rows+306,line,1,ink);
    text(m+16,rows+331,q.ok?"[ PASS ] FORMAT / DATA COPY / TIMER / FAULT / MEMORY":"T: RUN FULL LOADER SELF TEST",1,q.ok?teal:muted);
    text(m+16,rows+353,"PACKAGED FILES IN BOOT CATALOG. NO DISK FILESYSTEM YET.",1,muted);
}
static void disk_report(void){
    char line[72],n[24];copy(line,"BLOCK DEVICES: ",72);number(n,disk_count());append(line,n,72);logline(line);
    for(unsigned i=0;i<disk_count();i++){
        DiskInfo d=disk_info(i);if(d.transport==DISK_RAM){logline("RAM TEST DISK / F8 FORMAT LAB / VOLATILE");continue;}copy(line,"DISK ",72);number(n,i+1);append(line,n,72);append(line,d.transport==DISK_USB?" USB MASS STORAGE / ":d.transport==DISK_NVME?" NVME SSD / ":d.rotation==1?" SATA SSD / ":d.rotation>=1025&&d.rotation<65535?" SATA HDD / ":" SATA / ",72);append(line,volumes[i].mounted?"GPT FAT32":"UNMOUNTED",72);logline(line);
        copy(line,"SECTORS: ",72);number(n,d.sectors);append(line,n,72);append(line,"   READS: ",72);number(n,d.reads);append(line,n,72);logline(line);
    }
}
static int read_fixture(unsigned i,const char name[11],const char*prefix,const char*pattern){
    usize n=0;if(!fat_read(&volumes[i],name,disk_buffer,sizeof(disk_buffer),&n))return 0;
    unsigned k=0;for(;prefix[k];k++)if(k>=n||disk_buffer[k]!=(u8)prefix[k])return 0;
    if(n!=k+640)return 0;
    for(unsigned j=0;j<640;j++)if(disk_buffer[k+j]!=(u8)pattern[j%16])return 0;
    return 1;
}
static int disk_readtest(void){
    if(disk_count()<4||!volumes[0].mounted||!volumes[1].mounted||!volumes[2].mounted||!volumes[3].mounted||
       disk_info(0).transport!=DISK_SATA||disk_info(1).transport!=DISK_SATA||disk_info(2).transport!=DISK_NVME||disk_info(3).transport!=DISK_USB)return 0;
    usize n=0;
    if(!fat_read(&volumes[0],"README  TXT",disk_buffer,sizeof(disk_buffer),&n)||n<20)return 0;
    const char*boot="SPARROW OS BOOT DISK";for(unsigned i=0;boot[i];i++)if(disk_buffer[i]!=(u8)boot[i])return 0;
    if(!read_fixture(1,"MEDIA   TXT","SPARROW SATA DATA MEDIA\r\nREAD ONLY TEST\r\n","0123456789ABCDEF")||
       !read_fixture(2,"NVME    TXT","SPARROW NVME DATA MEDIA\r\nREAD ONLY TEST\r\n","FEDCBA9876543210")||
       !read_fixture(3,"USB     TXT","SPARROW USB DATA MEDIA\r\nREAD ONLY TEST\r\n","0011223344556677"))return 0;
    copy(disk_preview,"FOUR MEDIA / SATA NVME USB / FRAGMENTED FAT CHAINS",72);return 1;
}
static void disk_command(char c){
    path_mode=0;
    if(c=='1'||c=='2'||c=='3'||c=='4'){
        unsigned i=(unsigned)(c-'1');if(i<disk_count()&&disk_info(i).transport!=DISK_RAM){selected_disk=i;fragment_preview[0]=0;}return;
    }
    if(c=='f'){
        u32 clusters=0,extents=0;char n[24];unsigned i=selected_disk;const char *name="README  TXT";
        if(i==1)name="MEDIA   TXT";else if(i==2)name="NVME    TXT";else if(i==3)name="USB     TXT";
        if(i<disk_count()&&fat_analyze(&volumes[i],name,&clusters,&extents)){
            copy(fragment_preview,"FRAGMENT ANALYSIS: ",72);number(n,clusters);append(fragment_preview,n,72);
            append(fragment_preview," CLUSTERS / ",72);number(n,extents);append(fragment_preview,n,72);append(fragment_preview," EXTENTS",72);
        }else copy(fragment_preview,"FRAGMENT ANALYSIS: FILE NOT FOUND / INVALID CHAIN",72);
        logline(fragment_preview);return;
    }
    if(c=='r'){disk_test_ok=disk_readtest();logline(disk_test_ok?"NATIVE DISK READ TEST: PASS":"NATIVE DISK READ TEST: FAIL / TEST MEDIA REQUIRED");disk_report();return;}
    usize n=0;unsigned transport=disk_info(selected_disk).transport;
    disk_app_ok=selected_disk<disk_count()&&volumes[selected_disk].mounted&&
        fat_read(&volumes[selected_disk],transport==DISK_USB?"USBAPP  SPX":transport==DISK_NVME?"NVMEAPP SPX":"DISKAPP SPX",disk_buffer,sizeof(disk_buffer),&n)&&user_app_disk(disk_buffer,n,transport);
    logline(disk_app_ok?"DISK SPX EXECUTION: PASS":"DISK SPX EXECUTION: FAIL / SELECT TEST MEDIA");
    if(disk_app_ok)app_info();
}
/* Render validated UTF-8 names in our own ASCII/Cyrillic font. Other
 * Unicode characters remain intact in the API and serial output. */
static const u8* code_glyph(char c);
static void name_text(int x,int y,const char*s,unsigned max,u32 rgb){
    for(unsigned n=0;*s&&n<max;n++,x+=12){
        unsigned c=(u8)*s++;const u8*r;
        if(c>=0xc0&&c<0xe0){c=((c&31)<<6)|((u8)*s++&63);}
        else if(c>=0xe0&&c<0xf0){s+=2;c='?';}
        else if(c>=0xf0){s+=3;c='?';}
        if(c>=0x430&&c<=0x44f)c-=32;
        if(c==0x401||c==0x451)r=dot_yo;
        else if(c>=0x410&&c<=0x42f)r=dot_cyrillic[c-0x410];
        else if(c>=32&&c<=126)r=code_glyph((char)c);
        else r=glyph('?');
        for(unsigned j=0;j<7;j++)for(unsigned i=0;i<5;i++)if(r[j]&(16>>i))box(x+i*2,y+j*2,2,2,rgb);
    }
}
static void draw_path(void){
    int w=hw.width,h=hw.height,m=w<800?16:32,y=w<800?78:94;
    box(m,y-4,w-2*m,h-y-54,panel);
    dot_text(m+16,y+14,"FILE BROWSER",5,teal);
    if(w>=960)dot_text(m+410,y+14,"КАТАЛОГИ",5,ink);
    text(m+16,y+55,"READ ONLY / GPT FAT32 / LONG NAMES / NESTED DIRECTORIES",1,muted);
    text(m+16,y+81,path_label,1,ink);
    text(m+16,y+105,path_notice,1,teal);
    if(path_mode==1){
        unsigned visible=(unsigned)((h>y+230?(h-y-230):0)/30);
        if(visible>FAT_LIST_LIMIT)visible=FAT_LIST_LIMIT;
        for(unsigned i=0;i<path_count&&i<visible;i++){
            int yy=y+132+i*30;box(m+16,yy,w-2*m-32,26,0x102337);
            text(m+28,yy+9,path_rows[i].file.directory?"DIR":"FILE",1,teal);
            name_text(m+76,yy+6,path_rows[i].display,(unsigned)((w-2*m-236)/12),ink);
            text(w-m-150,yy+9,path_rows[i].file.name,1,muted);
        }
        if(path_more||path_count>visible)text(m+16,h-100,"LIST LIMITED / MORE ENTRIES EXIST",1,muted);
    }else{
        box(m+16,y+132,w-2*m-32,84,0x102337);
        text(m+28,y+145,"BYTE PREVIEW (FIRST 70 PRINTABLE CHARACTERS)",1,muted);
        name_text(m+28,y+173,path_preview,(unsigned)((w-2*m-64)/12),ink);
    }
    text(m+16,h-76,"F2: FATDIR DEVICE /PATH   FATOPEN DEVICE /PATH   1-4: STORAGE OVERVIEW",1,muted);
}
static void draw_disks(void){
    if(path_mode){draw_path();return;}
    int w=hw.width,h=hw.height,m=w<800?16:32,y=w<800?78:94;
    char line[72],n[24];
    box(m,y-4,w-2*m,h-y-54,panel);
    dot_text(m+16,y+14,"STORAGE",6,teal);
    if(w>=800)dot_text(m+330,y+14,"ХРАНИЛИЩЕ",6,ink);
    text(m+16,y+58,"SPARROW DOT / SATA + NVME + USB BLOCK LAYER / READ ONLY",1,muted);
    int cw=(w-2*m-56)/4;
    for(unsigned i=0;i<4;i++){
        int x=m+16+(int)i*(cw+8);DiskInfo d=disk_info(i);
        box(x,y+78,cw,94,i==selected_disk?0x254557:0x102337);
        copy(line,"DEVICE ",72);number(n,i+1);append(line,n,72);append(line,i<disk_count()&&d.transport!=DISK_RAM?(d.transport==DISK_USB?" / USB":d.transport==DISK_NVME?" / NVME":d.rotation==1?" / SSD":d.rotation>=1025&&d.rotation<65535?" / HDD":" / SATA"):" / NOT DETECTED",72);
        text(x+12,y+91,line,2,ink);
        if(i<disk_count()&&d.transport!=DISK_RAM){
            copy(line,"MODEL: ",72);append(line,d.model,72);text(x+12,y+119,line,1,muted);
            copy(line,"CAPACITY: ",72);number(n,d.sectors/2048);append(line,n,72);append(line," MIB / ",72);append(line,volumes[i].mounted?"GPT FAT32":"UNMOUNTED",72);text(x+12,y+143,line,1,teal);
        }
    }
    int ry=y+192;
    text(m+16,ry,"1-4 SELECT    R READ TEST    A RUN APP    F FRAGMENT ANALYSIS",1,muted);
    FatFile list[FAT_LIST_LIMIT];unsigned count=selected_disk<disk_count()?fat_list(&volumes[selected_disk],list):0;
    text(m+16,ry+26,"ROOT DIRECTORY (FAST 8.3 VIEW) / F2 FATDIR 2 /",1,ink);
    for(unsigned i=0;i<count&&i<6;i++){
        int yy=ry+44+i*31;box(m+16,yy,w-2*m-32,26,0x102337);
        text(m+28,yy+8,list[i].name,1,teal);
        copy(line,list[i].directory?"DIRECTORY":"BYTES: ",72);
        if(!list[i].directory){number(n,list[i].bytes);append(line,n,72);}
        text(m+260,yy+8,line,1,ink);
    }
    text(m+16,ry+240,disk_test_ok?"[ PASS ] FOUR DEVICES / THREE DRIVERS / FAT CHAINS":"R: RUN NATIVE READ TEST",1,disk_test_ok?teal:muted);
    text(m+16,ry+263,disk_preview[0]?disk_preview:"NO TEST FILE READ YET",1,muted);
    text(m+16,ry+286,disk_app_ok?"[ PASS ] SEPARATE SPX LOADED FROM BLOCK DEVICE":"A: RUN TEST SPX ON SELECTED DATA MEDIA",1,disk_app_ok?teal:muted);
    if(disk_app_ok){AppStats a=user_app_stats();text(m+16,ry+309,a.output,1,ink);}
    text(m+16,ry+333,fragment_preview[0]?fragment_preview:"F: READ-ONLY FRAGMENT ANALYSIS / NO DEFRAG YET",1,teal);
    text(m+16,ry+355,"F8: RAM FORMAT LAB. HARDWARE READ ONLY. DEFRAG PLANNED.",1,muted);
}

static void draw_format(void){
    int w=hw.width,h=hw.height,m=w<800?16:32,y=w<800?78:94;
    RamStatus r=ram_status();char n[24],line[72];
    box(m,y-4,w-2*m,h-y-54,panel);
    dot_text(m+16,y+14,"FORMAT LAB",5,teal);
    if(w>=1000)dot_text(m+360,y+14,"ФОРМАТ",5,ink);
    text(m+16,y+54,"ONLY VOLATILE MEMORY / NEVER SATA, NVME OR USB",1,teal);
    box(m+16,y+80,w-2*m-32,108,0x102337);
    text(m+30,y+94,"SPARROW RAM TEST",2,ink);
    text(m+30,y+126,"66 MIB LOGICAL / GPT + FAT32 / 64 MIB PARTITION",1,muted);
    text(m+30,y+150,"EMPTY AFTER REBOOT. NO PHYSICAL DISK WRITES.",1,teal);
    int yy=y+209;
    text(m+16,yy,"F2 TERMINAL: FORMATRAM TO PREVIEW",1,ink);
    text(m+16,yy+24,"CONFIRMRAM TO APPLY / CANCELRAM TO CANCEL",1,ink);
    text(m+16,yy+48,"RAMFILE TO CREATE SAMPLE / RAMCHECK TO VERIFY",1,ink);
    box(m+16,yy+79,w-2*m-32,112,r.state==RAM_PLANNED?0x493722:0x102337);
    if(r.state==RAM_PLANNED){
        text(m+28,yy+93,"CONFIRMATION REQUIRED",2,0xffd18a);
        text(m+28,yy+126,"RAM TEST DATA WILL BE LOST. REAL DISKS ARE EXCLUDED.",1,ink);
        text(m+28,yy+150,"TYPE CONFIRMRAM IN TERMINAL OR CANCELRAM",1,0xffd18a);
    }else if(r.state==RAM_FAILED){
        text(m+28,yy+93,"FORMAT FAILED / RAM ONLY",2,0xffaaaa);
    }else{
        text(m+28,yy+93,r.state==RAM_CANCELLED?"PLAN CANCELLED":r.generation?"FAT32 FORMAT VERIFIED":"NO FORMAT REQUEST YET",2,r.generation?teal:ink);
        copy(line,"COMPLETED FORMATS: ",72);number(n,r.generation);append(line,n,72);
        append(line,r.mounted?" / FAT32 MOUNTED":" / NOT MOUNTED",72);text(m+28,yy+126,line,1,muted);
        text(m+28,yy+150,r.sample?"SAMPLE.TXT PRESENT / READ BACK VERIFIED":r.mounted?"ROOT DIRECTORY AVAILABLE / F9 FILES":"NO FILES WRITTEN",1,teal);
    }
    text(m+16,yy+215,"PHYSICAL FORMAT / DEFRAGMENTATION / TRIM NOT AVAILABLE",1,muted);
}
static void format_command(const char *c){
    if(eq(c,"formatram"))logline(ram_plan()?"RAM FORMAT PLAN: GPT FAT32 / VOLATILE ONLY":"RAM FORMAT PLAN: FAIL");
    else if(eq(c,"confirmram")){int ok=ram_confirm();if(ok){file_result[0]=0;file_preview[0]=0;copy(file_dir,"/",RAM_PATH_CAP);}logline(ok?"RAM FORMAT: PASS / EMPTY FAT32 MOUNTED":"RAM FORMAT: DENIED OR FAILED");}
    else if(eq(c,"cancelram"))logline(ram_cancel()?"RAM FORMAT: CANCELLED":"RAM FORMAT: NO PLAN");
    else if(eq(c,"ramfile"))logline(ram_seed()?"RAM SAMPLE: WRITE AND READ PASS":"RAM SAMPLE: DENIED OR FAILED");
    else logline(ram_verify_sample()?"RAM SAMPLE: READ PASS":"RAM SAMPLE: ABSENT OR FAILED");
    view=7;
}


static void draw_files(void){
    int w=hw.width,h=hw.height,m=w<800?16:32,y=w<800?78:94;
    FatFile list[FAT_LIST_LIMIT];unsigned count=0;char n[24],line[72];
    if(!ram_dir_list(file_dir,list,&count)){copy(file_dir,"/",RAM_PATH_CAP);(void)ram_dir_list(file_dir,list,&count);}
    box(m,y-4,w-2*m,h-y-54,panel);
    dot_text(m+16,y+14,"FILE MANAGER",5,teal);
    text(m+16,y+58,"RAM TEST VOLUME / 8 ITEMS / 32 KIB PER FILE / VOLATILE",1,muted);
    text(m+16,y+82,"F2: RAMMKDIR /DOCS   RAMDIR /DOCS   RAMRMDIR /DOCS",1,ink);
    text(m+16,y+103,"RAMNEW /DOCS/NOTE.TXT TEXT   RAMREAD   RAMEDIT   RAMDEL",1,ink);
    box(m+16,y+126,w-2*m-32,256,0x102337);
    copy(line,"FOLDER: ",72);append(line,file_dir,72);text(m+30,y+138,line,1,muted);text(m+500,y+138,"TYPE / BYTES",1,muted);
    for(unsigned i=0;i<count&&i<8;i++){
        int yy=y+165+i*24;text(m+30,yy,list[i].name,1,teal);number(n,list[i].bytes);text(m+500,yy,list[i].directory?"FOLDER":n,1,ink);
    }
    if(!count)text(m+30,y+165,ram_status().mounted?"EMPTY":"F8: FORMAT RAM DISK FIRST",1,muted);
    copy(line,"ITEMS IN FOLDER: ",72);number(n,count);append(line,n,72);append(line," / 8 TOTAL CAPACITY",72);text(m+16,y+394,line,1,ink);
    text(m+16,y+420,file_result[0]?file_result:"NO FILE OPERATION YET",1,teal);
    text(m+16,y+444,file_preview[0]?file_preview:"TEXT PREVIEW / ASCII CLI",1,muted);
    ArchiveStatus ar=archive_status();
    if(ar.state==ARCHIVE_OFF)text(m+16,y+468,"VOLATILE ONLY / NO WRITABLE VM LAB DISK",1,muted);
    else if(ar.state==ARCHIVE_INVALID)text(m+16,y+468,"ARCHIVE INVALID / SESSION ONLY",1,muted);
    else {
        copy(line,"VM LAB: RAMSAVE / RAMRESTORE (EMPTY RAM ONLY) / GEN ",72);number(n,ar.sequence);append(line,n,72);text(m+16,y+468,line,1,teal);
        copy(line,"SAVED ITEMS: ",72);number(n,ar.count);append(line,n,72);text(m+16,y+487,line,1,muted);
    }
}
static void draw_appearance(void){
    int w=hw.width,h=hw.height,m=w<800?16:32,y=w<800?78:94,cw=(w-2*m-64)/5;
    box(m,y-4,w-2*m,h-y-54,panel);
    dot_text(m+16,y+14,"APPEARANCE",5,teal);
    if(w>=1000)dot_text(m+350,y+14,"ТЕМЫ",5,ink);
    text(m+16,y+58,"ORIGINAL SPARROW PALETTES / WHOLE SYSTEM",1,muted);
    for(unsigned i=0;i<5;i++){
        int x=m+16+(cw+8)*(int)i;unsigned prior=theme;theme=i;
        box(x,y+88,cw,127,0x102337);box(x+8,y+96,cw-16,40,0x29495b);
        box(x+16,y+104,cw-32,24,teal);text(x+12,y+155,theme_names[i],1,ink);
        text(x+12,y+180,i==prior?"SELECTED":"PREVIEW",1,muted);theme=prior;
        if(i==theme){box(x,y+213,cw,3,teal);}
    }
    text(m+16,y+245,"1 DARK   2 LIGHT   3 OCEAN   4 SUNSET   5 GRAPHITE",1,ink);
    char line[72];copy(line,"ACTIVE THEME: ",72);append(line,theme_names[theme],72);
    text(m+16,y+283,line,2,teal);
    SettingsStatus pref=settings_status();
    text(m+16,y+318,pref.state==SETTINGS_RESTORED?"SETTINGS RESTORED FROM VM LAB DISK":pref.state==SETTINGS_SAVED?"SETTINGS SAVED TO VM LAB DISK":pref.state==SETTINGS_EMPTY?"VM LAB DISK READY / CHOOSE A THEME":pref.state==SETTINGS_INVALID?"SETTINGS INVALID / SESSION ONLY":"SESSION ONLY / NO WRITABLE SETTINGS DISK",1,muted);
    text(m+16,y+343,"AUTO BY TIME AND PER-ACCOUNT SAVE: PLANNED.",1,muted);
}
static void theme_select(unsigned t){if(t<5){theme=t;char line[72];copy(line,"THEME: ",72);append(line,theme_names[t],72);logline(line);
        logline(settings_save(t)?"SETTINGS SAVE: PASS":"SETTINGS SAVE: SESSION ONLY");view=9;}}
static int starts(const char*a,const char*b){while(*b)if(*a++!=*b++)return 0;return 1;}
/* Read an explicitly selected external volume; imports only create a new
 * volatile RAM file, never overwrite a local file or any source device. */
static int path_command(const char*c){
    unsigned op=0,off=0;
    if(starts(c,"fatdir ")){op=1;off=7;}
    else if(starts(c,"fatopen ")){op=2;off=8;}
    else if(starts(c,"fatimport ")){op=3;off=10;}
    else return 0;
    const char*p=c+off;
    unsigned d=0;char dest[RAM_PATH_CAP]={0};int valid=0;
    path_count=0;path_more=0;path_preview[0]=0;path_label[0]=0;
    if(p[0]>='1'&&p[0]<='4'&&p[1]==' '){
        d=(unsigned)(p[0]-'1');p+=2;valid=d<disk_count()&&disk_info(d).transport!=DISK_RAM&&volumes[d].mounted;
        if(op==3){
            unsigned n=0;
            while(*p&&*p!=' '&&n+1<sizeof(dest))dest[n++]=*p++;
            if(!n||*p!=' ')valid=0;
            else p++;
        }
    }
    int ok=0;usize bytes=0;
    if(valid){
        selected_disk=d;
        copy(path_label,"DEVICE ",72);char n[24];number(n,d+1);append(path_label,n,72);append(path_label," : ",72);append(path_label,p,72);
        if(op==1)ok=fat_path_list(&volumes[d],p,path_rows,&path_count,&path_more);
        else ok=fat_path_read(&volumes[d],p,path_buffer,sizeof(path_buffer),&bytes);
        if(ok&&op==3)ok=ram_file_write(dest,path_buffer,bytes,0);
    }
    if(op==1){
        copy(path_notice,ok?"PATH LIST: PASS":"PATH LIST: DENIED OR FAILED",72);logline(path_notice);
        if(ok)for(unsigned i=0;i<path_count;i++){serial("ENTRY: ");serial(path_rows[i].display);serial(" / ");serial(path_rows[i].file.name);serial("\n");}
        path_mode=1;view=6;
    }else if(op==2){
        copy(path_notice,ok?"PATH READ: PASS / BYTES: ":"PATH READ: DENIED OR FAILED",72);
        if(ok){char n[24];number(n,bytes);append(path_notice,n,72);
            unsigned i=0;for(;i<bytes&&i<70;i++){u8 ch=path_buffer[i];path_preview[i]=ch>=32&&ch<=126?(char)ch:'.';}path_preview[i]=0;}
        logline(path_notice);if(ok)logline(path_preview);path_mode=2;view=6;
    }else{
        copy(file_result,ok?"PATH IMPORT: PASS / RAM ONLY":"PATH IMPORT: DENIED OR FAILED",72);file_preview[0]=0;
        logline(file_result);view=8;
    }
    return 1;
}
static int file_command(const char*c){
    unsigned op=0,off=0;
    if(starts(c,"ramnew ")){op=1;off=7;}
    else if(starts(c,"ramedit ")){op=2;off=8;}
    else if(starts(c,"ramread ")){op=3;off=8;}
    else if(starts(c,"ramdel ")){op=4;off=7;}
    else if(starts(c,"rammkdir ")){op=5;off=9;}
    else if(starts(c,"ramrmdir ")){op=6;off=9;}
    else if(starts(c,"ramdir ")){op=7;off=7;}
    else if(eq(c,"ramsave")||eq(c,"ramrestore")){
        int save=eq(c,"ramsave"),ok=save?archive_save():archive_restore();
        copy(file_result,ok?(save?"VM ARCHIVE SAVE: PASS":"VM ARCHIVE RESTORE: PASS"):"VM ARCHIVE: DENIED OR FAILED",72);
        if(!save&&ok){copy(file_dir,"/",RAM_PATH_CAP);}file_preview[0]=0;logline(file_result);view=8;return 1;
    }else if(eq(c,"ramlist")){copy(file_dir,"/",RAM_PATH_CAP);copy(file_result,"RAM DIRECTORY LISTED",72);file_preview[0]=0;view=8;logline(file_result);return 1;}
    else return 0;
    char name[RAM_PATH_CAP];unsigned j=0;const char*t=c+off;
    while(*t&&*t!=' '&&j+1<RAM_PATH_CAP)name[j++]=*t++;
    name[j]=0;file_preview[0]=0;
    if(*t==' ')t++;
    unsigned n=0;while(t[n])n++;
    int ok=0;
    if(j&&j+1<RAM_PATH_CAP){
        if(op<=2)ok=ram_file_write(name,(const u8*)t,n,op==2);
        else if(op==3&&!n){
            usize bytes=0;ok=ram_file_read(name,file_buffer,sizeof(file_buffer),&bytes);
            if(ok){for(unsigned i=0;i<bytes&&i<70;i++){u8 ch=file_buffer[i];file_preview[i]=ch>=32&&ch<=126?(char)ch:'.';file_preview[i+1]=0;}}
        }else if(op==4&&!n)ok=ram_file_delete(name);
        else if(op==5&&!n)ok=ram_dir_make(name);
        else if(op==6&&!n)ok=ram_dir_remove(name);
        else if(op==7&&!n){
            FatFile list[FAT_LIST_LIMIT];unsigned count;char full[RAM_PATH_CAP];
            ok=ram_path_canon(name,full)&&ram_dir_list(full,list,&count);
            if(ok){copy(file_dir,full,RAM_PATH_CAP);
                for(unsigned i=0;i<count;i++){serial(list[i].directory?"DIR: ":"FILE: ");serial(list[i].name);serial("\n");}}
        }
    }
    copy(file_result,ok?(op==1?"RAM CREATE: PASS":op==2?"RAM EDIT: PASS":op==3?"RAM READ: PASS":op==4?"RAM DELETE: PASS":op==5?"RAM MKDIR: PASS":op==6?"RAM RMDIR: PASS":"RAM DIR: PASS"):"RAM FILE: DENIED OR FAILED",72);
    logline(file_result);if(op==3&&ok)logline(file_preview);view=8;return 1;
}


static void service_report(void){
    ServiceStatus q=service_status(scheduler_stats().ticks);PhysStats p=phys_stats();char line[72],n[24];
    copy(line,"SERVICE STATE: ",72);append(line,q.state==SVC_STOPPED?"STOPPED":q.state==SVC_READY?"READY":q.state==SVC_HELD?"HELD":"ERROR",72);logline(line);
    copy(line,"SERVICE STARTS: ",72);number(n,q.starts);append(line,n,72);append(line," / STOPS: ",72);number(n,q.stops);append(line,n,72);logline(line);
    copy(line,"SERVICE FILES: ",72);number(n,q.files);append(line,n,72);append(line," / BYTES: ",72);number(n,q.bytes);append(line,n,72);logline(line);
    copy(line,"SERVICE CLIENTS: ",72);number(n,q.clients);append(line,n,72);append(line," / REQUESTS: ",72);number(n,q.requests);append(line,n,72);logline(line);
    copy(line,"SERVICE LIVE ALLOCATIONS: ",72);number(n,p.live_allocations);append(line,n,72);logline(line);
}
static void service_command(char c){
    u64 t=scheduler_stats().ticks;int ok=0;
    if(!user_bg_enabled()){
        if(c=='i')ok=service_index(t);
        else if(c=='h')ok=service_hold(t);
        else if(c=='r')ok=service_release(t);
        else if(c=='s')ok=service_stop();
    }
    const char*msg=!ok?"SERVICE: DENIED OR FAILED":c=='i'?"SERVICE INDEX: PASS":c=='h'?"SERVICE HOLD: PASS":c=='r'?"SERVICE RELEASE: PASS":"SERVICE STOP: PASS";
    copy(manager_result,msg,72);logline(msg);service_report();view=10;
}
static void draw_manager(void){
    int w=hw.width,h=hw.height,m=w<800?16:32,y=w<800?78:94,cw=(w-2*m-48)/3;
    ScheduleStats q=scheduler_stats();last_manager_draw=q.ticks;
    PhysStats p=phys_stats();UserStats u=user_stats();ServiceStatus v=service_status(q.ticks);
    u64 reads=0,errors=0;for(unsigned i=0;i<disk_count();i++){DiskInfo d=disk_info(i);reads+=d.reads;errors+=d.errors;}
    char line[72],n[24],val[24];
    box(m,y-4,w-2*m,h-y-54,panel);
    dot_text(m+16,y+14,"TASK MANAGER",5,teal);
    text(m+16,y+55,"LIVE KERNEL COUNTERS / PID CONTROL / ON-DEMAND SERVICES",1,muted);
    number(val,(p.total_pages-p.free_pages)/256);card(m+16,y+77,cw,84,"MANAGED RAM USED / MIB",val,"PHYSICAL ALLOCATOR");
    number(val,u.live);card(m+24+cw,y+77,cw,84,"LIVE DYNAMIC JOBS",val,"CPL3 DIAGNOSTICS");
    number(val,reads);card(m+32+2*cw,y+77,cw,84,"BLOCK SECTOR READS",val,"REGISTERED DEVICES");
    int yy=y+177;
    copy(line,"TIMER TICKS: ",72);number(n,q.ticks);append(line,n,72);append(line,"   HLT WAKEUPS: ",72);number(n,idle_wakes);append(line,n,72);text(m+16,yy,line,1,ink);
    copy(line,"CONTEXT SWITCHES: ",72);number(n,q.switches);append(line,n,72);append(line,q.enabled?"   DEMO WORKERS ON":"   DEMO WORKERS OFF",72);text(m+16,yy+22,line,1,muted);
    copy(line,"FREE PAGES: ",72);number(n,p.free_pages);append(line,n,72);append(line,"   ALLOCATIONS: ",72);number(n,p.live_allocations);append(line,n,72);text(m+16,yy+44,line,1,muted);
    copy(line,"BLOCK ERRORS: ",72);number(n,errors);append(line,n,72);append(line,"   NETWORK / GPU LOAD: NOT AVAILABLE",72);text(m+16,yy+66,line,1,muted);
    box(m+16,yy+87,w-2*m-32,76,0x102337);
    text(m+28,yy+97,"DYNAMIC PROCESS IDS / F5 PROCESS LAB / F2 KILLPID N",1,teal);
    copy(line,"PID: ",72);unsigned any=0;for(unsigned i=0;i<6;i++)if(u.pid[i]){number(n,u.pid[i]);append(line,n,72);append(line,"  ",72);any=1;}
    if(!any)append(line,"NONE",72);
    text(m+28,yy+124,line,1,ink);
    box(m+16,yy+176,w-2*m-32,128,0x102337);
    const char*state=v.state==SVC_STOPPED?"STOPPED":v.state==SVC_READY?"READY":v.state==SVC_HELD?"HELD / ACTIVE CLIENT":"ERROR";
    copy(line,"FILE INDEX SERVICE: ",72);append(line,state,72);text(m+28,yy+188,line,2,v.state==SVC_ERROR?0xffaaaa:teal);
    copy(line,"CACHE PAGES: ",72);append(line,v.state==SVC_READY||v.state==SVC_HELD?"1":"0",72);append(line,"   STARTS: ",72);number(n,v.starts);append(line,n,72);append(line,"   STOPS: ",72);number(n,v.stops);append(line,n,72);text(m+28,yy+219,line,1,ink);
    copy(line,"FILES: ",72);number(n,v.files);append(line,n,72);append(line,"   BYTES: ",72);number(n,v.bytes);append(line,n,72);append(line,"   IDLE SEC: ",72);number(n,(v.remaining+99)/100);append(line,n,72);text(m+28,yy+242,line,1,muted);
    text(m+28,yy+267,"I INDEX   H HOLD   R RELEASE   S STOP / F2 SVCTIME SECONDS",1,ink);
    text(m+16,yy+320,manager_result[0]?manager_result:"NO SERVICE REQUEST / NO AUTOSTART",1,teal);
    text(m+16,yy+344,"TICKS ARE NOT CPU UTILIZATION. NO ARBITRARY PROCESS TERMINATION.",1,muted);
}


static const u8* code_glyph(char c){
    for(unsigned i=0;i<sizeof(editor_extra)/sizeof(editor_extra[0]);i++)if(editor_extra[i].letter==c)return editor_extra[i].rows;
    return glyph(c);
}
static void code_cell(int x,int y,char c,u32 rgb){
    const u8*r=code_glyph(c);
    for(unsigned j=0;j<7;j++)for(unsigned i=0;i<5;i++)if(r[j]&(16>>i))box(x+2*i,y+2*j,2,2,rgb);
}
static int ident(u8 c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_';}
static int keyword(const u8*d,unsigned n){
    static const char *words[]={"int","void","char","return","if","else","for","while","const","struct","unsigned","long","short","def","class","import","print","let","var","function","true","false"};
    for(unsigned i=0;i<sizeof(words)/sizeof(words[0]);i++){
        const char*w=words[i];unsigned j=0;while(j<n&&w[j]&&(u8)w[j]==d[j])j++;
        if(j==n&&!w[j])return 1;
    }
    return 0;
}
static void draw_editor(void){
    int w=hw.width,h=hw.height,m=w<800?16:32,y=w<800?78:94;
    EditorStatus q=editor_status();char line[72],n[24];
    box(m,y-4,w-2*m,h-y-54,panel);
    dot_text(m+16,y+14,"SPARROW EDITOR",5,teal);
    text(m+16,y+52,"NATIVE TEXT AND SOURCE CODE / ASCII LF / RAM FAT32",1,muted);
    if(!q.open){
        text(m+16,y+98,"F2: FORMATRAM / CONFIRMRAM, THEN EDITNEW NAME.C",1,ink);
        text(m+16,y+122,"F2: EDIT NAME.C OPENS EXISTING TEXT FILE",1,ink);
        text(m+16,y+146,"F12 RETURNS TO EDITOR / CTRL+S SAVES / CTRL+Q CLOSES",1,teal);return;
    }
    copy(line,q.name,72);append(line,q.dirty?"  * UNSAVED":"  SAVED IN RAM",72);
    text(m+16,y+77,line,2,q.dirty?0xffd18a:teal);
    int top=y+112,bottom=h-126,left=m+78,cols=(w-left-m-18)/12,rows=(bottom-top)/20;
    if(cols<10||rows<3)return;
    if(q.line<editor_top)editor_top=q.line;
    if(q.line>=editor_top+(unsigned)rows)editor_top=q.line-(unsigned)rows+1;
    if(q.column<editor_left)editor_left=q.column;
    if(q.column>=editor_left+(unsigned)cols)editor_left=q.column-(unsigned)cols+1;
    box(m+16,top-5,w-2*m-32,bottom-top+10,0x102337);
    unsigned offset=0,row=0;
    while(offset<q.length&&row<editor_top){if(q.data[offset++]=='\n')row++;}
    for(unsigned screen=0;screen<(unsigned)rows&&row<=q.line+q.length&&offset<=q.length;screen++,row++){
        unsigned a=offset,b=a;while(b<q.length&&q.data[b]!='\n')b++;
        int yy=top+(int)screen*20;
        if(row==q.line)box(m+18,yy-2,w-2*m-36,19,0x254557);
        number(n,row+1);text(m+26,yy+3,n,1,muted);
        if(row==q.line&&q.column>=editor_left&&q.column<editor_left+(unsigned)cols)box(left+(int)(q.column-editor_left)*12,yy-1,2,17,teal);
        unsigned i=a;
        while(i<b){
            unsigned j=i+1;u32 rgb=ink;
            if((q.data[i]=='/'&&i+1<b&&q.data[i+1]=='/')||q.data[i]=='#'){j=b;rgb=muted;}
            else if(q.data[i]=='"'||q.data[i]=='\''){u8 quote=q.data[i];while(j<b){if(q.data[j]=='\\'&&j+1<b){j+=2;continue;}if(q.data[j++]==quote)break;}rgb=0xffd18a;}
            else if(ident(q.data[i])){while(j<b&&ident(q.data[j]))j++;if(keyword(q.data+i,j-i))rgb=teal;else if(q.data[i]>='0'&&q.data[i]<='9')rgb=0x8ff8e1;}
            for(unsigned k=i;k<j;k++){unsigned col=k-a;if(col>=editor_left&&col<editor_left+(unsigned)cols)code_cell(left+(int)(col-editor_left)*12,yy,(char)q.data[k],rgb);}
            i=j;
        }
        if(b==q.length)break;
        offset=b+1;
    }
    copy(line,"LINE ",72);number(n,q.line+1);append(line,n,72);append(line,"  COL ",72);number(n,q.column+1);append(line,n,72);
    append(line,"  BYTES ",72);number(n,q.length);append(line,n,72);append(line," / 32768",72);text(m+16,h-112,line,1,ink);
    text(m+16,h-92,editor_notice[0]?editor_notice:"CTRL+S SAVE | CTRL+Q CLOSE (CLEAN) | F2 TERMINAL",1,teal);
    text(m+16,h-72,"F2: BUILD SOURCE.C OUTPUT.SPX / RUNSPX SOURCE.C OUTPUT.SPX",1,muted);
}
static void editor_message(const char*s){copy(editor_notice,s,72);logline(s);}
static void editor_action(char c){
    if(c=='s')editor_message(editor_save()?"EDITOR SAVE: PASS":"EDITOR SAVE: DENIED / CONFLICT OR FORMAT");
    else if(c=='q'){if(editor_close(0)){editor_message("EDITOR CLOSED");view=8;}else editor_message("EDITOR CLOSE: DENIED / UNSAVED");}
}


static int ends_with(const char*s,const char*suf){
    unsigned n=0,m=0;while(s[n])n++;while(suf[m])m++;
    return n>=m&&eq(s+n-m,suf);
}
static int two_names(const char*s,char a[RAM_PATH_CAP],char b[RAM_PATH_CAP]){
    unsigned i=0;while(*s&&*s!=' '){if(i+1==RAM_PATH_CAP)return 0;a[i++]=*s++;}
    a[i]=0;if(!i||*s!=' ')return 0;
    while(*s==' ')s++;
    i=0;while(*s&&*s!=' '){if(i+1==RAM_PATH_CAP)return 0;b[i++]=*s++;}
    b[i]=0;return i&&!*s;
}
static void compiler_notice(const char*s){editor_message(s);if(editor_status().open)view=11;}
static void compiler_command(const char*c){
    char src[RAM_PATH_CAP],dst[RAM_PATH_CAP],line[72],n[24];usize len=0,stored=0;
    int run=starts(c,"runspx "),replace=starts(c,"rebuild ");
    const char*args=c+(run?7:replace?8:6);
    if(!two_names(args,src,dst)||!ends_with(src,".c")||!ends_with(dst,".spx")||
       editor_status().dirty||ram_status().state==RAM_PLANNED||!ram_file_read(src,compiler_source,sizeof(compiler_source),&len)){
        compiler_notice("COMPILER: DENIED / SAVED .C AND .SPX NAMES REQUIRED");return;
    }
    CompileResult r;
    if(!compiler_build(compiler_source,len,compiler_output,sizeof(compiler_output),&r)){
        copy(line,"COMPILE: ERROR AT BYTE ",72);number(n,r.error);append(line,n,72);compiler_notice(line);return;
    }
    if(run){
        if(!ram_file_read(dst,compiler_saved,sizeof(compiler_saved),&stored)||stored!=r.length){
            compiler_notice("RUNSPX: DENIED / BUILD MATCHING SOURCE FIRST");return;
        }
        for(unsigned i=0;i<stored;i++)if(compiler_saved[i]!=compiler_output[i]){
            compiler_notice("RUNSPX: DENIED / BUILD MATCHING SOURCE FIRST");return;
        }
        if(!user_app_compiled(compiler_saved,stored,dst,r.expected)){compiler_notice("SPX RUN: FAILED OR BUSY");return;}
        AppStats a=user_app_stats();
        copy(line,"SPX RUN: PASS / RESULT: ",72);number(n,a.last_status);append(line,n,72);compiler_notice(line);
        return;
    }
    if(replace){
        AppImage old;
        if(!ram_file_read(dst,compiler_saved,sizeof(compiler_saved),&stored)||!app_parse(compiler_saved,stored,&old)){
            compiler_notice("REBUILD: DENIED / EXISTING VALID SPX REQUIRED");return;
        }
    }
    if(!ram_file_write(dst,compiler_output,r.length,replace)){
        compiler_notice("BUILD: DENIED / EXISTS OR VOLUME FULL");return;
    }
    copy(line,"BUILD: PASS / SPX BYTES: ",72);number(n,r.length);append(line,n,72);compiler_notice(line);
}

static void draw(void){
    if(!hw.frame)return;
    int w=hw.width,h=hw.height,small=w<800;
    int m=small?16:32, y=small?78:94;
    box(0,0,w,h,deep);
    /* Handmade desktop wallpaper: layered geometric light, not an external image. */
    for(int i=0;i<h;i+=4){
        unsigned t=(unsigned)(i*42/(h?h:1)),c;
        if(theme==1)c=((225+t/3)<<16)|((235+t/4)<<8)|(245+t/5);
        else if(theme==2)c=((8+t/4)<<16)|((28+t/2)<<8)|(42+t);
        else if(theme==3)c=((40+t)<<16)|((19+t/3)<<8)|(35+t/2);
        else if(theme==4)c=((23+t/2)<<16)|((25+t/2)<<8)|(31+t/2);
        else c=((12+t/3)<<16)|((20+t/2)<<8)|(38+t);
        box(0,i,w,4,c);
    }
    box(0,0,w,48,0x0c182b);box(0,47,w,1,border);
    sparrow_logo(m,7);
    text(m+36,17,"SPARROW OS",2,ink);
    text(w-182,20,"KERNEL 0.22  /  UEFI",1,muted);
    int taskh=42;box(0,h-taskh,w,taskh,0x0a1424);box(0,h-taskh,w,1,border);
    const char* tabs[]={"F1 DESKTOP","F2 TERMINAL","F3 SYSTEM","F4 TASKS","F5 USERS","F6 APPS","F7 STORAGE","F8 FORMAT","F9 FILES","F10 LOOK","F11 TASKS+","F12 EDITOR"};
    for(unsigned i=0;i<12;i++){int tw=(w-2*m)/12;if(tw>146)tw=146;int tx=m+(int)i*tw;box(tx,h-33,tw-8,24,i==view?0x29495b:panel);text(tx+8,h-25,tabs[i],1,i==view?teal:muted);}

    if(view==0){
        dot_text(m+2,y+2,"INDEPENDENT CORE",small?3:4,ink);
        text(m,y+33,"ORIGINAL KERNEL / NO HOST OS",1,teal);
        text(m,y+55,"UEFI SERVICES EXITED. FRAMEBUFFER IS OWNED BY THE KERNEL.",1,muted);
        int gap=14,gapw=w-2*m;int cw=(gapw-2*gap)/3;
        char mem[24],gfx[32],tmp[24];number(mem,hw.ram_bytes/(1024*1024));append(mem," MB",sizeof(mem));
        number(gfx,hw.width);append(gfx," X ",sizeof(gfx));number(tmp,hw.height);append(gfx,tmp,sizeof(gfx));
        card(m,y+86,cw,84,"CPU",vendor,"X86-64");
        card(m+cw+gap,y+86,cw,84,"RAM DETECTED",mem,"UEFI MEMORY MAP");
        card(m+2*(cw+gap),y+86,cw,84,"DISPLAY",gfx,"DIRECT FRAMEBUFFER");
        int wy=y+186, wh=h-wy-taskh-16;
        if(wh>80){box(m,wy,w-2*m,wh,border);box(m+1,wy+1,w-2*m-2,wh-2,panel);
          text(m+16,wy+15,"BOOT CHECK",2,ink);
          text(m+16,wy+44,"[ PASS ]  ORIGINAL BOOT ENTRY",1,teal);
          text(m+16,wy+62,"[ PASS ]  EXIT BOOT SERVICES",1,teal);
          if(wh>100)text(m+16,wy+80,memory_ok?"[ PASS ] PHYSICAL PAGE ALLOCATOR":"[ FAIL ] PHYSICAL PAGE ALLOCATOR",1,memory_ok?teal:0xffaaaa);
          if(wh>122)text(m+16,wy+98,break_ok?"[ PASS ] OWN IDT / BREAKPOINT RETURN":"[ FAIL ] OWN IDT SELF TEST",1,break_ok?teal:0xffaaaa);
          if(wh>140)text(m+16,wy+116,gdt_ok&&ist_ok?"[ PASS ] OWN GDT / TSS / EXCEPTION STACK":"[ FAIL ] GDT / TSS / IST",1,gdt_ok&&ist_ok?teal:0xffaaaa);
          if(wh>160)text(m+16,wy+134,vm_ok?"[ PASS ] OWN PAGING / RO / NX / UNMAPPED":"[ FAIL ] PAGE PROTECTION",1,vm_ok?teal:0xffaaaa);
          if(wh>180)text(m+16,wy+152,sched_ok?"[ PASS ] TIMER IRQ / ROUND ROBIN TASKS":"[ FAIL ] TIMER / TASK SCHEDULER",1,sched_ok?teal:0xffaaaa);
          if(wh>200)text(m+16,wy+170,user_ok?"[ PASS ] USER MODE / ADDRESS SPACE ISOLATION":"[ FAIL ] USER MODE",1,user_ok?teal:0xffaaaa);
          if(wh>230)text(m+16,wy+200,"F2 TERMINAL / F4 TASK MONITOR / F5 USER LAB",1,muted);
        }
    }else if(view==1){
        int top=y-8, bh=h-top-taskh-14;box(m,top,w-2*m,bh,border);box(m+1,top+1,w-2*m-2,bh-2,0x0b1323);
        box(m+1,top+1,w-2*m-2,30,panel);text(m+14,top+10,"SPARROW TERMINAL",1,ink);
        int spacing=small?22:26, scale=w<800?1:2, start=top+44;
        unsigned limit=(bh-78)/spacing;if(limit>LINES)limit=LINES;
        unsigned from=line_count>limit?line_count-limit:0;
        for(unsigned i=from;i<line_count;i++)text(m+14,start+(i-from)*spacing,lines[i],scale,muted);
        text(m+14,top+bh-27,">",2,teal);text(m+32,top+bh-27,cmd,2,ink);
        box(m+32+(int)cmdlen*12,top+bh-27,2,15,teal);
    }else if(view==2){
        box(m,y-4,w-2*m,h-y-taskh-12,panel);text(m+16,y+15,"SYSTEM INFORMATION",2,ink);
        char a[72];copy(a,"PROCESSOR: ",72);append(a,vendor,72);text(m+16,y+55,a,1,teal);
        text(m+16,y+76,cpu_brand,1,muted);
        copy(a,"MEMORY MAP ENTRIES: ",72);char n[24];number(n,hw.map_entries);append(a,n,72);text(m+16,y+100,a,1,ink);
        copy(a,"CONVENTIONAL RAM: ",72);number(n,hw.conventional_bytes/(1024*1024));append(a,n,72);append(a," MB",72);text(m+16,y+125,a,1,ink);
        PhysStats p=phys_stats();
        copy(a,"MANAGED 4K PAGES: ",72);number(n,p.total_pages);append(a,n,72);text(m+16,y+156,a,1,ink);
        copy(a,"FREE 4K PAGES: ",72);number(n,p.free_pages);append(a,n,72);text(m+16,y+181,a,1,teal);
        copy(a,"LIVE ALLOCATIONS: ",72);number(n,p.live_allocations);append(a,n,72);text(m+16,y+206,a,1,ink);
        copy(a,"BREAKPOINT RETURNS: ",72);number(n,exceptions_break_count());append(a,n,72);text(m+16,y+231,a,1,teal);
        VmStats v=vm_stats();
        copy(a,"OWN PAGE TABLES: ",72);number(n,v.tables);append(a,n,72);text(m+16,y+256,a,1,ink);
        copy(a,"MAPPED 4K PAGES: ",72);number(n,v.mapped_pages);append(a,n,72);text(m+16,y+281,a,1,teal);
        copy(a,"RO / NX / UNMAPPED FAULTS: ",72);number(n,v.ro_faults);append(a,n,72);append(a," / ",72);number(n,v.nx_faults);append(a,n,72);append(a," / ",72);number(n,v.absent_faults);append(a,n,72);text(m+16,y+306,a,1,teal);
        copy(a,"EXCEPTION STACK RETURNS: ",72);number(n,exceptions_ist_count());append(a,n,72);text(m+16,y+331,a,1,ink);
        copy(a,"STACK GUARD FAULTS: ",72);number(n,v.guard_faults);append(a,n,72);text(m+16,y+356,a,1,teal);
        text(m+16,y+382,"OWN GDT / IDT / TSS / CR3. ALL MAPPINGS SUPERVISOR.",1,teal);
        text(m+16,y+408,"PIT IRQ0 ACTIVE. OTHER LEGACY IRQS MASKED.",1,muted);
    }else if(view==3)draw_tasks();else if(view==4)draw_users();else if(view==5)draw_apps();else if(view==6)draw_disks();else if(view==7)draw_format();else if(view==8)draw_files();else if(view==9)draw_appearance();else if(view==10)draw_manager();else draw_editor();
}
static int parse_u(const char **s,u64 *n){*n=0;unsigned c=0;while(**s>='0'&&**s<='9'){if(c++>=8)return 0;*n=*n*10+(unsigned)(*(*s)++-'0');}return c!=0;}
static void calc(const char*s){u64 a,b;char op,out[72],n[24];if(!parse_u(&s,&a)||!*s){logline("USE CALC 12+30");return;}op=*s++;if(!parse_u(&s,&b)||*s){logline("USE CALC 12+30");return;}
    copy(out,"RESULT: ",72);
    if(op=='+')number(n,a+b);else if(op=='-'){if(a<b){append(out,"-",72);number(n,b-a);}else number(n,a-b);}
    else if(op=='*')number(n,a*b);else if(op=='/'&&b)number(n,a/b);else{logline("BAD OPERATOR OR DIVIDE BY ZERO");return;}
    append(out,n,72);logline(out);
}
static void idle_info(void){
    ScheduleStats q=scheduler_stats();char line[72],n[24];
    logline(q.enabled?"DEMO WORKERS: ON":"DEMO WORKERS: OFF");
    copy(line,"IDLE HLT WAKEUPS: ",72);number(n,idle_wakes);append(line,n,72);logline(line);
    copy(line,"IDLE WORK A: ",72);number(n,q.work[0]);append(line,n,72);logline(line);
    copy(line,"IDLE WORK B: ",72);number(n,q.work[1]);append(line,n,72);logline(line);
    copy(line,"IDLE SWITCHES: ",72);number(n,q.switches);append(line,n,72);logline(line);
}
static void execute(void){
    char echo[LINE_CAP];copy(echo,"> ",LINE_CAP);append(echo,cmd,LINE_CAP);logline(echo);
    if(eq(cmd,"formatram")||eq(cmd,"confirmram")||eq(cmd,"cancelram")||eq(cmd,"ramfile")||eq(cmd,"ramcheck"))format_command(cmd);
    else if(ram_status().state==RAM_PLANNED){ram_cancel();logline("RAM FORMAT: CANCELLED / REENTER COMMAND");}
    else if(path_command(cmd)){}
    else if(file_command(cmd)){}
    else if(eq(cmd,"theme dark"))theme_select(0);
    else if(eq(cmd,"theme light"))theme_select(1);
    else if(eq(cmd,"theme ocean"))theme_select(2);
    else if(eq(cmd,"theme sunset"))theme_select(3);
    else if(eq(cmd,"theme graphite"))theme_select(4);
    else if(eq(cmd,"help")){logline("HELP INFO CLEAR DESKTOP SYSTEM CALC 12+30");logline("MEM MEMTEST BREAK VM VMTEST ISTTEST");logline("TASKS SCHEDTEST TASKPAUSE TASKRESUME");logline("USERS USERTEST PROCNEW PROCRUN PROCSTOP PROCTEST PROCS PREEMPT");logline("BGSTART BGSTOP BGSTAT BGFAULT");logline("APPHELLO APPCALC APPTEST APPINFO");logline("DISKS DISKTEST DISKRUN NVMERUN USBRUN FRAGCHECK");logline("FORMATRAM CONFIRMRAM CANCELRAM RAMFILE RAMCHECK / F8");logline("RAMNEW RAMEDIT RAMREAD RAMDEL RAMLIST RAMSAVE RAMRESTORE");logline("RAMMKDIR RAMDIR RAMRMDIR /ABSOLUTE/PATH");logline("FATDIR FATOPEN FATIMPORT / DEVICE 1-4 / ABSOLUTE PATH");}
    else if(starts(cmd,"editnew ")||starts(cmd,"edit ")){int create=starts(cmd,"editnew ");int ok=editor_open(cmd+(create?8:5),create);
        if(ok){editor_top=editor_left=0;editor_message(create?"EDITOR NEW: PASS":"EDITOR OPEN: PASS");view=11;}
        else editor_message("EDITOR OPEN: DENIED / UNSAVED OR INVALID FILE");
    }
    else if(eq(cmd,"editsave"))editor_action('s');
    else if(starts(cmd,"build ")||starts(cmd,"rebuild ")||starts(cmd,"runspx "))compiler_command(cmd);
    else if(eq(cmd,"editdiscard")){editor_message(editor_close(1)?"EDITOR DISCARDED":"EDITOR NOT OPEN");}
    else if(eq(cmd,"idleinfo"))idle_info();
    else if(eq(cmd,"svcindex"))service_command('i');
    else if(eq(cmd,"svchold"))service_command('h');
    else if(eq(cmd,"svcrelease"))service_command('r');
    else if(eq(cmd,"svcstop"))service_command('s');
    else if(eq(cmd,"svcstat")){service_report();view=10;}
    else if(starts(cmd,"svctime ")){const char*s=cmd+8;u64 n=0;int ok=parse_u(&s,&n)&&!*s&&n<=600&&service_set_timeout((unsigned)n);logline(ok?"SERVICE TIMEOUT: PASS":"SERVICE TIMEOUT: DENIED");view=10;}
    else if(starts(cmd,"killpid ")){const char*s=cmd+8;u64 n=0;int ok=parse_u(&s,&n)&&!*s&&user_stop_pid(n);copy(manager_result,ok?"PID TERMINATED: PASS":"PID TERMINATION: DENIED",72);logline(manager_result);view=10;}
    else if(eq(cmd,"info")){char a[72],v[24];copy(a,"CPU: ",72);append(a,vendor,72);logline(a);copy(a,"RAM MB: ",72);number(v,hw.ram_bytes/(1024*1024));append(a,v,72);logline(a);logline("KERNEL BOOTED WITHOUT HOST OS");}
    else if(eq(cmd,"mem"))memory_info();
    else if(eq(cmd,"memtest"))logline(memory_test()?"PAGE ALLOCATOR SELF TEST: PASS":"PAGE ALLOCATOR SELF TEST: FAIL");
    else if(eq(cmd,"break")){u64 prev=exceptions_break_count();exceptions_break_test();logline(exceptions_break_count()==prev+1?"BREAKPOINT RETURN: PASS":"BREAKPOINT RETURN: FAIL");}
    else if(eq(cmd,"vm"))vm_info();
    else if(eq(cmd,"vmtest"))logline(vm_selftest()?"VIRTUAL MEMORY SELF TEST: PASS":"VIRTUAL MEMORY SELF TEST: FAIL");
    else if(eq(cmd,"isttest"))logline(exceptions_ist_test()?"EXCEPTION STACK TEST: PASS":"EXCEPTION STACK TEST: FAIL");
    else if(eq(cmd,"tasks"))task_info();
    else if(eq(cmd,"schedtest"))logline(scheduler_selftest()?"SCHEDULER SELF TEST: PASS":"SCHEDULER SELF TEST: FAIL");
    else if(eq(cmd,"taskpause")){scheduler_workers(0);logline("WORKERS PAUSED");}
    else if(eq(cmd,"taskresume")){scheduler_workers(1);logline("WORKERS RESUMED");}
    else if(eq(cmd,"users"))user_info();
    else if(eq(cmd,"procs"))process_info();
    else if(eq(cmd,"bgstart")){if(user_bg_enabled())logline("BACKGROUND ALREADY ON");else bg_command(0);}
    else if(eq(cmd,"bgstop"))bg_command(1);
    else if(eq(cmd,"bgfault"))bg_command(2);
    else if(eq(cmd,"bgstat"))bg_info();
    else if(eq(cmd,"apphello"))app_command('h');
    else if(eq(cmd,"appcalc"))app_command('c');
    else if(eq(cmd,"apptest"))app_command('t');
    else if(eq(cmd,"appinfo"))app_info();
    else if(eq(cmd,"disks"))disk_report();
    else if(eq(cmd,"disktest"))disk_command('r');
    else if(eq(cmd,"diskrun")){selected_disk=1;disk_command('a');}
    else if(eq(cmd,"nvmerun")){selected_disk=2;disk_command('a');}
    else if(eq(cmd,"usbrun")){selected_disk=3;disk_command('a');}
    else if(eq(cmd,"fragcheck"))disk_command('f');
    else if(eq(cmd,"preempt"))process_command('u');
    else if(eq(cmd,"procnew"))process_command('n');
    else if(eq(cmd,"procrun"))process_command('r');
    else if(eq(cmd,"procstop"))process_command('s');
    else if(eq(cmd,"proctest"))process_command('t');
    else if(eq(cmd,"usertest")){user_ok=user_selftest();logline(user_ok?"USER ISOLATION TEST: PASS":"USER ISOLATION TEST: FAIL");}
    else if(eq(cmd,"gpfaulttest"))exceptions_gp_test();
    else if(eq(cmd,"faulttest"))exceptions_fatal_test();
    else if(eq(cmd,"clear"))line_count=0;
    else if(eq(cmd,"desktop"))view=0;
    else if(eq(cmd,"system"))view=2;
    else if(cmd[0]=='c'&&cmd[1]=='a'&&cmd[2]=='l'&&cmd[3]=='c'&&cmd[4]==' ')calc(cmd+5);
    else if(cmd[0])logline("UNKNOWN COMMAND. TYPE HELP.");
    cmdlen=0;cmd[0]=0;
}
static void keychar(char c){
    if(view==11){
        if(c==19)editor_action('s');
        else if(c==17)editor_action('q');
        else if(c==8||c==127)editor_key(EDIT_BACKSPACE);
        else if(c=='\t')editor_tab();
        else if(c=='\r'||c=='\n')editor_insert('\n');
        else if(c>=32&&c<=126)editor_insert((u8)c);
        draw();return;
    }
    if(c=='\r'||c=='\n'){if(view!=1)view=1;execute();draw();return;}
    if(c==8||c==127){if(cmdlen)cmd[--cmdlen]=0;draw();return;}
    if(c>=32&&c<=126){if(view!=1)view=1;if(cmdlen<56){if(c>='A'&&c<='Z'){unsigned spaces=0;for(unsigned i=0;i<cmdlen;i++)if(cmd[i]==' ')spaces++;if(spaces<2||(!starts(cmd,"ramnew ")&&!starts(cmd,"ramedit ")))c+=32;}cmd[cmdlen++]=c;cmd[cmdlen]=0;}draw();}
}
static const char keys[128]={
 [2]='1',[3]='2',[4]='3',[5]='4',[6]='5',[7]='6',[8]='7',[9]='8',[10]='9',[11]='0',[12]='-',[13]='=',[14]=8,[15]='\t',
 [16]='q',[17]='w',[18]='e',[19]='r',[20]='t',[21]='y',[22]='u',[23]='i',[24]='o',[25]='p',[26]='[',[27]=']',[28]='\n',
 [30]='a',[31]='s',[32]='d',[33]='f',[34]='g',[35]='h',[36]='j',[37]='k',[38]='l',[39]=';',[40]='\'', [41]='`',[43]='\\',[44]='z',[45]='x',[46]='c',
 [47]='v',[48]='b',[49]='n',[50]='m',[51]=',',[52]='.',[53]='/',[57]=' ',[55]='*',[74]='-',[78]='+'
};
static void scan(u8 k){
    if(k==0xe0){e0=1;return;}if(e0){e0=0;
        if(k==29||k==157){ctrl_down=k==29;return;}
        if(view==11&&!(k&0x80)){unsigned action=99;
            if(k==75)action=EDIT_LEFT;else if(k==77)action=EDIT_RIGHT;else if(k==72)action=EDIT_UP;else if(k==80)action=EDIT_DOWN;else if(k==71)action=EDIT_HOME;else if(k==79)action=EDIT_END;else if(k==83)action=EDIT_DELETE;
            if(action!=99){editor_key(action);draw();}
        }return;}
    if(k==29||k==157){ctrl_down=k==29;return;}
    if(k==42||k==54){shift_down=1;return;}if(k==170||k==182){shift_down=0;return;}if(k&0x80)return;
    if((k>=59&&k<=68)||k==87||k==88){if(k!=60&&k!=66&&ram_status().state==RAM_PLANNED){ram_cancel();logline("RAM FORMAT: CANCELLED");}view=k==88?11:k==87?10:k-59;draw();serial("VIEW ");if(view==11)serial("11");else if(view==10)serial("10");else uart('0'+view);serial("\n");return;}
    char c=keys[k];
    if(view==11){
        if(ctrl_down){if(c=='s'||c=='q')editor_action(c);draw();return;}
        if(shift_down){
            if(c>='a'&&c<='z')c-=32;
            else {static const u8 low[]={49,50,51,52,53,54,55,56,57,48,45,61,91,93,59,39,96,44,46,47,92},high[]={33,64,35,36,37,94,38,42,40,41,95,43,123,125,58,34,126,60,62,63,124};for(unsigned i=0;i<sizeof(low);i++)if((u8)c==low[i]){c=(char)high[i];break;}}
        }
        if(c)keychar(c);
        return;
    }
    if(view==10&&(c=='i'||c=='h'||c=='r'||c=='s')){service_command(c);draw_manager();return;}if(view==9&&c>='1'&&c<='5'){theme_select((unsigned)(c-'1'));draw();return;}if(view==6&&(c=='r'||c=='a'||c=='f'||(c>='1'&&c<='4'))){disk_command(c);draw_disks();return;}if(view==5&&(c=='h'||c=='c'||c=='t'||c=='s'||c=='f')){app_command(c);draw_apps();return;}if(view==3&&c=='p'){ScheduleStats q=scheduler_stats();scheduler_workers(!q.enabled);draw_tasks();serial(q.enabled?"WORKERS PAUSED\n":"WORKERS RESUMED\n");return;}if(view==4&&(c=='n'||c=='r'||c=='s'||c=='t'||c=='u'||c=='b'||c=='x')){process_command(c);draw_users();return;}if(shift_down&&c=='=')c='+';else if(shift_down&&c>='a'&&c<='z')c-=32;else if(shift_down&&c=='-')c='_';if(c)keychar(c);
}
void kernel_main(const BootInfo *info){
    hw=*info;serial_init();cpu_detect();
    serial("SPARROW: EXIT_BOOT_SERVICES OK\n");
    serial("SPARROW: ORIGINAL KERNEL 0.22\n");
    gdt_init();gdt_ok=gdt_verify();
    serial(gdt_ok?"SPARROW: OWN GDT TSS PASS\n":"SPARROW: OWN GDT TSS FAIL\n");
    exceptions_init();
    exceptions_break_test();break_ok=exceptions_break_count()==1;
    serial(break_ok?"SPARROW: IDT BREAKPOINT PASS\n":"SPARROW: IDT BREAKPOINT FAIL\n");
    ist_ok=exceptions_ist_test();serial(ist_ok?"SPARROW: IST STACK PASS\n":"SPARROW: IST STACK FAIL\n");
    memory_ok=phys_init(hw.memory_map,hw.memory_map_bytes,hw.memory_desc_size,hw.frame,hw.frame_bytes)&&memory_test();
    serial(memory_ok?"SPARROW: PHYS ALLOCATOR PASS\n":"SPARROW: PHYS ALLOCATOR FAIL\n");
    if(!gdt_ok||!break_ok||!ist_ok||!memory_ok||!vm_init(&hw)){
        serial("SPARROW: VIRTUAL MEMORY INIT FAIL\n");
        for(;;)__asm__ volatile("cli; hlt");
    }
    serial("SPARROW: OWN CR3 ACTIVE\n");
    vm_ok=vm_selftest();
    diagnostic_line("SPARROW: OWN CR3 ROOT ",vm_stats().root);
    serial(vm_registers_verify()?"SPARROW: HARDWARE W-X PASS\n":"SPARROW: HARDWARE W-X FAIL\n");
    serial(vm_ok?"SPARROW: VM PROTECTION PASS\n":"SPARROW: VM PROTECTION FAIL\n");
    if(!vm_ok){for(;;)__asm__ volatile("cli; hlt");}
    unsigned drives=disk_init();
    settings_init();SettingsStatus pref=settings_status();
    if(pref.state==SETTINGS_RESTORED){
        theme=pref.theme;char msg[72];copy(msg,"SETTINGS RESTORED: ",72);append(msg,theme_names[theme],72);logline(msg);
    }else if(pref.state==SETTINGS_EMPTY)logline("SETTINGS LAB: EMPTY");
    else if(pref.state==SETTINGS_INVALID)logline("SETTINGS LAB: INVALID / SESSION ONLY");
    else logline("SETTINGS LAB: DISABLED OR ABSENT");
    archive_init();ArchiveStatus ar=archive_status();
    logline(ar.state==ARCHIVE_READY?"VM ARCHIVE: READY":ar.state==ARCHIVE_EMPTY?"VM ARCHIVE: EMPTY":ar.state==ARCHIVE_INVALID?"VM ARCHIVE: INVALID":"VM ARCHIVE: DISABLED OR ABSENT");
    diagnostic_line("USB STAGE: ",usb_stage());
    for(unsigned i=0;i<drives;i++)fat_mount(i,&volumes[i]);
    if(drives)serial("SPARROW: BLOCK DRIVERS READY\n");
    else serial("SPARROW: NO BLOCK DEVICES\n");
    disk_report();
    serial("SPARROW: SETTING UP USER PROCESSES\n");
    user_ok=user_init()&&user_selftest();
    serial(user_ok?"SPARROW: USER ISOLATION PASS\n":"SPARROW: USER ISOLATION FAIL\n");
    if(!user_ok){UserStats u=user_stats();diagnostic_line("RUNS: ",u.runs);diagnostic_line("SYSCALLS: ",u.syscalls);diagnostic_line("DENIED: ",u.denied_reads);diagnostic_line("CONTAINED: ",u.contained_faults);diagnostic_line("PID1 STATUS: ",u.last_status[0]);diagnostic_line("PID2 STATUS: ",u.last_status[1]);for(;;)__asm__ volatile("cli; hlt");}
    if(!user_lifecycle_test()){serial("SPARROW: PROCESS LIFECYCLE FAIL\n");for(;;)__asm__ volatile("cli; hlt");}
    serial("SPARROW: PROCESS LIFECYCLE PASS\n");
    scheduler_init();serial("SPARROW: ENABLING PIT IRQ0\n");scheduler_start();
    sched_ok=scheduler_selftest();
    serial(sched_ok?"SPARROW: SCHEDULER PASS\n":"SPARROW: SCHEDULER FAIL\n");
    if(!sched_ok){for(;;)__asm__ volatile("cli; hlt");}
    if(!user_preempt_test()){
        serial("SPARROW: USER PREEMPTION FAIL\n");
        UserStats s=user_stats();diagnostic_line("TICKS: ",s.preempt_ticks);diagnostic_line("SWITCHES: ",s.preempt_switches);
        diagnostic_line("WORK A: ",s.preempt_work[0]);diagnostic_line("WORK B: ",s.preempt_work[1]);
        diagnostic_line("ADV A: ",s.preempt_advances[0]);diagnostic_line("ADV B: ",s.preempt_advances[1]);
        for(;;)__asm__ volatile("cli; hlt");
    }
    serial("SPARROW: USER PREEMPTION PASS\n");
    scheduler_workers(0);serial("SPARROW: DEMO WORKERS OFF BY DEFAULT / HLT IDLE\n");
    logline("SPARROW OS 0.22 / NATIVE X86-64");
    logline("BOOT SERVICES EXITED; TYPE HELP.");
    draw();serial("SPARROW: DESKTOP READY\n");
    for(;;){
        for(unsigned j=0;j<32;j++){u8 s=inb(0x64);if(!(s&1))break;u8 k=inb(0x60);if(!(s&32))scan(k);}
        for(unsigned j=0;j<32&&(inb(0x3fd)&1);j++)keychar((char)inb(0x3f8));
        if(view==3&&scheduler_stats().ticks-last_tasks_draw>=50)draw_tasks();
        if(view==4&&user_bg_enabled()&&scheduler_stats().ticks-last_users_draw>=50)draw_users();
        if(!user_bg_enabled())service_tick(scheduler_stats().ticks);
        if(view==10&&scheduler_stats().ticks-last_manager_draw>=50)draw_manager();
        __asm__ volatile("hlt":::"memory");idle_wakes++;
    }
}
