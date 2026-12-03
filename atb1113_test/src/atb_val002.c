#include "atb1113.h"
#include "atb_tests.h"
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <errno.h>
#include <string.h>
#include "atb_diag_names.h"

static const uint8_t recovery_ping[] = {0, 0x7e, 0x7d, 0xff};

static bool result_ok(const char *label, int rc, const struct atb_result *r)
{
    printk("%s rc=%d sent=%u type=0x%02x seq=%u status=%u generation=%u RTT=%u ms\n",
        label, rc, r ? r->sent : 0, r ? r->type : 0, r ? r->sequence : 0,
        r ? r->status : 0, r ? r->generation : 0, r ? r->rtt_ms : 0);
    return rc == 0;
}

static bool probe_protocol(const char *phase)
{
    struct atb_result r;
    struct atb_caps caps;
    char info[256];
    bool ok = true;
    printk("\n--- VAL-002 %s: PING / GET_INFO / GET_CAPS ---\n", phase);
    int rc = atb_ping(recovery_ping, sizeof(recovery_ping), &r);
    ok &= result_ok("PING", rc, &r) && r.length == sizeof(recovery_ping) &&
          !memcmp(r.data, recovery_ping, sizeof(recovery_ping));
    if (rc == 0 && r.length != sizeof(recovery_ping)) {
        printk("PING inválido: comprimento de eco inesperado (%u)\n", r.length);
    }
    rc = atb_get_info(info, sizeof(info), &r);
    ok &= result_ok("GET_INFO", rc, &r);
    if (rc == 0) { printk("firmware=%s\n", info); }
    rc = atb_get_caps(&caps, &r);
    ok &= result_ok("GET_CAPS", rc, &r);
    if (rc == 0) { printk("caps=0x%08x max_payload=%u\n", caps.bits, caps.max_payload); }
    return ok;
}

static bool print_diag(uint8_t page, const char *phase, uint32_t *uptime,
                       uint32_t *build_id)
{
    struct atb_result r;
    struct atb_diag diag;
    int rc = atb_get_diag(page, &diag, &r);
    if (result_ok(page ? "GET_DIAG page 1" : "GET_DIAG page 0", rc, &r)) {
        printk("--- VAL-002 %s diagnostics page=%u ---\n", phase, page);
        for (unsigned i = 0; i < diag.count; ++i) {
            const char *name = diag_names[page][i];
            printk("%s=%u\n", name, diag.values[i]);
            if (uptime && !strcmp(name, "uptime_ms")) { *uptime = diag.values[i]; }
            if (build_id && !strcmp(name, "build_id")) { *build_id = diag.values[i]; }
        }
        return true;
    }
    return false;
}

static bool probe_services(const char *phase, struct atb_ble_state *ble_out,
                           struct atb_adc_status *adc_out,
                           struct atb_pm_state *pm_out)
{
    struct atb_result r;
    struct atb_adc_caps adc_caps;
    bool ok = true;
    int rc = atb_pm_get_state(pm_out, &r);
    ok &= result_ok("PM_GET_STATE", rc, &r);
    if (rc == 0) {
        printk("PM state=%u confirmed=%u flags=0x%04x error=%d\n",
            pm_out->state, pm_out->confirmed, pm_out->flags, pm_out->error);
    }
    rc = atb_ble_get_state(ble_out, &r);
    ok &= result_ok("BLE_GET_STATE", rc, &r);
    if (rc == 0) {
        printk("BLE flags=0x%02x session=%u MTU=%u data_max=%u generation=%u\n",
            ble_out->flags, ble_out->session, ble_out->mtu, ble_out->data_max,
            ble_out->generation);
    }
    rc = atb_adc_get_caps(&adc_caps, &r);
    ok &= result_ok("ADC_GET_CAPS", rc, &r);
    if (rc == 0) {
        printk("ADC channels=%u mask=0x%02x max_samples=%u max_scans=%u\n",
            adc_caps.channels, adc_caps.mask, adc_caps.max_samples, adc_caps.max_scans);
    }
    rc = atb_adc_get_status(adc_out, &r);
    ok &= result_ok("ADC_GET_STATUS", rc, &r);
    if (rc == 0) {
        printk("ADC state=%u enabled=%u busy=%u id=%u completed=%u error=%u\n",
            adc_out->state, adc_out->enabled, adc_out->busy, adc_out->id,
            adc_out->completed, adc_out->error);
    }
    printk("Service snapshot phase=%s %s\n", phase, ok ? "OK" : "ERRO");
    return ok;
}

