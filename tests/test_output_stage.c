/* Drive the production output task with a 1 kHz timer and 20 us ADC scans.
 * The fake models digital timing and ideal samples only, not BTS transients. */
#include "output_stage.h"
#include "adc_trace.h"

#include "dimmer_runtime.h"
#include "task.h"
#include "stm32c5xx.h"
#include "mx_adc1.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

GPIO_TypeDef ports[4];
fake_timer timer;
struct fake_cycles cycles;
hal_adc_handle_t fake_adc;
void TIM8_UPD_IRQHandler(void);
static void (*worker)(void *);
static unsigned cycle, rank;
static uint32_t ticks, faults[4];
static uint16_t peak=2000;
static bool restart_in_scan, adc_failure;

static void sync_ports(void) {
    for(unsigned i=0;i<4;i++) {
        uint32_t w=ports[i].BSRR;
        ports[i].ODR=(ports[i].ODR & ~(w>>16))|(w&65535u);
        ports[i].BSRR=0;
    }
}
void *xTaskCreateStatic(void (*fn)(void *),const char *name,size_t n,void *arg,unsigned prio,
                        StackType_t *stack,StaticTask_t *tcb) {
    (void)name; (void)n; (void)arg; (void)prio; (void)stack;
    worker=fn;
    return tcb;
}
uint32_t xTaskGetTickCount(void) { return ticks; }
void dimmer_runtime_trip(unsigned ch,uint32_t reason) {
    sync_ports();
    assert(!(GPIOB->ODR & (1u<<(8u-ch))));
    faults[ch]|=reason;
}
static void set(unsigned ch,uint16_t level) {
    assert(output_stage_apply(NULL,ch,level!=0,level)==DIMMER_OK);
    sync_ports();
}
static output_current current(unsigned ch) {
    output_current v;
    output_stage_current(ch,&v);
    return v;
}
int HAL_ADC_REG_StartConv(hal_adc_handle_t *adc) {
    sync_ports();
    if(adc_failure) return -1;
    adc->ISR=0; rank=0;
    return HAL_OK;
}
uint16_t HAL_ADC_REG_ReadConversionData(hal_adc_handle_t *adc) {
    (void)adc;
    cycles.CYCCNT+=720u;
    timer.CNT+=240u;
    if(timer.CNT>timer.ARR) {
        timer.CNT-=timer.ARR+1u;
        TIM8_UPD_IRQHandler();
        sync_ports();
    }
    if(restart_in_scan && (GPIOB->ODR&(1u<<9)) && timer.CNT>46000u) {
        restart_in_scan=false;
        set(0,0); set(0,500);
    }
    if(rank==1) { rank++; return 1354; }
    if(rank++!=OUTPUT_AIN_IS_A || !(GPIOB->ODR&(1u<<9))) return 0;
    if(GPIOD->ODR&(1u<<2)) return timer.CNT>=timer.CCR1 ? peak : 0;
    return timer.CNT>=timer.CCR2 ? 1000 : 0;
}
void xTaskDelayUntil(TickType_t *wake,uint32_t interval) {
    sync_ports();
    *wake+=interval;
    ticks=*wake;
    static bool idle_started;
    static uint8_t idle_id;
    if(!idle_started) {
        uint8_t q[]={0,0}; size_t size=1;
        assert(trace_request(q,2,&idle_id,&size)==BLE_OK);
        idle_started=true;
        return;
    }
    if(!cycle) {
        uint8_t q[]={2,idle_id,0,0}, d[10]; size_t size=sizeof d;
        assert(!(timer.CR1&TIM_CR1_CEN));
        assert(trace_request(q,4,d,&size)==BLE_OK && size==10);
        assert(d[0]==50 && d[2]==20 && d[6]==40);
        set(0,500); set(1,10000);
    }
    cycle++;
    static uint8_t id;
    if(cycle==1) {
        uint8_t q[]={0,1}; size_t size=1;
        assert(trace_request(q,2,&id,&size)==BLE_OK);
    }
    if(cycle==2) {
        uint8_t q[]={2,id,0,0}, d[10]; size_t size=sizeof d;
        assert(trace_request(q,4,d,&size)==BLE_OK && size==10);
        assert(d[0]==50 && d[2]==20 && d[6]==40 && d[4]+256*d[5]==1354*36300/4095);
    }
    if(cycle==3) {
        output_current a=current(0), b=current(1);
        assert(a.valid && a.mean_ma>100 && a.mean_ma<230 && a.peak_ma>3200);
        assert(b.valid && b.mean_ma>1600 && b.mean_ma<1700);
        set(0,0); assert(current(0).valid && !current(0).mean_ma);
        set(0,500); assert(!current(0).valid);
        restart_in_scan=true;
    }
    if(cycle==4) assert(!restart_in_scan && !current(0).valid);
    if(cycle==8) {
        assert(current(0).valid && !faults[0]);
        set(0,100); /* 10 us: no scan after the pulse delay */
    }
    if(cycle==10) assert(!current(0).valid && !faults[0]);
    if(cycle==14) {
        assert(!faults[0] && !faults[1] && !current(0).valid && current(1).valid);
        assert(GPIOB->ODR & (1u<<8));
        set(0,500); /* supervision resumes without a reset */
        peak=3300; /* over 5 A, below the saturation threshold */
    }
    if(cycle==24) {
        assert(faults[0]==DIMMER_FAULT_OVERCURRENT && !faults[1]);
        /* 5% CIE must stay on despite the missing pulse sample. */
        faults[0]=0; peak=2000;
        set(0,0); output_stage_set_linear(2); set(0,DIMMER_LOW_LIGHT);
        assert(timer.ARR+1u-timer.CCR1==266u);
    }
    if(cycle==70) {
        assert(!faults[0] && !faults[1] && !current(0).valid && current(1).valid);
        assert((GPIOB->ODR & (1u<<8)) && timer.ARR+1u-timer.CCR1==266u);
        set(0,10000);
    }
    if(cycle==74) {
        assert(current(0).valid && !faults[0]);
        peak=4000; /* IS saturation */
    }
    if(cycle==78) {
        assert(faults[0]==(DIMMER_FAULT_DRIVER|DIMMER_FAULT_OVERCURRENT) && !faults[1]);
        faults[0]=0; peak=2000;
        set(0,0); set(0,DIMMER_LOW_LIGHT);
    }
    if(cycle==84) adc_failure=true;
    if(cycle==85) {
        assert(faults[0]==DIMMER_FAULT_DRIVER && faults[1]==DIMMER_FAULT_DRIVER);
        puts("PASS: TIM8 sampling, interleaved bursts, restart, missing scans and peak trip");
        exit(0);
    }
}
int main(void) {
    assert(output_stage_start() && worker);
    assert(timer.ARR==47999u && timer.PSC==2);
    output_stage_set_linear(3);
    assert(output_stage_release(0) && output_stage_release(1));
    /* First record VIN with all outputs off and TIM8 stopped. */
    worker(NULL);
    return 1;
}
