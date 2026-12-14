/**
 * @file debug_cmd.c
 * @brief Parser for the debug UART command line (see debug_cmd.h).
 */
#include "debug_cmd.h"
#include <stddef.h>
#include <string.h>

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

/** @brief Copies @p n bytes. */
static void copy(char *dst, const char *src, unsigned n) { for(unsigned i=0;i<n;i++) dst[i]=src[i]; }
/** @brief Length of a NUL-terminated string. */
static unsigned length(const char *s) { unsigned n=0; while(s[n]) n++; return n; }
/** @brief Shows history entry @p k (0 = newest) or an empty line (k < 0) and redraws it. */
static unsigned show(debug_line *l, int k, char *echo) {
    l->browse=k;
    if(k<0) { l->len=0; l->line[0]='\0'; }
    else {
        const char *h=l->history[(l->newest+DEBUG_LINE_HISTORY-(unsigned)k)%DEBUG_LINE_HISTORY];
        l->len=length(h); copy(l->line,h,l->len+1u);
    }
    l->overflow=false;
    copy(echo,"\r\x1b[K",4u);
    copy(echo+4,l->line,l->len);
    return 4u+l->len;
}

debug_line_event debug_line_feed(debug_line *l, char ch, char *cmd, char *echo, unsigned *echo_len) {
    *echo_len=0;
    if(l->esc==1u) { l->esc=(ch=='[' || ch=='O') ? 2u : 0u; return DEBUG_LINE_NONE; }
    if(l->esc==2u) {
        if(ch>='@' && ch<='~') { /* final byte */
            l->esc=0;
            if(ch=='A' && l->count && l->browse+1<(int)l->count) *echo_len=show(l,l->browse+1,echo);
            else if(ch=='B' && l->browse>=0) *echo_len=show(l,l->browse-1,echo);
        }
        return DEBUG_LINE_NONE;
    }
    if(ch==0x1b) { l->esc=1u; return DEBUG_LINE_NONE; }
    if(ch=='\r' || ch=='\n') {
        if(ch=='\n' && l->len==0u && !l->overflow) return DEBUG_LINE_NONE; /* CR LF from the terminal */
        copy(echo,"\r\n",2u); *echo_len=2u;
        bool too_long=l->overflow;
        l->line[l->len]='\0';
        if(!too_long) {
            copy(cmd,l->line,l->len+1u);
            const char *newest=l->history[l->newest];
            bool repeat=l->count && length(newest)==l->len;
            for(unsigned i=0; repeat && i<l->len; i++) if(newest[i]!=l->line[i]) repeat=false;
            if(l->len && !repeat) {
                l->newest=l->count ? (l->newest+1u)%DEBUG_LINE_HISTORY : 0u;
                copy(l->history[l->newest],l->line,l->len+1u);
                if(l->count<DEBUG_LINE_HISTORY) l->count++;
            }
        }
        l->len=0; l->line[0]='\0'; l->overflow=false; l->browse=-1;
        return too_long ? DEBUG_LINE_TOO_LONG : DEBUG_LINE_READY;
    }
    if(ch=='\b' || ch==0x7f) {
        if(l->len) { l->len--; l->line[l->len]='\0'; copy(echo,"\b \b",3u); *echo_len=3u; }
        return DEBUG_LINE_NONE;
    }
    if(ch>=' ' && ch<0x7f) {
        if(l->len<DEBUG_CMD_MAX_LINE) { l->line[l->len++]=ch; l->line[l->len]='\0'; echo[0]=ch; *echo_len=1u; }
        else l->overflow=true;
    }
    return DEBUG_LINE_NONE;
}

