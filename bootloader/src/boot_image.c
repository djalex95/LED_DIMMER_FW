#include "boot_image.h"
#include <string.h>
static const uint8_t commit[16]={'L','D','O','K',1,0,0,0,0xa5,0x5a,0xc3,0x3c,0x96,0x69,0xf0,0x0f};
static uint32_t le(const uint8_t *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static uint32_t crc_step(uint32_t crc,const uint8_t *p,size_t n){
    while(n--){crc^=*p++;for(unsigned i=0;i<8;i++)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1u)));}return crc;
}
uint32_t boot_crc32(const void *p,size_t n){return ~crc_step(0xffffffffu,p,n);}
bool boot_manifest_decode(const uint8_t h[BOOT_HEADER_SIZE],boot_manifest *m){
    if(!h || !m || memcmp(h,"LDIM",4) || le(h+4)!=1 || le(h+8)!=BOOT_PRODUCT ||
       le(h+12)!=BOOT_APP_BASE || le(h+20)>BOOT_VERSION || le(h+24)<8 ||
       le(h+24)>BOOT_APP_CAPACITY || boot_crc32(h,32)!=le(h+32))return false;
    for(unsigned i=36;i<48;i++)if(h[i])return false;
    *m=(boot_manifest){le(h+16),le(h+24),le(h+28)};return true;
}
static bool payload_valid(const boot_io *io,const boot_manifest *m){
    uint8_t buf[128];uint32_t crc=0xffffffffu;
    if(!io->read(io->context,BOOT_APP_BASE,buf,8))return false;
    uint32_t sp=le(buf),pc=le(buf+4);
    if(sp<=0x20000000u || sp>0x20020000u || (sp&7u) || !(pc&1u) ||
       (pc&~1u)<BOOT_APP_BASE+8u || (pc&~1u)>=BOOT_APP_BASE+m->length)return false;
    for(uint32_t pos=0;pos<m->length;){
        size_t n=m->length-pos;if(n>sizeof buf)n=sizeof buf;
        if(!io->read(io->context,BOOT_APP_BASE+pos,buf,n))return false;
        crc=crc_step(crc,buf,n);pos+=(uint32_t)n;
    }
    return ~crc==m->crc;
}
bool boot_image_valid(const boot_io *io,boot_manifest *out){
    uint8_t h[48],c[16];boot_manifest m;
    if(!io || !io->read || !io->read(io->context,BOOT_META_BASE,h,sizeof h) ||
       !io->read(io->context,BOOT_META_BASE+BOOT_COMMIT_OFFSET,c,sizeof c) ||
       memcmp(c,commit,sizeof c) || !boot_manifest_decode(h,&m) || !payload_valid(io,&m))return false;
    if(out)*out=m;
    return true;
}
void boot_update_init(boot_update *u,const boot_io *io){memset(u,0,sizeof *u);u->io=*io;}
void boot_update_abort(boot_update *u){u->active=false;}
static boot_result failure(boot_update *u){u->active=false;return BOOT_IO_ERROR;}
boot_result boot_update_begin(boot_update *u,const uint8_t h[48]){
    boot_manifest m;
    if(!u || !u->io.read || !u->io.erase || !u->io.program || !boot_manifest_decode(h,&m))return BOOT_INVALID;
    u->active=false;
    /* Invalidate the old manifest BEFORE touching any old application byte. */
    if(!u->io.erase(u->io.context,BOOT_META_BASE,BOOT_PAGE_SIZE))return BOOT_IO_ERROR;
    uint8_t c[16];
    if(!u->io.read(u->io.context,BOOT_META_BASE+BOOT_COMMIT_OFFSET,c,sizeof c))return BOOT_IO_ERROR;
    for(unsigned i=0;i<16;i++)if(c[i]!=255)return BOOT_IO_ERROR;
    uint32_t erase=(m.length+BOOT_PAGE_SIZE-1u)&~(BOOT_PAGE_SIZE-1u);
    if(!u->io.erase(u->io.context,BOOT_APP_BASE,erase))return BOOT_IO_ERROR;
    u->manifest=m;memcpy(u->header,h,48);u->offset=0;u->active=true;return BOOT_OK;
}
boot_result boot_update_write(boot_update *u,uint32_t off,const uint8_t *p,size_t n,uint32_t crc){
    if(!u || !u->active)return BOOT_NOT_ACTIVE;
    if(!p || n==0 || n>BOOT_BLOCK_SIZE || off>u->manifest.length || n>u->manifest.length-off ||
       (off&15u) || ((n&15u) && off+n!=u->manifest.length))return BOOT_INVALID;
    if(boot_crc32(p,n)!=crc)return BOOT_CRC_ERROR;
    uint8_t verify[BOOT_BLOCK_SIZE],aligned[BOOT_BLOCK_SIZE];
    /* Idempotent retry of a completely acknowledged/programmed prefix; never rewrite ECC units. */
    if(off<u->offset){
        if(n>u->offset-off)return BOOT_SEQUENCE;
        if(!u->io.read(u->io.context,BOOT_APP_BASE+off,verify,n))return failure(u);
        return memcmp(verify,p,n)==0 ? BOOT_OK : BOOT_SEQUENCE;
    }
    if(off!=u->offset)return BOOT_SEQUENCE;
    size_t padded=(n+15u)&~(size_t)15u;memset(aligned,255,padded);memcpy(aligned,p,n);
    if(!u->io.program(u->io.context,BOOT_APP_BASE+off,aligned,padded) ||
       !u->io.read(u->io.context,BOOT_APP_BASE+off,verify,padded) || memcmp(verify,aligned,padded))return failure(u);
    u->offset+=(uint32_t)n;return BOOT_OK;
}
boot_result boot_update_finish(boot_update *u){
    if(!u || !u->active)return BOOT_NOT_ACTIVE;
    if(u->offset!=u->manifest.length)return BOOT_SEQUENCE;
    if(!payload_valid(&u->io,&u->manifest)){u->active=false;return BOOT_CRC_ERROR;}
    uint8_t h[48];
    if(!u->io.program(u->io.context,BOOT_META_BASE,u->header,48) ||
       !u->io.read(u->io.context,BOOT_META_BASE,h,48) || memcmp(h,u->header,48))return failure(u);
    /* Commit in its own previously erased 128-bit programming unit, written exactly once. */
    if(!u->io.program(u->io.context,BOOT_META_BASE+48,commit,16))return failure(u);
    u->active=false;return boot_image_valid(&u->io,NULL) ? BOOT_OK : BOOT_IO_ERROR;
}
