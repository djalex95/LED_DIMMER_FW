/**
 * @file dimmer.c
 * @brief Channel state machine and push-button gestures (see dimmer.h).
 *
 * All state changes go through apply_level(), which calls the hardware callback
 * first and updates the state only when the hardware accepted the request.
 * Every persisted change increments dimmer::revision for the delayed save.
 */
#include "dimmer.h"
#include <string.h>
/** @brief Wrap-safe time difference in ms. */
static uint32_t elapsed(uint32_t now, uint32_t then) { return now - then; }
/* remember=false applies a level without making it the new LAST brightness (MAX start). */
/**
 * @brief Applies on/off and a level to one channel.
 * @param d        Instance.
 * @param i        Channel.
 * @param on       Requested state.
 * @param value    Level in 0.01 %, 0 = keep LAST (only allowed with on=false).
 * @param remember true: @p value becomes the new LAST brightness.
 * @param now      Current time in ms.
 * @return Result of validation or of the hardware callback.
 */
static dimmer_result apply_level(dimmer *d, unsigned i, bool on, uint16_t value, bool remember, uint32_t now) {
    if (!d || i >= DIMMER_CHANNELS || value > DIMMER_FULL_SCALE || ((value && value < DIMMER_MIN_LIGHT) || (on && !value))) return DIMMER_INVALID;
    dimmer_channel *c=&d->channels[i];
    if (on && c->faults) return DIMMER_LOCKED;
    /* On/off channel: ON is always 100 %; LAST stays for a later return to dimming. */
    if (on && c->on_off) { value=DIMMER_FULL_SCALE; remember=false; }
    uint16_t next=value ? value : c->brightness;
    bool last_changed=remember && next!=c->brightness;
    if (on==c->on && (!on || next==c->level) && !last_changed && !c->restore_pending) return DIMMER_OK;
    bool changed=(c->on || c->restore_pending)!=on || last_changed;
    dimmer_result result=d->apply ? d->apply(d->context,i,on,on ? next : 0u) : DIMMER_NOT_READY;
    if (result!=DIMMER_OK) {
        /* A failed OFF is never silent: latch it even if the adapter did not report IO_ERROR. */
        if(result==DIMMER_IO_ERROR || !on) dimmer_trip(d,i,DIMMER_FAULT_OUTPUT,now);
        return result;
    }
    c->on=on; c->restore_pending=false;
    if(remember) c->brightness=next;
    if(on) c->level=next;
    if(changed) { d->revision++; d->changed_at=now; }
    return DIMMER_OK;
}
/** @brief User level change: the applied level also becomes LAST. */
static dimmer_result set_internal(dimmer *d, unsigned i, bool on, uint16_t value, uint32_t now) {
    return apply_level(d,i,on,value,true,now);
}
/* A user command (button, CAN, later BLE) supersedes a pending automatic restore, even if it fails. */
/** @brief Drops a pending restore of channel @p i (counts as a persisted change). */
static void cancel_restore(dimmer *d, unsigned i, uint32_t now) {
    dimmer_channel *c=&d->channels[i];
    if(c->restore_pending) { c->restore_pending=false; d->revision++; d->changed_at=now; }
}
/** @brief Level change requested by a user (button, CAN, BLE); a failure cancels a pending restore. */
static dimmer_result user_set(dimmer *d, unsigned i, bool on, uint16_t value, uint32_t now) {
    /* Like a circuit breaker in two steps (Alex 14.12.2026): the first ON on a tripped channel only
     * clears the fault, the channel stays off and the answer is LOCKED; the next ON switches it on. */
    if(on && (value<DIMMER_MIN_LIGHT || value>DIMMER_FULL_SCALE)) { cancel_restore(d,i,now); return DIMMER_INVALID; }
    if(d && i<DIMMER_CHANNELS && on && d->channels[i].faults && !d->channels[i].on) {
        cancel_restore(d,i,now);
        dimmer_result r=dimmer_reset_fault(d,i);
        return r==DIMMER_OK ? DIMMER_LOCKED : r;
    }
    dimmer_result result=set_internal(d,i,on,value,now);
    if(result!=DIMMER_OK) cancel_restore(d,i,now);
    return result;
}
/* Public API: see dimmer.h. */
void dimmer_init(dimmer *d, dimmer_apply apply, void *context) {
    memset(d,0,sizeof *d); d->apply=apply; d->context=context;
    for (unsigned i=0;i<DIMMER_CHANNELS;i++) {
        d->channels[i].brightness=DIMMER_FULL_SCALE; d->channels[i].level=DIMMER_FULL_SCALE;
        d->channels[i].low_light=DIMMER_LOW_LIGHT;
        if (!apply || apply(context,i,false,0u)!=DIMMER_OK) d->channels[i].faults=DIMMER_FAULT_OUTPUT;
    }
}
dimmer_result dimmer_set(dimmer *d, unsigned i, bool on, uint16_t value, uint32_t now) {
    if (!d || i>=DIMMER_CHANNELS) return DIMMER_INVALID;
    dimmer_result result=user_set(d,i,on,value,now);
    if (result==DIMMER_OK) {
        dimmer_button *b=&d->buttons[i];
        b->pending_click=false; b->second=false;
        b->suppress=b->stable || b->raw;
    }
    return result;
}
void dimmer_trip(dimmer *d, unsigned i, uint32_t fault, uint32_t now) {
    if (!d || i>=DIMMER_CHANNELS || !fault) return;
    dimmer_channel *c=&d->channels[i];
    d->fault_epoch[i]++;
    c->faults|=fault;
    /* Always issue OFF, even when the last commanded state was already off. */
    if (!d->apply || d->apply(d->context,i,false,0u)!=DIMMER_OK) c->faults|=DIMMER_FAULT_OUTPUT;
    if(c->on || c->restore_pending) { c->on=false; c->restore_pending=false; d->revision++; d->changed_at=now; }
    d->buttons[i].pending_click=false;
    d->buttons[i].suppress=true;
}
dimmer_result dimmer_reset_fault(dimmer *d, unsigned i) {
    if(!d || i>=DIMMER_CHANNELS) return DIMMER_INVALID;
    if(d->channels[i].on) return DIMMER_INVALID;
    dimmer_result result=d->apply ? d->apply(d->context,i,false,0u) : DIMMER_NOT_READY;
    if(result==DIMMER_OK && d->channels[i].faults && d->ack_fault) result=d->ack_fault(d->context,i);
    if(result==DIMMER_OK && d->channels[i].faults) { d->fault_epoch[i]++; d->channels[i].faults=0; }
    return result; /* Clearing never switches a channel on. */
}
/*
 * Gesture evaluation per button:
 * - debounce raw input for DIMMER_DEBOUNCE_MS,
 * - short click: toggle with LAST, executed only after DIMMER_DOUBLE_MS without a second click,
 * - second click within DIMMER_DOUBLE_MS: 100 % (switches on if needed),
 * - hold >= DIMMER_HOLD_MS from OFF: switch on with the low-light level,
 * - hold while ON: ramp between DIMMER_MIN_LIGHT and 100 % in DIMMER_RAMP_MS;
 *   the direction alternates with every new hold (next_down).
 * suppress blocks the rest of a press that was already handled (e.g. by a CAN command or a trip).
 */