static bool wake_and_start_advertising(void)
{
    struct atb_result r;
    struct atb_pm_state pm;
    struct atb_ble_state ble = {0};
    int rc = atb_pm_wake(&pm, &r);
    bool ok = result_ok("PM_WAKE explícito", rc, &r);
    if (rc == 0) {
        printk("PM pós-wake state=%u confirmed=%u error=%d\n",
            pm.state, pm.confirmed, pm.error);
        ok &= pm.confirmed && pm.state == ATB_PM_READY && pm.error == 0;
    }
    rc = atb_ble_get_state(&ble, &r);
    ok &= result_ok("BLE_GET_STATE antes de ADV_START", rc, &r);
    if (rc == 0 && !(ble.flags & ATB_ADVERTISING)) {
        rc = atb_ble_advertise(true, &r);
        ok &= result_ok("BLE_ADV_START explícito", rc, &r);
    } else if (rc == 0) {
        printk("BLE advertising já estava ativo; ADV_START repetido não foi enviado.\n");
    }
    rc = atb_ble_get_state(&ble, &r);
    ok &= result_ok("BLE_GET_STATE após recuperação", rc, &r);
    if (rc == 0) {
        printk("BLE pós-recovery flags=0x%02x session=%u generation=%u\n",
            ble.flags, ble.session, ble.generation);
        ok &= (ble.flags & ATB_ADVERTISING) != 0;
    }
    return ok;
}

static void test_atb_reset(void)
{
    printk("\nVAL-002-A: mantenha o Puppy ligado. Durante o monitor PING, reinicie somente o ATB.\n"
           "O monitor continua após timeout/erro. Pressione q depois que o ATB voltar e os PINGs responderem.\n");
    atb_events_pump();
    uint32_t boot_before = atb_test_ble_init_event_count();
    /* A fresh ATB boot is intentionally DORMANT; wake before BLE queries. */
    struct atb_pm_state pm = {0};
    struct atb_result wake_result;
    int wake_rc = atb_pm_wake(&pm, &wake_result);
    bool baseline = result_ok("PM_WAKE preparação A", wake_rc, &wake_result);
    if (wake_rc == 0) {
        printk("PM preparação state=%u confirmed=%u error=%d\n",
            pm.state, pm.confirmed, pm.error);
        baseline &= pm.confirmed && pm.state == ATB_PM_READY && pm.error == 0;
    }
    baseline &= probe_protocol("A / baseline");
    struct atb_ble_state ble = {0};
    struct atb_adc_status adc = {0};
    baseline &= probe_services("A / baseline", &ble, &adc, &pm);
    uint32_t uptime_before = 0, build_before = 0;
    baseline &= print_diag(0, "A / baseline", &uptime_before, NULL);
    baseline &= print_diag(1, "A / baseline", NULL, &build_before);
    if (!baseline) {
        printk("VAL-002-A NÃO INICIADO: baseline de comunicação/serviços falhou.\n");
        return;
    }
    printk("VAL002_A_MARKER=PRE uptime_ms=%u build_id=%u ble_flags=0x%02x adc_state=%u\n",
        uptime_before, build_before, ble.flags, adc.state);
    printk("Pressione Enter para iniciar PING repetido. Reinicie apenas o ATB enquanto o monitor estiver rodando; q encerra.\n");
    char line[4];
    if (atb_console_line(line, sizeof(line)) < 0) { return; }

    uint32_t attempts = 0, successes = 0, failures = 0;
    for (;;) {
        struct atb_result r;
        int rc = atb_ping(recovery_ping, sizeof(recovery_ping), &r);
        ++attempts;
        if (rc == 0 && r.length == sizeof(recovery_ping) &&
            !memcmp(r.data, recovery_ping, sizeof(recovery_ping))) {
            ++successes;
            printk("VAL002_A_PING n=%u OK seq=%u RTT=%u ms\n", attempts,
                r.sequence, r.rtt_ms);
        } else {
            ++failures;
            printk("VAL002_A_PING n=%u ERROR rc=%d sent=%u seq=%u status=%u\n",
                attempts, rc, r.sent, r.sequence, r.status);
        }
        if (!atb_test_service(200)) { break; }
    }
    atb_events_pump();
    for (unsigned i = 0; i < 3; ++i) { atb_test_service(20); }
    uint32_t boot_after = atb_test_ble_init_event_count();
    uint32_t generation = atb_test_last_ble_init_generation();
    struct atb_client_stats stats;
    atb_stats_get(&stats);
    printk("VAL002_A_MONITOR attempts=%u ping_ok=%u errors=%u boot_events_delta=%u boot_generation=%u client_timeouts=%u unexpected=%u\n",
        attempts, successes, failures, boot_after - boot_before, generation,
        stats.timeouts, stats.unexpected);

    unsigned int physical_reset = atb_prompt_number(
        "Confirma que somente o ATB foi reiniciado fisicamente? 0/1", 0, 1);
    bool reset_hook = false;
    if (physical_reset) {
        int rc = atb_confirm_reset();
        printk("atb_confirm_reset() local-only rc=%d; preserva sequência UART, limpa parser/cache/jobs.\n", rc);
        reset_hook = rc == 0;
    }
    bool recovered = probe_protocol("A / pós-reset");
    /* A reset ATB returns to DORMANT_IDLE; BLE state is not queryable until
     * the explicit wake path is completed. This is expected, not a failure. */
    bool service_recovery = wake_and_start_advertising();
    recovered &= probe_services("A / pós-reset após PM_WAKE", &ble, &adc, &pm);
    uint32_t uptime_after = 0, build_after = 0;
    recovered &= print_diag(0, "A / pós-reset", &uptime_after, NULL);
    recovered &= print_diag(1, "A / pós-reset", NULL, &build_after);
    printk("VAL002_A_RESULT: %s\n",
        !physical_reset ? "INCONCLUSIVE — reset físico não confirmado" :
        !reset_hook || !boot_after || boot_after == boot_before ?
            "PARCIAL — recuperação consultada, mas BLE_INIT de novo boot não observado" :
        !recovered || !service_recovery ? "FAIL — alguma transação/consulta/reutilização falhou" :
        "PASS — boot detectado, transações pós-reset válidas e BLE reativado explicitamente");
    if (!failures) {
        printk("Limitação do subcaso: nenhuma transação falhou durante a janela observada; reset pode ter ocorrido entre PINGs.\n");
    }
    printk("VAL002_A_MARKER=POST uptime_ms=%u build_id=%u pings=%u/%u\n",
        uptime_after, build_after, successes, attempts);
}

