/**
 * @file test_boot.c
 * @brief Host test of boot_image.c: CRC, header checks, update sequence and power loss
 *        at every erased/programmed byte.
 *
 * With one argument (a .factory.bin file) it only checks that the C validator
 * accepts the package written by package_image.py.
 */
#include "boot_image.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t flash[BOOT_FLASH_END-BOOT_FLASH_BASE],saved[sizeof flash],image[317],header[48];
/* remaining >= 0: byte changes left before the simulated power loss; mutations counts all changes. */
static int remaining=-1;static unsigned mutations;
static void put(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(i*8));}
/** @brief Flash model read. */
static bool read_mem(void *c,uint32_t a,void *p,size_t n){(void)c;if(a<BOOT_FLASH_BASE || a>BOOT_FLASH_END || n>BOOT_FLASH_END-a)return false;memcpy(p,flash+a-BOOT_FLASH_BASE,n);return true;}
/** @brief Erases or programs bytes of the model, stopping at the simulated power loss. */
static bool change(uint32_t a,const uint8_t *p,size_t n,bool erase){
    assert(a>=BOOT_META_BASE && a<=BOOT_FLASH_END && n<=BOOT_FLASH_END-a);
    for(size_t i=0;i<n;i++){
        if(remaining==0)return false;
        if(remaining>0)--remaining;
        uint8_t *q=&flash[a+i-BOOT_FLASH_BASE];if(!erase)assert(*q==255);
        *q=erase ? 255 : p[i];mutations++;
    }return true;
}
static bool erase_mem(void *c,uint32_t a,size_t n){(void)c;assert(a%BOOT_PAGE_SIZE==0 && n%BOOT_PAGE_SIZE==0);return change(a,NULL,n,true);}
static bool program(void *c,uint32_t a,const void *p,size_t n){(void)c;assert(a%16==0 && n%16==0);return change(a,p,n,false);}
static boot_io io={NULL,read_mem,erase_mem,program};
/** @brief Builds a valid manifest header for image[] with @p version. */
static void make_header(uint32_t version){
    memset(header,0,48);memcpy(header,"LDIM",4);put(header+4,1);put(header+8,BOOT_PRODUCT);put(header+12,BOOT_APP_BASE);
    put(header+16,version);put(header+20,BOOT_VERSION);put(header+24,sizeof image);put(header+28,boot_crc32(image,sizeof image));put(header+32,boot_crc32(header,32));
}
/** @brief Runs a complete update of image[] in 128-byte blocks. */
static boot_result install(void){
    boot_update u;boot_update_init(&u,&io);boot_result r=boot_update_begin(&u,header);if(r!=BOOT_OK)return r;
    for(uint32_t pos=0;pos<sizeof image;){size_t n=sizeof image-pos;if(n>128)n=128;
        r=boot_update_write(&u,pos,image+pos,n,boot_crc32(image+pos,n));if(r!=BOOT_OK)return r;pos+=(uint32_t)n;}
    return boot_update_finish(&u);
}
/** @brief Runs all checks; aborts via assert() on the first failure. */
int main(int argc,char **argv){
    if(argc==2){
        memset(flash,255,sizeof flash);FILE *f=fopen(argv[1],"rb");assert(f);
        size_t n=fread(flash+BOOT_META_BASE-BOOT_FLASH_BASE,1,BOOT_FLASH_END-BOOT_META_BASE,f);
        assert(n>BOOT_PAGE_SIZE && !ferror(f));assert(fgetc(f)==EOF);fclose(f);
        assert(boot_image_valid(&io,NULL));puts("Python factory package accepted by C boot validator");return 0;
    }
    uint32_t uid[3]={1,2,3}, id[8]={BOOT_INFO_MAGIC,BOOT_VERSION,~BOOT_VERSION,BOOT_PRODUCT,1,2,3,0};
    id[7]=boot_crc32(id,28);
    assert(boot_identity_valid(id,uid));
    for (unsigned i=0;i<8;i++) { id[i]^=1; assert(!boot_identity_valid(id,uid)); id[i]^=1; }
    uid[2]++; assert(!boot_identity_valid(id,uid));
    assert(boot_crc32("123456789",9)==0xcbf43926u);
    memset(flash,255,sizeof flash);memset(image,0x55,sizeof image);put(image,0x20010000);put(image+4,BOOT_APP_BASE+65);make_header(1);
    assert(!boot_image_valid(&io,NULL));assert(install()==BOOT_OK);assert(boot_image_valid(&io,NULL));memcpy(saved,flash,sizeof flash);
    /* Valid CRC but wrong board: reject before the first erase. */
    mutations=0;put(header+8,0x44494d31u);put(header+32,boot_crc32(header,32));
    assert(install()==BOOT_INVALID && mutations==0 && boot_image_valid(&io,NULL));
    image[100]^=1;make_header(2);remaining=-1;mutations=0;assert(install()==BOOT_OK);unsigned total=mutations;
    /* Every individual byte of erase/program can be interrupted, including the final commit. */
    for(unsigned cut=0;cut<=total;cut++){
        memcpy(flash,saved,sizeof flash);remaining=(int)cut;(void)install();remaining=-1;
        boot_manifest m;
        if(boot_image_valid(&io,&m))assert(m.version==1 || (m.version==2 && cut==total));
        assert(memcmp(flash,saved,BOOT_META_BASE-BOOT_FLASH_BASE)==0);
    }
    printf("%u power-cut boundaries checked\n",total+1);
    memcpy(flash,saved,sizeof flash);remaining=-1;boot_update u;boot_update_init(&u,&io);
    uint8_t bad[48];memcpy(bad,header,48);bad[12]^=1;assert(boot_update_begin(&u,bad)==BOOT_INVALID);assert(boot_image_valid(&io,NULL));
    assert(boot_update_begin(&u,header)==BOOT_OK);assert(!boot_image_valid(&io,NULL));
    assert(boot_update_finish(&u)==BOOT_SEQUENCE);
    assert(boot_update_write(&u,128,image,128,boot_crc32(image,128))==BOOT_SEQUENCE);
    assert(boot_update_write(&u,0,image,128,0)==BOOT_CRC_ERROR);
    assert(boot_update_write(&u,0,image,128,boot_crc32(image,128))==BOOT_OK);
    unsigned before=mutations;assert(boot_update_write(&u,0,image,128,boot_crc32(image,128))==BOOT_OK);assert(mutations==before);
    assert(boot_update_write(&u,0,image+1,128,boot_crc32(image+1,128))==BOOT_SEQUENCE);
    assert(boot_update_write(&u,0xffffffffu,image,128,0)==BOOT_INVALID);
    boot_update_abort(&u);assert(boot_update_finish(&u)==BOOT_NOT_ACTIVE);assert(!boot_image_valid(&io,NULL));
    /* Semantically invalid but CRC-correct vectors must never commit. */
    put(image,0x10000000);make_header(3);assert(install()==BOOT_CRC_ERROR);assert(!boot_image_valid(&io,NULL));
    put(image,0x20010000);put(image+4,BOOT_APP_BASE+64);make_header(3);assert(install()==BOOT_CRC_ERROR);
    put(image+4,BOOT_APP_BASE+65);make_header(3);assert(install()==BOOT_OK);
    flash[BOOT_APP_BASE-BOOT_FLASH_BASE+200]^=1;assert(!boot_image_valid(&io,NULL));
    make_header(4);put(header+20,BOOT_VERSION+1);put(header+32,boot_crc32(header,32));assert(!boot_manifest_decode(header,&u.manifest));
    make_header(4);put(header+24,BOOT_APP_CAPACITY+1);put(header+32,boot_crc32(header,32));assert(!boot_manifest_decode(header,&u.manifest));
    return 0;
}
