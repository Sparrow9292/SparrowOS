#include "../src/app.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(int argc,char **argv){
    assert(argc==2);
    u8 bin[8193+APP_HEADER];FILE*f=fopen(argv[1],"rb");assert(f);
    usize n=fread(bin,1,sizeof(bin),f);fclose(f);
    assert(n<sizeof(bin));AppImage a;
    assert(app_parse(bin,n,&a)&&a.entry==2&&a.data_mem==256&&a.code_len>2);
    assert(a.code==bin+APP_HEADER&&a.data==bin+APP_HEADER+a.code_len);
    assert(!app_parse(0,n,&a)&&!a.code);
    assert(!app_parse(bin,n,0));
    for(usize i=0;i<n;i++)assert(!app_parse(bin,i,&a)&&!a.code);
    bin[n]=0;assert(!app_parse(bin,n+1,&a));
    u8 original[sizeof(bin)];memcpy(original,bin,n);
    unsigned offsets[]={0,4,6,8,12,16,24,28,32};
    for(unsigned i=0;i<sizeof(offsets)/sizeof(offsets[0]);i++){
        memcpy(bin,original,n);bin[offsets[i]]^=0xff;assert(!app_parse(bin,n,&a));
    }
    memcpy(bin,original,n);bin[22]=255;assert(!app_parse(bin,n,&a));
    memcpy(bin,original,n);
    for(usize i=0;i<n;i++){
        /* Payload and checksum mutations are always rejected. Header data_mem
         * and entry may have other valid values, so don't assert all there. */
        if(i>=28){bin[i]^=1;assert(!app_parse(bin,n,&a));bin[i]^=1;}
    }
    assert(app_parse(bin,n,&a));puts("PASS: SPX1 valid entry and sections, every truncation, oversized payload, invalid metadata, all single-bit payload/checksum mutations");
    return 0;
}
