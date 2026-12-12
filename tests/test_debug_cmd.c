/**
 * @file test_debug_cmd.c
 * @brief Host tests for the debug UART command parser (debug_cmd.c).
 */
#include "debug_cmd.h"
#include <assert.h>
#include <stdio.h>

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

int main(void) {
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
    expect("BLE On",DEBUG_CMD_BLE,-1,DEBUG_BLE_ON);
    expect("ble off",DEBUG_CMD_BLE,-1,DEBUG_BLE_OFF);
    expect("ble state",DEBUG_CMD_BLE,-1,DEBUG_BLE_STATE);
    expect("ble 1",DEBUG_CMD_BAD_ARGS,-1,0);
    expect("ble on now",DEBUG_CMD_BAD_ARGS,-1,0);
    /* load */
    expect_limit("load 1 50",DEBUG_CMD_LOAD,0,50,DEBUG_LOAD_DEFAULT_MA);
    expect_limit("load 4 0",DEBUG_CMD_LOAD,3,0,DEBUG_LOAD_DEFAULT_MA);
    expect_limit("load 2 100 500",DEBUG_CMD_LOAD,1,100,500);
    expect_limit("load 2 100 6000",DEBUG_CMD_LOAD,1,100,6000);
    expect_limit("load off",DEBUG_CMD_LOAD,-1,0,0);
    expect_limit("load 2 100 6001",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("load 2 100 99",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("load 2 101",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("load 5 50",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("load 1",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("load 1 off",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("load 1 50 1000 x",DEBUG_CMD_BAD_ARGS,-1,0,0);
    expect_limit("pwm 1 50",DEBUG_CMD_PWM,0,50,0);
    assert(!debug_cmd_parse("help",NULL));
    puts("debug_cmd: all tests passed");
    return 0;
}
