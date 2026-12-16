/**
 * @file test_debug_cmd.c
 * @brief Host tests for the debug UART command parser (debug_cmd.c).
 */
#include "debug_cmd.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/** @brief Parses @p line and checks kind, channel and value. */
static void expect(const char *line, debug_cmd_kind kind, int channel, uint32_t value) {
    debug_cmd c;
    bool ok=debug_cmd_parse(line,&c);
    if(c.kind!=kind || c.channel!=channel || c.value!=value) {
        printf("FAIL '%s': kind %d ch %d value %u\n", line ? line : "(null)", (int)c.kind, c.channel, (unsigned)c.value);
        fflush(stdout); assert(0);
    }
    assert(ok==(kind!=DEBUG_CMD_EMPTY && kind!=DEBUG_CMD_UNKNOWN && kind!=DEBUG_CMD_BAD_ARGS));
}

/** @brief Like expect(), additionally checks the current limit. */
static void expect_limit(const char *line, debug_cmd_kind kind, int channel, uint32_t value, uint32_t limit) {
    debug_cmd c;
    expect(line,kind,channel,value);
    (void)debug_cmd_parse(line,&c);
    if(c.limit!=limit) { printf("FAIL '%s': limit %u\n",line,(unsigned)c.limit); fflush(stdout); assert(0); }
}

/* ------------------------------------------------------------------ line editor */
static debug_line ed;
static char cmd[DEBUG_CMD_MAX_LINE+1u], echo_text[4096];
static unsigned echo_total;
/** @brief Feeds @p s; returns the last event, echo is collected in echo_text. */
static debug_line_event feed(const char *s) {
    debug_line_event last=DEBUG_LINE_NONE;
    char e[DEBUG_LINE_ECHO_MAX];
    for(; *s; s++) {
        unsigned n=0;
        debug_line_event r=debug_line_feed(&ed,*s,cmd,e,&n);
        assert(n<=DEBUG_LINE_ECHO_MAX);
        memcpy(echo_text+echo_total,e,n); echo_total+=n; echo_text[echo_total]='\0';
        if(r!=DEBUG_LINE_NONE) last=r;
    }
    return last;
}
static void echo_clear(void) { echo_total=0; echo_text[0]='\0'; }
static void test_line(void) {
    memset(&ed,0,sizeof ed); ed.browse=-1;
    assert(feed("stat\r")==DEBUG_LINE_READY && !strcmp(cmd,"stat") && !strcmp(echo_text,"stat\r\n"));
    assert(feed("\n")==DEBUG_LINE_NONE);                       /* LF after CR ignored */
    assert(feed("ch 1 5x\b0\r\n")==DEBUG_LINE_READY && !strcmp(cmd,"ch 1 50"));
    assert(feed("ch 1 50\r")==DEBUG_LINE_READY && ed.count==2u);  /* repeat not stored twice */
    assert(feed("\r")==DEBUG_LINE_READY && !strcmp(cmd,"") && ed.count==2u);
    echo_clear();
    assert(feed("\x1b[A")==DEBUG_LINE_NONE && !strcmp(ed.line,"ch 1 50") && !strcmp(echo_text,"\r\x1b[Kch 1 50"));
    assert(feed("\x1b[A")==DEBUG_LINE_NONE && !strcmp(ed.line,"stat"));
    assert(feed("\x1bOA")==DEBUG_LINE_NONE && !strcmp(ed.line,"stat")); /* oldest: stays */
    assert(feed("\x1b[B")==DEBUG_LINE_NONE && !strcmp(ed.line,"ch 1 50"));
    assert(feed("\x1b[B")==DEBUG_LINE_NONE && !strcmp(ed.line,"") && ed.browse==-1);
    assert(feed("\x1b[B")==DEBUG_LINE_NONE && !strcmp(ed.line,""));
    assert(feed("\x1b[A\x1b[A\r")==DEBUG_LINE_READY && !strcmp(cmd,"stat") && ed.browse==-1);
    assert(!strcmp(ed.history[ed.newest],"stat") && ed.count==3u);
    assert(feed("\x1b[A\b\b\bop\r")==DEBUG_LINE_READY && !strcmp(cmd,"sop")); /* edit a recalled line */
    assert(feed("\x1b[C\x1b[1;5D\x1b[3~ok\r")==DEBUG_LINE_READY && !strcmp(cmd,"ok")); /* other sequences ignored */
    for(unsigned i=0;i<20u;i++) { char s[16]; snprintf(s,sizeof s,"mon %u\r",100u+i); assert(feed(s)==DEBUG_LINE_READY); }
    assert(ed.count==DEBUG_LINE_HISTORY);
    for(unsigned i=0;i<DEBUG_LINE_HISTORY+3u;i++) (void)feed("\x1b[A");
    assert(!strcmp(ed.line,"mon 112"));                        /* oldest of the last 8 */
    (void)feed("\x1b[B\x1b[B\x1b[B\x1b[B\x1b[B\x1b[B\x1b[B\x1b[B\x1b[B");
    char longline[DEBUG_CMD_MAX_LINE+3u]; memset(longline,'x',DEBUG_CMD_MAX_LINE+1u); longline[DEBUG_CMD_MAX_LINE+1u]='\0';
    assert(feed(longline)==DEBUG_LINE_NONE && feed("\r")==DEBUG_LINE_TOO_LONG && ed.len==0u);
    memset(longline,'y',DEBUG_CMD_MAX_LINE); longline[DEBUG_CMD_MAX_LINE]='\0';
    assert(feed(longline)==DEBUG_LINE_NONE && feed("\r")==DEBUG_LINE_READY && strlen(cmd)==DEBUG_CMD_MAX_LINE);
    echo_clear(); assert(feed("\x1b[A")==DEBUG_LINE_NONE && echo_total==4u+DEBUG_CMD_MAX_LINE);
    puts("debug_line: all tests passed");
}

