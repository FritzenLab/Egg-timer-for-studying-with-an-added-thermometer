// reference: https://microcontroladores-c.blogspot.com/2014/09/como-usar-o-timer-e-o-comparador-de.html
// this made the interrupt work: https://stackoverflow.com/questions/73883808/pic16f877a-timer1-interrupt-time-is-not-as-expected
// some ideas aboout analog here: https://forum.microchip.com/s/topic/a5CV40000001m0zMAA/t397074

// ADC values for buttons measured in 05/03/2026:
// Start button: 2,64V, Stop button: 1,69V
// For 8bit that means Start= 134, Stop= 86 (out of 255 or 2^8)

#define _XTAL_FREQ 4000000
#include <xc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#define LED GP5
#define BUZZER GP2
#define THERMISTOR AN3 // GP4

// Tick = 256 counts * 4 (prescaler 1:4) * 1 us = 1.024 ms (4 MHz internal clock)
// Timer0 chapter: https://ww1.microchip.com/downloads/en/DeviceDoc/41190G.pdf
#define QTY_PER_MIN 456   //this is trimmed chip by chip
// How to trim it: starting with 456 above, start a 15 minutes timer;
// when the buzzer goes ON and LED off (end of timing) keep note of the actual time passed;
// then do 456 * 900 / actual tracked time (e.g 15min10sec = 910),
// so 456 * 900 / 910 = ~451. So 451 is your new QTY_PER_MIN above.

// Idle time allowed between clicks before the count is accepted.
// Window = (CLICK_IDLE_STEPS + 1) steps of 300 ticks each. On this chip a step is ~270 ms
// (tick ~0.9 ms, see QTY_PER_MIN), so 10 -> ~3.0 s. It would be 0.3 s per step on a true 4 MHz clock.
#define CLICK_IDLE_STEPS 9 // this is how long it waits after the last button press

#pragma config FOSC = INTRCIO
#pragma config WDTE = ON
#pragma config PWRTE = OFF
#pragma config MCLRE = OFF
#pragma config BOREN = OFF
#pragma config CP = OFF
#pragma config CPD = OFF

// Global variables for timer and state management

// XC8 packs eight __bit objects into one byte. They can't have an initializer,
// but they are cleared to 0 at startup.
// https://onlinedocs.microchip.com/oxy/GUID-BB433107-FD4E-4D28-BB58-9D4A58955B1A-en-US-9/GUID-1D1337FF-1B2E-4E4A-BDF3-31254932C478.html
volatile __bit start;
volatile __bit canstartblinking;
volatile __bit starttimer;
volatile __bit finalbuzzer;
volatile __bit buzzeron;
volatile __bit processstarted;
volatile __bit dothemagicofreset;
__bit enterbuttontimercounter;
__bit last_adc_state;

// 1 byte each
volatile unsigned char ledtimer = 0;   // only needs to reach 200
volatile unsigned char adtimer = 0;    // only needs to reach 20
volatile unsigned char processbuttonclicks = 0;
volatile unsigned char buttonclicks = 0;
volatile unsigned char buttontimercounter = 0;
volatile unsigned char timecontrol = 0;
volatile unsigned char longtimecounter = 0;
unsigned char adc_value = 0;
unsigned char currentadc = 0;
unsigned char secondadc = 0;
unsigned char thirdadc = 0;

// These need 2 bytes
volatile int buttonstimer = 0;
volatile int counttime = 0;
volatile int finalquantity = 2000;
volatile int finalbuzzercounter = 0;

// Thermometer times, in steps of ~100 ms
#define TEMP_STEP_TICKS 111  // ~100 ms with your trim (461 * 144 / 60 = 1106 ticks/s)
#define FLASH_ON       3     // 300 ms
#define FLASH_OFF      3     // 300 ms
#define ZERO_ON       10     // digit 0 = one long 1 s flash
#define DIGIT_GAP      6     // 600 ms between tens and units
#define CYCLE_GAP     10     // 1 s between cycles
#define SAMPLE_STEPS 100     // new NTC reading every 10 s

volatile unsigned char temptick = 0;  // already there, leave it as is
// XC8 single-bit type:
// https://onlinedocs.microchip.com/oxy/GUID-BB433107-FD4E-4D28-BB58-9D4A58955B1A-en-US-9/GUID-1D1337FF-1B2E-4E4A-BDF3-31254932C478.html
volatile __bit templed;               // replaces: volatile unsigned char templed = 0;

