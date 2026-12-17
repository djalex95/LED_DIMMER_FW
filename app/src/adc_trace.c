#include "adc_trace.h"
#include "rev061_math.h"

static enum { IDLE, ARMED, READY, LIVE, FAILED } mode;
static uint8_t source, session;
static uint16_t count, low, high;
static uint32_t last_ms, windows;
static struct { uint16_t us, value; } samples[512];

bool trace_pending(void) { return mode==ARMED; }
void trace_fail(void) { mode=FAILED; }

void trace_sample(const uint16_t raw[6], uint32_t us)
{
    if (mode!=ARMED && mode!=LIVE) return;
    uint16_t v=source<2 ? (uint16_t)(raw[source]*36300u/4095u) : rev061_current_ma(raw[source]);
    if (mode==ARMED) {
        if (count>=512 || us>UINT16_MAX) return;
        samples[count].us=(uint16_t)us;
        samples[count++].value=v;
    } else {
        if (!count || v<low) low=v;
        if (!count || v>high) high=v;
        if (count<UINT16_MAX) count++;
    }
}

void trace_finish(uint32_t ms)
{
    if (mode==ARMED) mode=READY;
    if (mode==LIVE) {
        last_ms=ms;
        if (++windows>=200) mode=IDLE;
    }
}

static void le16(uint8_t *p,uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }

ble_status trace_request(const uint8_t *a,size_t n,uint8_t *d,size_t *size)
{
    if (mode==FAILED) return BLE_IO_ERROR;
    if (n<2) return BLE_BAD_LENGTH;
    if (a[0]<=1) {
        if (n!=2) return BLE_BAD_LENGTH;
        if (a[1]>=6) return BLE_INVALID;
        if (*size<1) return BLE_TOO_LONG;
        source=a[1];
        mode=a[0] ? LIVE : ARMED;
        windows=count=0;
        d[0]=++session;
        *size=1;
        return BLE_OK;
    }
    if (a[1]!=session || mode==IDLE) return BLE_INVALID;
    if (a[0]==2) {
        if (n!=4) return BLE_BAD_LENGTH;
        if (mode==ARMED) return BLE_BUSY;
        unsigned offset=a[2]+256u*a[3];
        if (mode!=READY || offset>=count) return BLE_INVALID;
        if (*size<6) return BLE_TOO_LONG;
        size_t used=2;
        le16(d,count);
        for (unsigned i=offset;i<count && used+4<=*size;i++,used+=4) {
            le16(d+used,samples[i].us);
            le16(d+used+2,samples[i].value);
        }
        *size=used;
        return BLE_OK;
    }
    if (n!=2) return BLE_BAD_LENGTH;
    if (a[0]==4) { mode=IDLE; *size=0; return BLE_OK; }
    if (a[0]!=3 || mode!=LIVE) return BLE_INVALID;
    if (!count) return BLE_BUSY;
    if (*size<8) return BLE_TOO_LONG;
    le16(d,(uint16_t)last_ms);
    le16(d+2,(uint16_t)(last_ms>>16));
    le16(d+4,low);
    le16(d+6,high);
    windows=count=0;
    *size=8;
    return BLE_OK;
}