static void test_puppy_reset_prepare(void)
{
    bool baseline = probe_protocol("B / antes do reset Puppy");
    /* Start from an observable READY/advertising state before service probes. */
    bool active = wake_and_start_advertising();
    struct atb_ble_state ble = {0};
    struct atb_adc_status adc = {0};
    struct atb_pm_state pm = {0};
    baseline &= probe_services("B / antes do reset Puppy", &ble, &adc, &pm);
    if (!baseline || !active) {
        printk("VAL-002-B PREPARE FAIL: não reinicie o Puppy até resolver o baseline.\n");
        return;
    }
    uint32_t uptime = 0, build = 0;
    active &= print_diag(0, "B / PRE", &uptime, NULL);
    active &= print_diag(1, "B / PRE", NULL, &build);
    if (!active) {
        printk("VAL-002-B PREPARE FAIL: não foi possível deixar advertising ativo.\n");
        return;
    }
    printk("VAL002_B_PRE board_id=________ firmware_build_id=%u atb_uptime_ms=%u ble_flags=0x%02x session=%u\n",
        build, uptime, ble.flags, ble.session);
    printk("Estado preparado: ATB em PM/READY e BLE advertising; ADC status acima (sem iniciar aquisição).\n"
           "Anote build_id/uptime/flags. Agora reinicie somente o Puppy fisicamente. Não use o reset combinado.\n"
           "Depois do boot do Puppy, selecione menu 34 -> VAL-002 -> B -> verificar pós-reset.\n");
}

