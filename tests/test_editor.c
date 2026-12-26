#include "../src/editor.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
unsigned sata_init(void){return 0;}
unsigned nvme_init(void){return 0;}
unsigned usb_init(void){return 0;}
static void type(const char*s){for(;*s;s++)assert(editor_insert((u8)*s));}
int main(void){
    disk_init();assert(!editor_open("code.c",1));assert(ram_plan()&&ram_confirm());
    assert(!editor_open("../bad",1)&&!editor_open("longfilename.txt",1)&&!editor_open("missing.c",0));
    assert(editor_open("code.c",1)&&editor_status().dirty&&!editor_close(0));
    type("int Answer = 42;\n");assert(editor_tab());type("// text");
    assert(editor_status().line==1&&editor_status().column==11);
    assert(editor_key(EDIT_UP)&&editor_status().line==0);
    assert(editor_key(EDIT_END)&&editor_key(EDIT_LEFT)&&editor_key(EDIT_BACKSPACE)&&editor_insert('3'));
    assert(editor_save()&&!editor_status().dirty&&editor_close(0));u8 b[32768];usize n;
    assert(ram_file_read("CODE.C",b,sizeof(b),&n)&&n==sizeof("int Answer = 43;\n    // text")-1&&!memcmp(b,"int Answer = 43;\n    // text",n));
    assert(!editor_open("CODE.C",1)&&editor_open("CODE.C",0)&&editor_insert('X')&&!editor_open("new.txt",1)&&!editor_close(0));
    assert(ram_file_write("CODE.C",(const u8*)"external",8,1)&&!editor_save()&&editor_close(1));
    assert(ram_file_read("CODE.C",b,sizeof(b),&n)&&n==8&&!memcmp(b,"external",8));
    u8 bin[]={0,255};assert(ram_file_write("BIN.DAT",bin,2,0)&&!editor_open("BIN.DAT",0));
    assert(editor_open("FULL.TXT",1));for(unsigned i=0;i<32768;i++)assert(editor_insert('x'));
    assert(!editor_insert('y')&&!editor_tab()&&editor_save()&&editor_close(0));
    assert(editor_open("CODE.C",0)&&editor_insert('y')&&ram_plan()&&ram_confirm()&&!editor_save()&&editor_close(1));
    assert(editor_open("EMPTY.TXT",1)&&editor_save()&&editor_close(0));
    assert(ram_file_read("EMPTY.TXT",b,sizeof(b),&n)&&n==0);
    puts("PASS: text creation, exact case/newline/tab, navigation and edit, save/reopen, dirty close, conflict, binary rejection, 32768 limit, format-generation guard, empty file");
}
