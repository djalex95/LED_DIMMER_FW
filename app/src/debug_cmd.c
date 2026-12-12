/**
 * @file debug_cmd.c
 * @brief Parser for the debug UART command line (see debug_cmd.h).
 */
#include "debug_cmd.h"
#include <stddef.h>

/** @brief Lower-case ASCII letter. */
static char lower(char c) { return (c>='A' && c<='Z') ? (char)(c-'A'+'a') : c; }
/** @brief Blank or tab. */
static bool blank(char c) { return c==' ' || c=='\t'; }

/** @brief Splits @p line into at most 4 words (copies into @p buf, lower case); 5 = too many words or too long. */
static unsigned split(const char *line, char buf[DEBUG_CMD_MAX_LINE+2u], const char *word[4]) {
    unsigned n=0,len=0;
    bool in_word=false;
    for(const char *p=line; *p; p++) {
        if(blank(*p)) { if(in_word){buf[len++]='\0';in_word=false;} continue; }
        if(len>=DEBUG_CMD_MAX_LINE) { buf[len]='\0'; return 5u; } /* too long: never parse a truncated word */
        if(!in_word) { if(n==4u) { buf[len]='\0'; return 5u; } word[n++]=&buf[len]; in_word=true; }
        buf[len++]=lower(*p);
    }
    buf[len]='\0';
    return n;
}
/** @brief True if @p a equals @p b. */
static bool same(const char *a, const char *b) {
    while(*a && *a==*b) { a++; b++; }
    return *a==*b;
}
/** @brief Parses a decimal number 0..max (no sign, no blanks). */
static bool number(const char *s, uint32_t max, uint32_t *out) {
    uint32_t v=0;
    if(!s || !*s) return false;
    for(; *s; s++) {
        if(*s<'0' || *s>'9') return false;
        v=v*10u+(uint32_t)(*s-'0');
        if(v>max) return false;
    }
    *out=v;
    return true;
}
/** @brief Parses a board channel number 1..4 into 0..3. */
static bool channel(const char *s, int *out) {
    uint32_t v;
    if(!number(s,4u,&v) || v==0u) return false;
    *out=(int)v-1;
    return true;
}

bool debug_cmd_parse(const char *line, debug_cmd *out) {
    char buf[DEBUG_CMD_MAX_LINE+2u];
    const char *w[4]={NULL,NULL,NULL,NULL};
    debug_cmd c={DEBUG_CMD_EMPTY,-1,0,0};
    if(!out) return false;
    unsigned n=line ? split(line,buf,w) : 0u;
    if(n==0u) { *out=c; return false; }
    static const struct { const char *word; debug_cmd_kind kind; } table[]={
        {"help",DEBUG_CMD_HELP},{"?",DEBUG_CMD_HELP},{"stat",DEBUG_CMD_STAT},{"adc",DEBUG_CMD_ADC},
        {"bts",DEBUG_CMD_BTS},{"reset",DEBUG_CMD_RESET},{"ch",DEBUG_CMD_CH},{"pwm",DEBUG_CMD_PWM},
        {"diag",DEBUG_CMD_DIAG},{"mon",DEBUG_CMD_MON},{"log",DEBUG_CMD_LOG},{"ble",DEBUG_CMD_BLE},
        {"load",DEBUG_CMD_LOAD}};
    debug_cmd_kind kind=DEBUG_CMD_UNKNOWN;
    for(unsigned i=0; i<sizeof table/sizeof table[0]; i++) if(same(w[0],table[i].word)) kind=table[i].kind;
    c.kind=kind==DEBUG_CMD_UNKNOWN ? DEBUG_CMD_UNKNOWN : DEBUG_CMD_BAD_ARGS;
    if(kind==DEBUG_CMD_UNKNOWN || n>4u) { *out=c; return false; }
    switch(kind) {
    case DEBUG_CMD_HELP: case DEBUG_CMD_STAT: case DEBUG_CMD_ADC: case DEBUG_CMD_BTS: case DEBUG_CMD_RESET:
        if(n==1u) c.kind=kind;
        break;
    case DEBUG_CMD_CH:
        if(n==3u && channel(w[1],&c.channel)) {
            if(same(w[2],"off")) { c.value=0; c.kind=kind; }
            else if(number(w[2],100u,&c.value)) c.kind=kind;
        }
        break;
    case DEBUG_CMD_PWM:
        if(n==2u && same(w[1],"off")) { c.channel=-1; c.value=0; c.kind=kind; }
        else if(n==3u && channel(w[1],&c.channel) && number(w[2],100u,&c.value)) c.kind=kind;
        break;
    case DEBUG_CMD_DIAG:
        if(n==2u && same(w[1],"off")) { c.channel=-1; c.kind=kind; }
        else if(n==2u && channel(w[1],&c.channel)) c.kind=kind;
        break;
    case DEBUG_CMD_MON:
        if(n==2u && number(w[1],10000u,&c.value) && (c.value==0u || c.value>=100u)) c.kind=kind;
        break;
    case DEBUG_CMD_LOG:
        if(n==2u && same(w[1],"on")) { c.value=1; c.kind=kind; }
        else if(n==2u && same(w[1],"off")) { c.value=0; c.kind=kind; }
        break;
    case DEBUG_CMD_BLE:
        if(n==1u) { c.value=DEBUG_BLE_STATUS; c.kind=kind; }
        else if(n==2u && same(w[1],"on")) { c.value=DEBUG_BLE_ON; c.kind=kind; }
        else if(n==2u && same(w[1],"off")) { c.value=DEBUG_BLE_OFF; c.kind=kind; }
        else if(n==2u && same(w[1],"state")) { c.value=DEBUG_BLE_STATE; c.kind=kind; }
        break;
    case DEBUG_CMD_LOAD:
        if(n==2u && same(w[1],"off")) { c.channel=-1; c.kind=kind; }
        else if((n==3u || n==4u) && channel(w[1],&c.channel) && number(w[2],100u,&c.value)) {
            c.limit=DEBUG_LOAD_DEFAULT_MA;
            if(n==3u || (number(w[3],DEBUG_LOAD_MAX_MA,&c.limit) && c.limit>=100u)) c.kind=kind;
        }
        break;
    default:
        break;
    }
    if(c.kind==DEBUG_CMD_BAD_ARGS) { c.channel=-1; c.value=0; c.limit=0; }
    *out=c;
    return c.kind!=DEBUG_CMD_BAD_ARGS;
}
