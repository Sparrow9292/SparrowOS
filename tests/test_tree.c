#include "../src/ramformat.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
unsigned sata_init(void){return 0;}
unsigned nvme_init(void){return 0;}
unsigned usb_init(void){return 0;}
static RamTree t,broken;
static FatPathEntry paths[FAT_LIST_LIMIT];
static u8 data[RAM_FILE_BYTES];
int main(void){
    disk_init();assert(!ram_dir_make("/DOCS"));
    assert(ram_plan()&&ram_confirm());
    unsigned n;int more;FatFile list[FAT_LIST_LIMIT];usize length;
    assert(!ram_dir_make("/")&&!ram_dir_make("/../DOCS")&&!ram_dir_make("/NO/SUB")&&!ram_dir_make("DOCS/SUB"));
    assert(ram_dir_make("/docs")&&ram_dir_make("/docs/src")&&ram_dir_make("/empty"));
    assert(!ram_dir_make("/DOCS")&&!ram_file_write("/docs",data,1,1)&&!ram_file_delete("/docs"));
    assert(ram_file_write("/docs/src/note.txt",(const u8*)"nested",6,0));
    assert(ram_file_write("/note.txt",(const u8*)"root",4,0));
    assert(ram_file_write("/docs/note.txt",0,0,0));
    assert(!ram_dir_remove("/docs")&&!ram_dir_remove("/docs/src")&&!ram_dir_remove("/note.txt"));
    assert(ram_dir_list("/",list,&n)&&n==3);
    assert(ram_dir_list("/DOCS",list,&n)&&n==2&&list[0].directory);
    assert(ram_dir_list("/docs/src",list,&n)&&n==1&&!strcmp(list[0].name,"NOTE.TXT"));
    assert(ram_dir_list("/empty",list,&n)&&n==0&&!ram_dir_list("/no",list,&n));
    assert(ram_file_read("/docs/src/note.txt",data,sizeof(data),&length)&&length==6&&!memcmp(data,"nested",6));
    assert(ram_file_read("/note.txt",data,sizeof(data),&length)&&length==4&&!memcmp(data,"root",4));
    assert(ram_file_read("/docs/note.txt",data,sizeof(data),&length)&&!length);
    assert(!ram_file_read("/docs",data,sizeof(data),&length)&&!ram_file_read("/docs/../note.txt",data,sizeof(data),&length));
    /* Verify independent reader sees the actual on-disk FAT32 directory and '.'/'..' entries. */
    FatVolume vol;assert(fat_mount(ram_status().index,&vol));
    assert(fat_path_list(&vol,"/docs/src",paths,&n,&more)&&n==1&&!more);
    assert(fat_path_read(&vol,"/docs/src/note.txt",data,sizeof(data),&length)&&length==6&&!memcmp(data,"nested",6));
    assert(fat_path_list(&vol,"/",paths,&n,&more)&&n==3);
    u32 docs=paths[0].file.cluster;u8 sector[512];assert(disk_read(vol.disk,vol.data+docs-2,sector));
    assert(!memcmp(sector,".          ",11)&&sector[11]==16&&!memcmp(sector+32,"..         ",11)&&sector[43]==16);
    assert(ram_tree_export(&t));assert(ram_tree_validate(&t));assert(!ram_tree_restore(&t));
    broken=t;broken.node[0].parent=2;assert(!ram_tree_validate(&broken));
    broken=t;broken.node[1].parent=4;assert(!ram_tree_validate(&broken));
    broken=t;broken.node[4].parent=9;assert(!ram_tree_validate(&broken));
    broken=t;broken.node[3].bytes=32769;assert(!ram_tree_validate(&broken));
    broken=t;broken.data[2][0]=1;assert(!ram_tree_validate(&broken));
    broken=t;strcpy(broken.node[5].name,"SRC");assert(!ram_tree_validate(&broken)); /* sibling duplicate */
    assert(ram_dir_remove("/empty")&&ram_dir_make("/docs/new")&&ram_file_write("/docs/new/x.c",(const u8*)"x",1,0));
    assert(ram_file_write("/third.txt",0,0,0)&&!ram_dir_make("/overflow"));
    assert(ram_plan()&&!ram_dir_make("/blocked")&&!ram_file_delete("/note.txt")&&ram_cancel());
    assert(ram_plan()&&ram_confirm()&&!ram_path_exists("/docs"));
    assert(!ram_tree_restore(&broken)&&ram_tree_restore(&t));
    assert(ram_dir_list("/empty",list,&n)&&n==0&&ram_file_read("/docs/src/note.txt",data,sizeof(data),&length)&&length==6);
    assert(ram_file_delete("/docs/src/note.txt")&&ram_dir_remove("/docs/src")&&!ram_path_exists("/docs/src"));
    assert(ram_file_read("/docs/note.txt",data,sizeof(data),&length)&&!length&&ram_file_read("/note.txt",data,sizeof(data),&length)&&length==4);
    puts("PASS: actual nested FAT32 directories, independent reader, dot entries, same names in separate folders, empty folders, bounded slots, path/type/duplicate/nonempty rejection, tree validation, atomic restore and isolated deletion");
}