bool debug_cmd_parse(const char *line, debug_cmd *out) {
    char buf[DEBUG_CMD_MAX_LINE+2u];
    const char *w[4]={NULL,NULL,NULL,NULL};
    debug_cmd c={DEBUG_CMD_EMPTY,-1,0,"",0};
    if(!out) return false;
    unsigned n=line ? split(line,buf,w) : 0u;
    if(n==0u) { *out=c; return false; }
    static const struct { const char *word; debug_cmd_kind kind; } table[]={
        {"help",DEBUG_CMD_HELP},{"?",DEBUG_CMD_HELP},{"stat",DEBUG_CMD_STAT},{"adc",DEBUG_CMD_ADC},
        {"bts",DEBUG_CMD_BTS},{"reset",DEBUG_CMD_RESET},{"ch",DEBUG_CMD_CH},{"pwm",DEBUG_CMD_PWM},
        {"diag",DEBUG_CMD_DIAG},{"mon",DEBUG_CMD_MON},{"log",DEBUG_CMD_LOG},{"ble",DEBUG_CMD_BLE},
        {"load",DEBUG_CMD_LOAD},{"unlock",DEBUG_CMD_UNLOCK},{"trace",DEBUG_CMD_TRACE},{"factory",DEBUG_CMD_FACTORY},
        {"freq",DEBUG_CMD_FREQ},{"curve",DEBUG_CMD_CURVE},{"dsel",DEBUG_CMD_DSEL},{"hwtrip",DEBUG_CMD_HWTRIP},
        {"start",DEBUG_CMD_START},{"name",DEBUG_CMD_NAME}};
    debug_cmd_kind kind=DEBUG_CMD_UNKNOWN;
    for(unsigned i=0; i<sizeof table/sizeof table[0]; i++) if(same(w[0],table[i].word)) kind=table[i].kind;
    c.kind=kind==DEBUG_CMD_UNKNOWN ? DEBUG_CMD_UNKNOWN : DEBUG_CMD_BAD_ARGS;
    if(kind==DEBUG_CMD_UNKNOWN || (n>4u && kind!=DEBUG_CMD_NAME)) { *out=c; return false; }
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
        else if(n==2u && same(w[1],"reset")) { c.value=DEBUG_BLE_RESET; c.kind=kind; }
        else if(n==2u && same(w[1],"unbond")) { c.value=DEBUG_BLE_UNBOND; c.kind=kind; }
        else if(n==3u && same(w[1],"secflags") && number(w[2],DEBUG_BLE_SECFLAGS_MAX,&c.limit)) { c.value=DEBUG_BLE_SECFLAGS; c.kind=kind; }
        else if(n==3u && same(w[1],"pin") && strlen(w[2])==6u && number(w[2],999999u,&c.limit)) { c.value=DEBUG_BLE_PIN; c.kind=kind; }
        break;
    case DEBUG_CMD_LOAD:
        if(n==2u && same(w[1],"off")) { c.channel=-1; c.kind=kind; }
        else if((n==3u || n==4u) && channel(w[1],&c.channel) && number(w[2],100u,&c.value)) {
            c.limit=DEBUG_LOAD_DEFAULT_MA;
            if(n==3u || (number(w[3],DEBUG_LOAD_MAX_MA,&c.limit) && c.limit>=100u)) c.kind=kind;
        }
        break;
    case DEBUG_CMD_UNLOCK:
        if((n==2u || n==3u) && channel(w[1],&c.channel)) {
            c.limit=0; /* keep the trip current of the channel */
            if(n==2u || (number(w[2],DEBUG_LOAD_MAX_MA,&c.limit) && c.limit>=100u)) c.kind=kind;
        }
        break;
    case DEBUG_CMD_TRACE:
        if(n>=2u && channel(w[1],&c.channel)) {
            c.value=DEBUG_TRACE_DEFAULT_MS; c.limit=0;
            bool ok=n<3u || (number(w[2],DEBUG_TRACE_MAX_MS,&c.value) && c.value>=1u);
            if(ok && n==4u) ok=number(w[3],DEBUG_TRACE_MAX_US,&c.limit);
            if(ok) c.kind=kind;
        }
        break;
    case DEBUG_CMD_FREQ:
        if(n==2u && number(w[1],2000u,&c.value) && c.value>=200u) c.kind=kind;
        break;
    case DEBUG_CMD_CURVE:
        if(n==3u && channel(w[1],&c.channel)) {
            if(same(w[2],"cie")) { c.value=0; c.kind=kind; }
            else if(same(w[2],"lin")) { c.value=1; c.kind=kind; }
            else if(same(w[2],"switch")) { c.value=2; c.kind=kind; }
        }
        break;
    case DEBUG_CMD_HWTRIP:
        if(n==1u) c.kind=kind;
        break;
    case DEBUG_CMD_START:
        if(n==2u && same(w[1],"last")) { c.value=0; c.kind=kind; }
        else if(n==2u && same(w[1],"off")) { c.value=1; c.kind=kind; }
        break;
    case DEBUG_CMD_NAME:
        if(n>=2u && channel(w[1],&c.channel)) {
            /* The rest of the line after the channel number, blanks inside kept. */
            const char *p=line; unsigned skip=0;
            while(*p) { while(blank(*p)) p++; if(skip==2u || !*p) break; while(*p && !blank(*p)) p++; skip++; }
            unsigned len=length(p); while(len && blank(p[len-1u])) len--;
            if(len<=DEBUG_NAME_MAX) { copy(c.text,p,len); c.text[len]='\0'; c.kind=kind; }
        }
        break;
    case DEBUG_CMD_DSEL:
        if(n==2u && same(w[1],"auto")) { c.channel=-1; c.kind=kind; }
        else if(n==2u && channel(w[1],&c.channel)) c.kind=kind;
        break;
    case DEBUG_CMD_FACTORY:
        if(n==3u && same(w[1],"reset")) {
            if(same(w[2],"a")) c.value=1u; else if(same(w[2],"b")) c.value=2u; else if(same(w[2],"c")) c.value=3u;
            if(c.value) c.kind=kind;
        }
        break;
    default:
        break;
    }
    if(c.kind==DEBUG_CMD_BAD_ARGS) { c.channel=-1; c.value=0; c.limit=0; c.text[0]='\0'; }
    *out=c;
    return c.kind!=DEBUG_CMD_BAD_ARGS;
}