// AN0 buttons, returned as 8 bits
// ADFM = 1: ADRESH holds bits 9-8 and ADRESL bits 7-0 (datasheet section 7)
// https://ww1.microchip.com/downloads/en/DeviceDoc/41190G.pdf
unsigned char Read_Adc(void) {
    ADCON0bits.CHS = 0;       // Explicitly select AN0
    __delay_us(20);           // Acquisition time after selecting AN0

    ADCON0bits.GO_nDONE = 1;  // Start conversion
    while (ADCON0bits.GO_nDONE);

    return (unsigned char)((ADRESH << 6) | (ADRESL >> 2));
}   

// 5V--NTC--AN3--10k--GND, NTC 10k, beta 3940
// NTC_FIRST = ADC count at 0.5 C; each entry = increase for the next degree
// Beta equation: https://en.wikipedia.org/wiki/Thermistor#B_or_%CE%B2_parameter_equation
#define NTC_FIRST 240
// const data stays in flash, not RAM (XC8 User's Guide, "Objects in Program Space")
// https://www.microchip.com/content/dam/mchp/documents/DEV/ProductDocuments/UserGuides/50002737D.pdf
static const uint8_t ntc_step[50] = {
    10,10,10,10,11,10,11,11,11,11,
    11,12,11,11,12,12,11,12,11,12,
    11,12,11,12,11,11,12,11,11,10,
    11,11,10,10,11,10, 9,10,10, 9,
     9, 9, 9, 8, 9, 8, 8, 8, 8, 7
};

static uint8_t Read_Temp(void) {
    uint16_t sum = 0;
    uint16_t threshold = NTC_FIRST;
    uint8_t i;

    // Channel select, acquisition time and GO/DONE: datasheet section 7
    // https://ww1.microchip.com/downloads/en/DeviceDoc/41190G.pdf
    ADCON0bits.CHS = 3;              // AN3 (GP4)
    for (i = 0; i < 4; i++) {        // average of 4, under 1 ms in total
        __delay_us(20);              // acquisition time
        ADCON0bits.GO_nDONE = 1;
        while (ADCON0bits.GO_nDONE);
        sum += ((uint16_t)ADRESH << 8) | ADRESL;
    }
    sum >>= 2;

    for (i = 0; i < sizeof(ntc_step); i++) {
        if (sum < threshold) break;
        threshold += ntc_step[i];
    }
    return i;                        // degrees C, 0 to 50
}

static void Temp_Step(void) {        // called every ~100 ms
    static uint8_t temperature = 0;
    static uint8_t sample_wait = 0;  // 0 = read now
    static uint8_t wait = 0;         // steps left in the current on/off period
    static uint8_t flashes = 0;      // flashes left in the current digit
    static uint8_t units = 0;
    static uint8_t on_units = 1;     // starts at 1 so the tens are shown first

    if (sample_wait == 0) {
        temperature = Read_Temp();
        sample_wait = SAMPLE_STEPS;
    }
    sample_wait--;

    if (wait != 0 && --wait != 0) return;

    if (templed) {                   // a flash just ended
        templed = 0;
        if (flashes != 0) flashes--;
        if (flashes != 0)  wait = FLASH_OFF;
        else if (on_units) wait = CYCLE_GAP;
        else               wait = DIGIT_GAP;
    } else {                         // a pause just ended
        if (flashes == 0) {          // load the next digit
            on_units ^= 1;
            if (on_units) {
                flashes = units;
            } else {
                units = temperature; // latched once per cycle
                while (units >= 10) { units -= 10; flashes++; }
            }
        }
        wait = flashes ? FLASH_ON : ZERO_ON;
        templed = 1;
    }
}
// Interrupt Service Routine (ISR)
void __interrupt() ISR() {
    if (T0IF) {

        ledtimer++;
        buttonstimer++;
        adtimer++;
        temptick++;

        if (starttimer == 1) {
            counttime++;
            if ((finalquantity - counttime) < 1) {
                counttime = 0;
                longtimecounter++;
                if (longtimecounter >= 144) {
                    finalquantity = 0;
                    starttimer = 0;
                    if (processstarted == 1) {
                        finalbuzzer = 1;
                        processstarted = 0;
                    }
                }
            }
        }

        if (finalbuzzer == 1) {
            finalbuzzercounter++;
            canstartblinking = 0;
            if (finalbuzzercounter <= 1000) {
                buzzeron = 1;
            } else {
                buzzeron = 0;
                processbuttonclicks = 0;
                processstarted = 0;
                finalbuzzercounter = 0;
                finalbuzzer = 0;
                while (1);
            }
        }

        if (ledtimer >= 200 && processbuttonclicks > 0 && canstartblinking == 1) {
            processbuttonclicks--;
            ledtimer = 0;
            // odd = ON, even = OFF ? guarantees sequence always ends on OFF
            if (processbuttonclicks % 2 == 0) {
                start = 0;
                buzzeron = 0;
            } else {
                start = 1;
                buzzeron = 1;
            }
        } else if (processbuttonclicks <= 0 && canstartblinking == 1) {
            // ensure outputs are off before starting timer
            start = 0;
            buzzeron = 0;
            if      (timecontrol == 4) finalquantity = 60 * QTY_PER_MIN; // 60 min = 27,660
            else if (timecontrol == 3) finalquantity = 45 * QTY_PER_MIN; // 45 min = 20,745
            else if (timecontrol == 2) finalquantity = 30 * QTY_PER_MIN; // 30 min = 13,830
            else if (timecontrol == 1) finalquantity = 15 * QTY_PER_MIN; // 15 min = 6,915
            else                       finalquantity = 0;

            if (starttimer == 0 && finalbuzzer == 0) {
                starttimer = 1;
                canstartblinking = 0;
            }
        }

        if ((start == 1 && starttimer == 0) ||
            (starttimer == 1 && finalquantity != 0) || buzzeron == 1) {
            LED = 1;
            if (buzzeron == 1) {
                BUZZER = 1;
            } else {
                BUZZER = 0;
            }
        } else {
            LED = templed;
            BUZZER = 0;
        }

        T0IF = 0;
        // TMR0 = 6;
    }
}