void dimmer_buttons_poll(dimmer *d, uint8_t mask, uint32_t now) {
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        dimmer_button *b=&d->buttons[i]; dimmer_channel *c=&d->channels[i];
        bool raw=(mask & (1u<<i))!=0;
        if(raw!=b->raw) { b->raw=raw; b->raw_since=now; }
        if(b->pending_click && !b->stable && elapsed(now,b->released_at)>=DIMMER_DOUBLE_MS &&
           (!b->raw || elapsed(b->raw_since,b->released_at)>DIMMER_DOUBLE_MS)) {
            b->pending_click=false;
            (void)user_set(d,i,!c->on,c->brightness,now);
        }
        if(b->raw!=b->stable && elapsed(now,b->raw_since)>=DIMMER_DEBOUNCE_MS) {
            b->stable=b->raw;
            if(b->stable) {
                b->second=b->pending_click && elapsed(b->raw_since,b->released_at)<=DIMMER_DOUBLE_MS;
                b->pending_click=false; b->pressed_at=now; b->held=false; b->started_on=c->on;
                /* On/off channel: every press toggles at once; hold and double click do the same. */
                if(c->on_off) { b->second=false; b->suppress=true; (void)user_set(d,i,!c->on,c->brightness,now); }
            } else {
                if(!b->suppress && !b->held) {
                    if(b->second) (void)user_set(d,i,true,DIMMER_FULL_SCALE,now);
                    else { b->pending_click=true; b->released_at=now; }
                }
                b->second=false; b->held=false; b->suppress=false;
            }
        }
        /* Suppression only covers the press in progress; never carry it into a later gesture. */
        if(!b->raw && !b->stable) b->suppress=false;
        if(b->pending_click && !b->raw && !b->stable && elapsed(now,b->released_at)>=DIMMER_DOUBLE_MS) {
            b->pending_click=false;
            (void)user_set(d,i,!c->on,c->brightness,now);
        }
        if(!b->stable || b->suppress || c->faults) continue;
        if(!b->held && elapsed(now,b->pressed_at)>=DIMMER_HOLD_MS) {
            b->held=true; b->pending_click=false; b->second=false;
            if(!b->started_on) (void)user_set(d,i,true,c->low_light,now);
            else {
                b->ramp_at=now; b->ramp_start=c->level;
                b->ramp_down=c->level>=DIMMER_FULL_SCALE || (c->level>DIMMER_MIN_LIGHT && c->next_down);
                c->next_down=!b->ramp_down;
            }
        }
        if(b->held && b->started_on) {
            uint32_t dt=elapsed(now,b->ramp_at);
            if(dt>DIMMER_RAMP_MS) dt=DIMMER_RAMP_MS;
            uint32_t step=dt*(DIMMER_FULL_SCALE-DIMMER_MIN_LIGHT)/DIMMER_RAMP_MS;
            uint16_t value;
            if(b->ramp_down) value=step>=(uint32_t)(b->ramp_start-DIMMER_MIN_LIGHT) ? DIMMER_MIN_LIGHT : (uint16_t)(b->ramp_start-step);
            else value=step>=(uint32_t)(DIMMER_FULL_SCALE-b->ramp_start) ? DIMMER_FULL_SCALE : (uint16_t)(b->ramp_start+step);
            (void)user_set(d,i,true,value,now);
        }
    }
}
bool dimmer_save_due(const dimmer *d, uint32_t now) {
    return d->revision!=d->saved_revision && elapsed(now,d->changed_at)>=DIMMER_SAVE_DELAY_MS;
}
void dimmer_get_snapshot(const dimmer *d, dimmer_snapshot *s) {
    s->revision=d->revision;
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        s->channels[i].on=d->channels[i].on || d->channels[i].restore_pending;
        s->channels[i].brightness=d->channels[i].brightness;
        s->channels[i].low_light=d->channels[i].low_light;
    }
}
void dimmer_saved(dimmer *d, uint32_t revision) {
    /* Only the current snapshot can clear dirty state; stale ACKs are harmless. */
    if(revision==d->revision) d->saved_revision=revision;
}