static void test_puppy_reset_verify(void)
{
    printk("Confirme que apenas o Puppy reiniciou, o ATB permaneceu alimentado e foi selecionado o modo B/PÓS.\n");
    unsigned int confirmed = atb_prompt_number("Somente o Puppy reiniciou e o ATB permaneceu ligado? 0/1", 0, 1);
    uint32_t uptime_before = atb_prompt_number("ATB uptime_ms do marcador VAL002_B_PRE", 0, UINT32_MAX);
    uint32_t build_before = atb_prompt_number("ATB build_id do marcador VAL002_B_PRE", 0, UINT32_MAX);
    uint32_t uptime_after = 0, build_after = 0;
    bool protocol = probe_protocol("B / após reset Puppy");
    struct atb_ble_state ble = {0};
    struct atb_adc_status adc = {0};
    struct atb_pm_state pm = {0};
    bool services = probe_services("B / após reset Puppy", &ble, &adc, &pm);
    bool diag_ok = print_diag(0, "B / pós", &uptime_after, NULL) &&
                   print_diag(1, "B / pós", NULL, &build_after);
    uint32_t uptime_delta = uptime_after - uptime_before;
    bool alive = diag_ok && uptime_delta > 0 && uptime_delta < 0x80000000u &&
                 build_after == build_before;
    printk("VAL002_B_COMPARE pre_build_id=%u post_build_id=%u pre_uptime_ms=%u post_uptime_ms=%u delta_ms=%u\n",
        build_before, build_after, uptime_before, uptime_after, uptime_delta);

    bool advertising_preserved = (ble.flags & ATB_ADVERTISING) != 0;
    bool advertising_recovered = advertising_preserved;
    if (!advertising_preserved) {
        printk("Advertising não estava ativo após o reset Puppy; estado anterior não foi preservado.\n");
        unsigned int restart = atb_prompt_number("Executar BLE_ADV_START explícito para testar recuperação? 0/1", 1, 1);
        if (restart) {
            struct atb_result r;
            int rc = atb_ble_advertise(true, &r);
            advertising_recovered = result_ok("BLE_ADV_START pós-reset Puppy", rc, &r);
            rc = atb_ble_get_state(&ble, &r);
            advertising_recovered &= result_ok("BLE_GET_STATE pós-ADV_START", rc, &r) &&
                                      ((ble.flags & ATB_ADVERTISING) != 0);
        }
    }
    bool pm_ready = pm.confirmed && pm.state == ATB_PM_READY;
    printk("VAL002_B_RESULT: %s\n",
        !confirmed ? "INCONCLUSIVE — independência dos resets não confirmada" :
        !protocol || !services || !alive ? "FAIL — recuperação UART/serviços ou continuidade do ATB não comprovada" :
        !advertising_preserved && advertising_recovered ?
            "PARCIAL — UART recuperada e BLE restaurado por ADV_START explícito; advertising não persistiu" :
        !advertising_preserved ? "FAIL — advertising não preservado nem recuperado" :
        !pm_ready ? "PARCIAL — UART/BLE consultados, mas PM_READY não confirmado" :
        "PASS — Puppy reiniciado, ATB permaneceu ativo, estado BLE preservado e novas transações funcionam");
    printk("ADC foi consultado (state=%u enabled=%u busy=%u); nenhuma aquisição foi iniciada por este ensaio.\n",
        adc.state, adc.enabled, adc.busy);
}

void atb_val002_run(void)
{
    printk("\n=== VAL-002 — Recovery após reset unilateral ===\n"
           "Nenhum reset será acionado pela aplicação. Use somente o reset físico do dispositivo indicado.\n"
           "A: Puppy ligado; reiniciar ATB durante PING repetido.\n"
           "B: preparar ATB/BLE, reiniciar Puppy, voltar ao menu e verificar continuidade.\n");
    /* Drain the one-time ATB boot event before taking the A-test baseline. */
    for (unsigned i = 0; i < 8; ++i) { atb_events_pump(); }
    unsigned int scenario = atb_prompt_number("Cenario 1=ATB reset 2=Puppy reset", 1, 2);
    if (scenario == 1) {
        test_atb_reset();
        return;
    }
    if (scenario != 2) {
        printk("Selecione 1 ou 2; VAL-002 não iniciado.\n");
        return;
    }
    unsigned int phase = atb_prompt_number("B: 1=preparar antes do reset Puppy 2=verificar após reboot", 1, 2);
    if (phase == 1) { test_puppy_reset_prepare(); }
    else if (phase == 2) { test_puppy_reset_verify(); }
    else { printk("Selecione 1 ou 2; VAL-002-B não iniciado.\n"); }
}