void main(void) {

    CMCON = 0x07;

    ANSEL = 0b00101001;  // AN0 + AN3 enabled, Fosc/32
    ADCON0 = 0b10000001; // Right justified, AN0 selected; ADC enabled

    WPU = 0x00;
    TMR0 = 0;

    // Factory calibration
    OSCCAL = 0x80;

    OPTION_REG = 0x81;
    INTCON = 0xE0;
    TRISIO = 0b00010011; // GP0, GP1 and GP4 inputs

    for (;;) {
        CLRWDT();

        // AN0 is the only channel sampled at present.
        // The existing sampling cadence is preserved: every 20 Timer0 ticks.
        if (adtimer >= 20) {
            adtimer = 0;
            thirdadc = secondadc;
            secondadc = currentadc;
            currentadc = Read_Adc();

            // FIX: proper median of 3
            // https://en.wikipedia.org/wiki/Median_filter
            if ((currentadc >= secondadc && currentadc <= thirdadc) ||
                (currentadc >= thirdadc && currentadc <= secondadc))
                adc_value = currentadc;
            else if ((secondadc >= currentadc && secondadc <= thirdadc) ||
                     (secondadc >= thirdadc && secondadc <= currentadc))
                adc_value = secondadc;
            else
                adc_value = thirdadc;

            // --- button edge detection at 20ms resolution ---
            // only count on low->high transition, not while held
            int current_adc_state = (adc_value > 17) ? 1 : 0;

            // stop button range (adjust to your measured voltage)
            if (adc_value > 5 && adc_value <= 25) {
                dothemagicofreset = 1;
            }

            if (current_adc_state == 1 && last_adc_state == 0) {
                // start button range
                if (canstartblinking == 0 && starttimer == 0 && adc_value > 25) {
                    buttonclicks++;
                    processstarted = 1;

                    // only set window on first click, never reset it mid-sequence
                    if (buttonclicks == 1) {
                        enterbuttontimercounter = 1;
                        buttonstimer = 0;
                    }
                    if (buttonclicks > 4) buttonclicks = 4;
                }
            }
            last_adc_state = current_adc_state;
        }

        if (buttonstimer >= 300) {
            buttonstimer = 0;

            // --- multi-click window: 20 * 300ms = 6 seconds ---
            if (enterbuttontimercounter == 1) {
                buttontimercounter++;

                // --- multi-click window: ends CLICK_IDLE_STEPS+1 steps after the LAST click,
                // or at the next step check once the 4th click is in (4 is the maximum) ---
                if (buttontimercounter > CLICK_IDLE_STEPS || buttonclicks >= 4) {
                    enterbuttontimercounter = 0;
                    buttontimercounter = 0;
                    processbuttonclicks = 2 * buttonclicks;
                    timecontrol = buttonclicks;
                    buttonclicks = 0;
                    ledtimer = 200; // new line, explained below
                    canstartblinking = 1;
                }
            }
        }
        
        // Thermometer only while the egg timer is untouched. A Start press sets
        // processstarted just above, so AN3 reading stops right away.
        if (processstarted == 0 && finalbuzzer == 0) {
            if (temptick >= TEMP_STEP_TICKS) {
                temptick = 0;
                Temp_Step();
            }
        } else {
            templed = 0;
        }
        
        if (dothemagicofreset == 1) {
            // all we do here is lock the microcontroller in a while(1)
            // loop, so the watchdog quickly resets it.
            while (1);
        }
    }
}
