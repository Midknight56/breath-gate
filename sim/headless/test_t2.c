#include "patient.h"
#include "test.h"

#include <math.h>

static const bg_patient_settings_t settings = {
    .seed = 123,
    .dt_ns = 15151515,
    .lag_steps = 2,
    .chest_to_tumour_scale = 0.5,
    .target_low_mm = -1.0,
    .target_high_mm = 1.0,
};

static void fixed_trace(uint32_t beam_on)
{
    const bg_mm_t chest[] = {4, 2, 0, -2, -4, 0, 0};
    const bg_mm_t tumour[] = {0, 0, 2, 1, 0, -1, -2};
    bg_patient_settings_t copy = settings;
    bg_patient_t *patient = bg_patient_init(&copy);
    BG_CHECK(patient != NULL);
    if (patient == NULL)
        return;
    copy.dt_ns = 1;
    copy.target_high_mm = 3;
    bg_patient_state_t prior = bg_patient_state(patient);
    BG_CHECK(prior.steps == 0);
    BG_CHECK(prior.tumour_mm == 0);
    BG_CHECK(prior.dose_inside_ns == 0 && prior.dose_outside_ns == 0);

    for (size_t i = 0; i < sizeof(chest) / sizeof(chest[0]); ++i) {
        bg_patient_step(patient, chest[i], beam_on);
        bg_patient_state_t state = bg_patient_state(patient);
        uint64_t inside = state.dose_inside_ns - prior.dose_inside_ns;
        uint64_t outside = state.dose_outside_ns - prior.dose_outside_ns;
        int in_target = tumour[i] >= -1 && tumour[i] <= 1;
        BG_CHECK(state.steps == i + 1);
        BG_CHECK(state.tumour_mm == tumour[i]);
        BG_CHECK(inside == (beam_on && in_target ? settings.dt_ns : 0));
        BG_CHECK(outside == (beam_on && !in_target ? settings.dt_ns : 0));
        prior = state;
    }

    BG_CHECK(prior.dose_inside_ns == (beam_on ? 5 * settings.dt_ns : 0));
    BG_CHECK(prior.dose_outside_ns == (beam_on ? 2 * settings.dt_ns : 0));
    printf("Beam %s: %llu inside steps, %llu outside steps\n",
           beam_on ? "on" : "off",
           (unsigned long long)(prior.dose_inside_ns / settings.dt_ns),
           (unsigned long long)(prior.dose_outside_ns / settings.dt_ns));
    bg_patient_destroy(patient);
}

typedef struct {
    uint64_t calls;
    bg_mm_t expected_chest;
} controller_t;

static uint32_t controller(void *context, uint64_t time_ns, bg_mm_t chest_mm)
{
    controller_t *controller = context;
    ++controller->calls;
    BG_CHECK(time_ns == controller->calls * settings.dt_ns);
    BG_CHECK(chest_mm == controller->expected_chest);
    return chest_mm >= -1 && chest_mm <= 1;
}

static void seeded_runs(void)
{
    bg_patient_settings_t seeded = settings;
    seeded.target_low_mm = -0.4;
    seeded.target_high_mm = 0.4;
    bg_patient_settings_t other_settings = seeded;
    ++other_settings.seed;
    bg_patient_t *first = bg_patient_init(&seeded);
    bg_patient_t *repeat = bg_patient_init(&seeded);
    bg_patient_t *other = bg_patient_init(&other_settings);
    BG_CHECK(first != NULL && repeat != NULL && other != NULL);
    if (first == NULL || repeat == NULL || other == NULL)
        goto done;

    controller_t decision = {0};
    int seed_changed_chest = 0;
    for (unsigned i = 0; i < 528; ++i) {
        bg_mm_t chest = bg_patient_synthetic_chest(first);
        BG_CHECK(chest == bg_patient_synthetic_chest(first));
        BG_CHECK(chest == bg_patient_synthetic_chest(repeat));
        seed_changed_chest |= chest != bg_patient_synthetic_chest(other);
        decision.expected_chest = chest;

        bg_patient_lock_step(first, chest, controller, &decision);
        bg_patient_step(repeat, chest, chest >= -1 && chest <= 1);
        bg_patient_step(other, bg_patient_synthetic_chest(other), 0);

        bg_patient_state_t a = bg_patient_state(first);
        bg_patient_state_t b = bg_patient_state(repeat);
        BG_CHECK(a.steps == b.steps && a.steps == i + 1);
        BG_CHECK(a.tumour_mm == b.tumour_mm);
        BG_CHECK(a.dose_inside_ns == b.dose_inside_ns);
        BG_CHECK(a.dose_outside_ns == b.dose_outside_ns);
    }
    BG_CHECK(decision.calls == 528);
    BG_CHECK(seed_changed_chest);
    bg_patient_state_t result = bg_patient_state(first);
    BG_CHECK(result.dose_inside_ns > 0 && result.dose_outside_ns > 0);
    printf("Repeated seeded run: %llu inside steps, %llu outside steps\n",
           (unsigned long long)(result.dose_inside_ns / settings.dt_ns),
           (unsigned long long)(result.dose_outside_ns / settings.dt_ns));

done:
    bg_patient_destroy(other);
    bg_patient_destroy(repeat);
    bg_patient_destroy(first);
}

static void settings_and_zero_lag(void)
{
    BG_CHECK(bg_patient_init(NULL) == NULL);
    bg_patient_settings_t invalid = settings;
    invalid.dt_ns = 0;
    BG_CHECK(bg_patient_init(&invalid) == NULL);
    invalid = settings;
    invalid.target_low_mm = 2;
    BG_CHECK(bg_patient_init(&invalid) == NULL);
    invalid = settings;
    invalid.target_high_mm = NAN;
    BG_CHECK(bg_patient_init(&invalid) == NULL);
    invalid = settings;
    invalid.chest_to_tumour_scale = INFINITY;
    BG_CHECK(bg_patient_init(&invalid) == NULL);

    bg_patient_settings_t immediate = settings;
    immediate.lag_steps = 0;
    immediate.target_low_mm = immediate.target_high_mm = 1;
    bg_patient_t *patient = bg_patient_init(&immediate);
    BG_CHECK(patient != NULL);
    if (patient == NULL)
        return;
    bg_patient_step(patient, 2, 7);
    bg_patient_lock_step(patient, 4, NULL, NULL);
    bg_patient_state_t state = bg_patient_state(patient);
    BG_CHECK(state.steps == 2);
    BG_CHECK(state.tumour_mm == 2);
    BG_CHECK(state.dose_inside_ns == settings.dt_ns && state.dose_outside_ns == 0);
    bg_patient_destroy(patient);
}

int main(void)
{
    fixed_trace(1);
    fixed_trace(0);
    seeded_runs();
    settings_and_zero_lag();
    return bg_test_result();
}