int main(void) {
    test_line();
    expect(NULL,DEBUG_CMD_EMPTY,-1,0);
    expect("",DEBUG_CMD_EMPTY,-1,0);
    expect("   \t ",DEBUG_CMD_EMPTY,-1,0);
    expect("help",DEBUG_CMD_HELP,-1,0);
    expect("?",DEBUG_CMD_HELP,-1,0);
    expect("  STAT ",DEBUG_CMD_STAT,-1,0);
    expect("adc",DEBUG_CMD_ADC,-1,0);
    expect("bts",DEBUG_CMD_BTS,-1,0);
    expect("reset",DEBUG_CMD_RESET,-1,0);
    expect("stat 1",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("foo",DEBUG_CMD_UNKNOWN,-1,0);
    expect("foo 1 2 3 4 5",DEBUG_CMD_UNKNOWN,-1,0);
    /* ch */
    expect("ch 1 50",DEBUG_CMD_CH,0,50);
    expect("CH 4 100",DEBUG_CMD_CH,3,100);
    expect("ch 2 off",DEBUG_CMD_CH,1,0);
    expect("ch 2 0",DEBUG_CMD_CH,1,0);
    expect("ch 0 50",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ch 5 50",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ch 1 101",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ch 1 -5",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ch 1 5x",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ch 1",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ch 1 50 7",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ch 1 99999999999999",DEBUG_CMD_BAD_ARGS,-1,0);
    /* pwm */
    expect("pwm 3 25",DEBUG_CMD_PWM,2,25);
    expect("pwm off",DEBUG_CMD_PWM,-1,0);
    expect("pwm 3",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("pwm 3 off",DEBUG_CMD_BAD_ARGS,-1,0);
    /* diag */
    expect("diag 1",DEBUG_CMD_DIAG,0,0);
    expect("diag off",DEBUG_CMD_DIAG,-1,0);
    expect("diag 9",DEBUG_CMD_BAD_ARGS,-1,0);
    /* mon */
    expect("mon 0",DEBUG_CMD_MON,-1,0);
    expect("mon 100",DEBUG_CMD_MON,-1,100);
    expect("mon 10000",DEBUG_CMD_MON,-1,10000);
    expect("mon 99",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("mon 10001",DEBUG_CMD_BAD_ARGS,-1,0);
    /* log */
    expect("log on",DEBUG_CMD_LOG,-1,1);
    expect("log OFF",DEBUG_CMD_LOG,-1,0);
    expect("log 1",DEBUG_CMD_BAD_ARGS,-1,0);
    /* too many words, overlong line */
    expect("ch 1 2 3 4 5",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("pwm 1 50                                                              ",DEBUG_CMD_PWM,0,50);
    expect("pwm 1 5000000000000000000000000000000000000000000000000000000000000000",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx",DEBUG_CMD_UNKNOWN,-1,0);
    /* boundary: 47 and 48 characters followed by blanks and another word */
    expect("ch 1 0000000000000000000000000000000000000000050",DEBUG_CMD_CH,0,50);
    expect("ch 1 00000000000000000000000000000000000000000050 x",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ch 1 0000000000000000000000000000000000000000050 x",DEBUG_CMD_BAD_ARGS,-1,0);
    /* ble */
    expect("ble",DEBUG_CMD_BLE,-1,DEBUG_BLE_STATUS);
    expect("BLE Reset",DEBUG_CMD_BLE,-1,DEBUG_BLE_RESET);
    expect("ble unbond",DEBUG_CMD_BLE,-1,DEBUG_BLE_UNBOND);
    expect_limit("ble secflags 0",DEBUG_CMD_BLE,-1,DEBUG_BLE_SECFLAGS,0);
    expect_limit("ble SecFlags 9",DEBUG_CMD_BLE,-1,DEBUG_BLE_SECFLAGS,9);
    expect("ble secflags 10",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ble secflags",DEBUG_CMD_BAD_ARGS,-1,0);
    expect_limit("ble pin 012345",DEBUG_CMD_BLE,-1,DEBUG_BLE_PIN,12345);
    expect_limit("BLE PIN 999999",DEBUG_CMD_BLE,-1,DEBUG_BLE_PIN,999999);
    expect("ble pin 12345",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ble pin 1234567",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ble pin 12a456",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("factory reset a",DEBUG_CMD_FACTORY,-1,1);
    expect("factory reset B",DEBUG_CMD_FACTORY,-1,2);
    expect("factory reset c",DEBUG_CMD_FACTORY,-1,3);
    expect("factory reset d",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("factory reset",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("factory a",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("freq 200",DEBUG_CMD_FREQ,-1,200);
    expect("FREQ 2000",DEBUG_CMD_FREQ,-1,2000);
    expect("freq 199",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("freq 2001",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("freq",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("curve 1 cie",DEBUG_CMD_CURVE,0,0);
    expect("curve 4 LIN",DEBUG_CMD_CURVE,3,1);
    expect("dsel 2",DEBUG_CMD_DSEL,1,0);
    expect("dsel auto",DEBUG_CMD_DSEL,-1,0);
    expect("dsel",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("curve 5 lin",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("curve 1 log",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("curve 2 switch",DEBUG_CMD_CURVE,1,2);
    expect("hwtrip",DEBUG_CMD_HWTRIP,-1,0);
    expect("hwtrip 9500",DEBUG_CMD_BAD_ARGS,-1,0); /* display only */
    expect("start last",DEBUG_CMD_START,-1,0);
    expect("START Off",DEBUG_CMD_START,-1,1);
    expect("start max",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("start",DEBUG_CMD_BAD_ARGS,-1,0);
    {
        debug_cmd c;
        assert(debug_cmd_parse("name 2 Salon",&c) && c.kind==DEBUG_CMD_NAME && c.channel==1 && !strcmp(c.text,"Salon"));
        assert(debug_cmd_parse("  name 4   Kabine ach  ",&c) && c.channel==3 && !strcmp(c.text,"Kabine ach"));
        assert(debug_cmd_parse("name 1 a b c d e",&c) && !strcmp(c.text,"a b c d e"));
        assert(debug_cmd_parse("name 1",&c) && c.kind==DEBUG_CMD_NAME && c.channel==0 && !c.text[0]);
        assert(!debug_cmd_parse("name 1 Kabine achtern",&c) && c.kind==DEBUG_CMD_BAD_ARGS && !c.text[0]);
        assert(!debug_cmd_parse("name 5 x",&c) && c.kind==DEBUG_CMD_BAD_ARGS);
        assert(!debug_cmd_parse("name",&c) && c.kind==DEBUG_CMD_BAD_ARGS);
    }
    expect("ble on",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ble state",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ble 1",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ble on now",DEBUG_CMD_BAD_ARGS,-1,0);
    /* load */
    expect_limit("load 1 50",DEBUG_CMD_LOAD,0,50,DEBUG_LOAD_DEFAULT_MA);
    expect_limit("load 4 0",DEBUG_CMD_LOAD,3,0,DEBUG_LOAD_DEFAULT_MA);
    expect_limit("load 2 100 500",DEBUG_CMD_LOAD,1,100,500);
    expect_limit("load 2 100 5000",DEBUG_CMD_LOAD,1,100,5000);
    expect_limit("load off",DEBUG_CMD_LOAD,-1,0,0);
    expect_limit("load 2 100 5001",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("load 2 100 99",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("load 2 101",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("load 5 50",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("load 1",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("load 1 off",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("load 1 50 1000 x",DEBUG_CMD_BAD_ARGS,-1,0,0);
    /* unlock */
    expect_limit("unlock 1",DEBUG_CMD_UNLOCK,0,0,0);
    expect_limit("UNLOCK 4 2500",DEBUG_CMD_UNLOCK,3,0,2500);
    expect_limit("unlock 2 5000",DEBUG_CMD_UNLOCK,1,0,5000);
    expect_limit("unlock",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("unlock 0",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("unlock 5",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("unlock 1 99",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("unlock 1 5001",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("unlock 1 off",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("unlock 1 1000 x",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("pwm 1 50",DEBUG_CMD_PWM,0,50,0);
    /* trace: value = duration ms, limit = sample interval us */
    expect_limit("trace 1",DEBUG_CMD_TRACE,0,DEBUG_TRACE_DEFAULT_MS,0);
    expect_limit("trace 1",DEBUG_CMD_TRACE,0,10,0);
    expect_limit("trace 4 10",DEBUG_CMD_TRACE,3,10,0);
    expect_limit("TRACE 4 250",DEBUG_CMD_TRACE,3,250,0);
    expect_limit("trace 2 1",DEBUG_CMD_TRACE,1,1,0);
    expect_limit("trace 3 1000 10000",DEBUG_CMD_TRACE,2,1000,10000);
    expect_limit("trace 3 100 0",DEBUG_CMD_TRACE,2,100,0);
    expect_limit("trace 1 50 20",DEBUG_CMD_TRACE,0,50,20);
    expect_limit("trace",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("trace 0",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("trace 5",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("trace 1 0",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("trace 1 1001",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("trace 1 100 10001",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("trace 1 100 -1",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("trace 1 fast",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("trace 1 100 10 x",DEBUG_CMD_BAD_ARGS,-1,0,0);
    assert(!debug_cmd_parse("help",NULL));
    puts("debug_cmd: all tests passed");
    return 0;
}