/* Startup restore: validate everything first, then take over (atomic). */
bool dimmer_restore(dimmer *d,const dimmer_snapshot *s) {
    if(!d || !s)return false;
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        if(d->channels[i].on || s->channels[i].brightness<DIMMER_MIN_LIGHT || s->channels[i].brightness>DIMMER_FULL_SCALE ||
           s->channels[i].low_light<DIMMER_MIN_LIGHT || s->channels[i].low_light>DIMMER_FULL_SCALE)return false;
    }
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        d->channels[i].brightness=s->channels[i].brightness;d->channels[i].low_light=s->channels[i].low_light;
        d->channels[i].restore_pending=s->channels[i].on;
        d->channels[i].level=s->channels[i].brightness;
    }
    d->revision=0;d->saved_revision=0;return true;
}
void dimmer_restore_try(dimmer *d,uint32_t now) {
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        dimmer_channel *c=&d->channels[i];
        if(c->restore_pending && !c->faults)(void)apply_level(d,i,true,c->brightness,false,now);
    }
}
dimmer_result dimmer_set_on_off(dimmer *d, unsigned i, bool on_off, uint32_t now) {
    if(!d || i>=DIMMER_CHANNELS) return DIMMER_INVALID;
    dimmer_channel *c=&d->channels[i];
    if(c->on_off==on_off) return DIMMER_OK;
    c->on_off=on_off;
    dimmer_button *b=&d->buttons[i]; b->pending_click=false; b->second=false; b->suppress=b->stable || b->raw;
    /* An ON channel follows at once: 100 % or back to LAST. */
    return c->on ? apply_level(d,i,true,on_off ? DIMMER_FULL_SCALE : c->brightness,false,now) : DIMMER_OK;
}
dimmer_result dimmer_configure(dimmer *d,unsigned i,uint16_t low,uint32_t now) {
    if(!d || i>=DIMMER_CHANNELS || low<DIMMER_MIN_LIGHT || low>DIMMER_FULL_SCALE)return DIMMER_INVALID;
    dimmer_channel *c=&d->channels[i];
    /* Unchanged per-channel values may accompany unrelated legacy config writes. */
    if(c->low_light!=low){
        for(unsigned j=0;j<DIMMER_CHANNELS;j++)d->channels[j].low_light=low;
        d->revision++;d->changed_at=now;
    }
    return DIMMER_OK;
}
