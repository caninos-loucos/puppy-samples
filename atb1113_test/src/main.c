#include "atb1113.h"
#include "atb_tests.h"
#include "atb_adc_tests.h"
#include "atb_b6.h"
#include "atb_val001_int.h"
#include "atb_central_test.h"
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

static void reset_atb1113(void)
{
    int rc = atb_hw_reset();
    if (rc) {
        printk("Reset fisico do ATB1113 falhou: %d\n", rc);
        return;
    }

    /* The UART client survives the hardware reset. Clear its parser, pending
     * jobs, BLE sessions, and cached service state before issuing new traffic. */
    for (unsigned int attempt = 0; attempt < 5; ++attempt) {
        rc = atb_confirm_reset();
        if (rc != -EBUSY) {
            break;
        }
        k_msleep(100);
    }
    if (rc) {
        printk("ATB reset pulsed, mas a invalidacao do estado local falhou: %d\n", rc);
        return;
    }

    /* atb_init() is idempotent; this confirms the existing client remains
     * initialized without replacing its UART workers or sequence counters. */
    rc = atb_init();
    if (rc) {
        printk("ATB client nao permaneceu inicializado: %d\n", rc);
        return;
    }

    static const uint8_t ping[] = {0, 0x7e, 0x7d, 0xff};
    for (unsigned int attempt = 0; attempt < 10; ++attempt) {
        struct atb_result result;
        rc = atb_ping(ping, sizeof(ping), &result);
        if (rc == 0) {
            printk("Reset fisico concluido; ATB1113 respondeu ao PING (seq=%u, RTT=%u ms).\n",
                   result.sequence, result.rtt_ms);
            return;
        }
        k_msleep(250);
    }
    printk("ATB1113 nao respondeu ao PING apos o reset: rc=%d\n", rc);
}

static int atb_boot(void)
{
/*
    int rc = atb_hw_reset();
    if (rc) { return rc; }*/
    int rc = atb_init();
    if (rc) { return rc; }

    static const uint8_t ping[] = {0, 0x7e, 0x7d, 0xff};
    for (unsigned int attempt = 0; attempt < 10; ++attempt) {
        rc = atb_ping(ping, sizeof(ping), NULL);
        if (rc == 0) { return 0; }
        k_msleep(250);
    }
    return rc;
}

int main(void)
{
    printk("\nPuppy <-> ATB1113: console UART0; binario UART1, 115200 8N1\n");
    int rc = atb_boot();
    if (rc) {
        printk("FALHA reset/inicializacao ATB1113: %d; nenhum teste iniciado.\n", rc);
        return rc;
    }
    for (;;) {
        printk("\n=== Puppy <-> ATB1113 ===\n"
            " 1 PING                 2 GET_INFO\n"
            " 3 GET_CAPS             4 GET_DIAG (0..4)\n"
            " 5 PING continuo        6 BLE_STATE\n"
            " 7 ADV_START            8 ADV_STOP\n"
            " 9 BLE_SEND            10 BLE_DISCONNECT\n"
            "11 Monitorar eventos   12 BLE TX continuo\n"
            "13 Payload binario     14 Frames invalidos / recuperacao\n"
            "15 PING + eventos BLE  16 Estatisticas locais\n"
            "17 BLE_SEND sessao antiga (rejeicao esperada)\n"
            "18 Vazao Puppy -> celular (peer de teste)\n"
            "19 Vazao celular -> Puppy (peer de teste)\n"
            "20 PM_WAKE             21 PM_SLEEP\n"
            "22 PM_GET_STATE        23 Ciclos wake/sleep\n"
            "24 PING + rejeicao BLE enquanto dormente\n"
            "25 ADC_CAPS            26 ADC_GET_CONFIG\n"
            "27 ADC_CONFIG          28 ADC_START\n"
            "29 ADC_STOP            30 ADC_READ\n"
            "31 ADC_SCAN            32 ADC_CANCEL\n"
            "33 ADC_GET_STATUS       34 VAL-002 Reset unilateral\n"
            "35 B3 BLE Puppy -> PC (throughput)\n"
            "36 B4 BLE PC -> Puppy (throughput)\n"
            "37 VAL-005/B6 ADC -> Puppy -> BLE -> PC\n"
            "38 VAL-007 Concorrencia UART/BLE/ADC\n"
            "39 VAL001-E-INT UART/BLE disconnect\n"
            "40 BLE_GET_MODE        41 modo Peripheral\n"
            "42 modo Central (legacy)\n"
            "43 BLE Central / GATT Client (API publica)\n"
            "44 Reset fisico ATB1113\n"
            " 0 Reexibir menu; q interrompe testes continuos\n");
        uint32_t choice = atb_prompt_number("Teste", 0, 44);
        if (choice) {
            if (choice==43) { atb_central_test_run(); }
            else if (choice==44) { reset_atb1113(); }
            else if (choice>=25 && choice<=33) { atb_adc_test_run(choice); }
            else if (choice==38) { atb_val007_run(); }
            else { atb_test_run(choice); }
        }
    }
}
