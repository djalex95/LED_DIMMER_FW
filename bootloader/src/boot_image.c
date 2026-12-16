/**
 * @file boot_image.c
 * @brief Image check and power-loss safe update sequence (pure C, flash access via boot_io).
 *
 * Flash layout (see boot_image.h): manifest page at BOOT_META_BASE with the
 * 48-byte header "LDIM" at +0 and the 16-byte commit record "LDOK..." at
 * +BOOT_COMMIT_OFFSET, application slot at BOOT_APP_BASE.
 *
 * Update order: erase manifest page (old image invalid) -> erase slot ->
 * program data blocks -> verify CRC -> program header -> program commit
 * record. An image counts as valid only if the commit record is present, so a
 * power loss at any point leaves either the old state or no valid image,
 * never a partially written image that would be started.
 */
#include "boot_image.h"
#include <string.h>
/** @brief Commit record written last; its presence marks the image as complete. */
static const uint8_t commit[16]={'L','D','O','K',1,0,0,0,0xa5,0x5a,0xc3,0x3c,0x96,0x69,0xf0,0x0f};
/** @brief Reads a little-endian 32-bit value. */
static uint32_t le(const uint8_t *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
/** @brief CRC-32 (IEEE 802.3, reflected, polynomial 0xEDB88320) without pre/post inversion. */
static uint32_t crc_step(uint32_t crc,const uint8_t *p,size_t n){
    while(n--){crc^=*p++;for(unsigned i=0;i<8;i++)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1u)));}return crc;
}
/** @brief CRC-32 (IEEE) of @p n bytes, same as zlib.crc32. */
uint32_t boot_crc32(const void *p,size_t n){return ~crc_step(0xffffffffu,p,n);}
bool boot_identity_valid(const uint32_t info[8],const uint32_t uid[3]) {
    return info && uid && info[0]==BOOT_INFO_MAGIC && info[1]==BOOT_VERSION &&
           info[2]==~BOOT_VERSION && info[3]==BOOT_PRODUCT &&
           !memcmp(info+4,uid,12) && info[7]==boot_crc32(info,28);
}
/**
 * @brief Checks and decodes a 48-byte manifest header.
 *
 * Header layout (little endian): 0 "LDIM", 4 format (1), 8 product,
 * 12 load address (BOOT_APP_BASE), 16 image version, 20 minimum bootloader
 * version, 24 length (8..BOOT_APP_CAPACITY), 28 image CRC-32,
 * 32 header CRC-32 over bytes 0..31, 36..47 reserved (0).
 * @return false if any field is out of range.
 */
bool boot_manifest_decode(const uint8_t h[BOOT_HEADER_SIZE],boot_manifest *m){
    if(!h || !m || memcmp(h,"LDIM",4) || le(h+4)!=1 || le(h+8)!=BOOT_PRODUCT ||
       le(h+12)!=BOOT_APP_BASE || le(h+20)<BOOT_MIN_REV061 || le(h+20)>BOOT_VERSION || le(h+24)<8 ||
       le(h+24)>BOOT_APP_CAPACITY || boot_crc32(h,32)!=le(h+32))return false;
    for(unsigned i=36;i<48;i++)if(h[i])return false;
    *m=(boot_manifest){le(h+16),le(h+24),le(h+28)};return true;
}
/**
 * @brief Checks the vector table (stack pointer in RAM, Thumb reset vector
 *        inside the image) and the CRC-32 over the whole image.
 */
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
/** @brief True if commit record, header and payload of the stored image are valid; fills @p out. */
bool boot_image_valid(const boot_io *io,boot_manifest *out){
    uint8_t h[48],c[16];boot_manifest m;
    if(!io || !io->read || !io->read(io->context,BOOT_META_BASE,h,sizeof h) ||
       !io->read(io->context,BOOT_META_BASE+BOOT_COMMIT_OFFSET,c,sizeof c) ||
       memcmp(c,commit,sizeof c) || !boot_manifest_decode(h,&m) || !payload_valid(io,&m))return false;
    if(out)*out=m;
    return true;
}
/** @brief Prepares an update context (no flash access). */
void boot_update_init(boot_update *u,const boot_io *io){memset(u,0,sizeof *u);u->io=*io;}
/** @brief Stops the update; flash is left as it is and the image stays invalid. */
void boot_update_abort(boot_update *u){u->active=false;}
/** @brief Ends the update after a flash error. */
static boot_result failure(boot_update *u){u->active=false;return BOOT_IO_ERROR;}
/**
 * @brief Starts an update: invalidates the old image and erases the pages the new image needs.
 * @return BOOT_INVALID for a bad header, BOOT_IO_ERROR if erasing fails.
 */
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
/**
 * @brief Programs one block at @p off after checking its CRC.
 *
 * Blocks must arrive in order and 16-byte aligned; only the last block may
 * have a length that is not a multiple of 16 (padded with 0xFF). A block that
 * lies completely inside the already written part is compared, not
 * rewritten, so a repeated block after a lost acknowledgement is accepted.
 * Every programmed block is read back.
 */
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
/**
 * @brief Completes the update: checks the image CRC, writes header and commit record and re-checks.
 * @return BOOT_SEQUENCE if data is missing, BOOT_CRC_ERROR for a bad image.
 */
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
