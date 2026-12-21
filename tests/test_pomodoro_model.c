#include "pomodoro_model.h"

#include <assert.h>
#include <stdio.h>

static void test_defaults_and_selection(void) {
    pomodoro_model_t model;
    pomodoro_model_defaults(&model);
    assert(model.state == POMODORO_IDLE);
    assert(pomodoro_model_focus_min(&model) == 25);
    assert(model.remaining_sec == 25 * 60);
    assert(model.muted);  /* audio muted by default */
    assert(pomodoro_model_select_duration(&model, 1));
    assert(pomodoro_model_focus_min(&model) == 45);
    assert(pomodoro_model_select_duration(&model, 1));
    assert(pomodoro_model_focus_min(&model) == 15);
}

static void test_focus_pause_resume_and_completion(void) {
    pomodoro_model_t model;
    pomodoro_model_defaults(&model);
    assert(pomodoro_model_start_focus(&model, 1000));
    assert(model.session_id == 1);
    assert(pomodoro_model_pause(&model, 11000));
    assert(model.remaining_sec == 1490);
    assert(pomodoro_model_resume(&model, 20000));
    assert(pomodoro_model_tick(&model, 1509999) == POMODORO_EVENT_NONE);
    assert(pomodoro_model_tick(&model, 1510000) == POMODORO_EVENT_FOCUS_COMPLETE);
    assert(model.completed_sessions == 1);
    assert(model.completed_focus_min == 25);
    assert(model.state == POMODORO_REWARD);
    assert(pomodoro_model_tick(&model, 1513000) == POMODORO_EVENT_REWARD_FINISHED);
    assert(model.state == POMODORO_BREAK_PROMPT);
    assert(pomodoro_model_tick(&model, 1514000) == POMODORO_EVENT_NONE);
    assert(model.completed_sessions == 1);
}

static void test_abandon_timeout_and_confirm(void) {
    pomodoro_model_t model;
    pomodoro_model_defaults(&model);
    pomodoro_model_start_focus(&model, 0);
    pomodoro_model_pause(&model, 1000);
    assert(pomodoro_model_request_abandon(&model, 2000));
    assert(pomodoro_model_tick(&model, 6999) == POMODORO_EVENT_NONE);
    assert(pomodoro_model_tick(&model, 7000) == POMODORO_EVENT_CONFIRM_TIMEOUT);
    assert(model.state == POMODORO_FOCUS_PAUSED);
    assert(pomodoro_model_request_abandon(&model, 8000));
    assert(pomodoro_model_confirm_abandon(&model));
    assert(model.state == POMODORO_IDLE);
}

static void complete_focus(pomodoro_model_t *model, uint64_t now_ms) {
    assert(pomodoro_model_start_focus(model, now_ms));
    uint64_t end_ms = now_ms + pomodoro_model_focus_min(model) * 60000ULL;
    assert(pomodoro_model_tick(model, end_ms) == POMODORO_EVENT_FOCUS_COMPLETE);
    assert(pomodoro_model_tick(model, end_ms + POMODORO_REWARD_MS) ==
           POMODORO_EVENT_REWARD_FINISHED);
}

static void test_break_cycle_and_growth(void) {
    pomodoro_model_t model;
    pomodoro_model_defaults(&model);
    uint64_t now_ms = 0;
    for (int i = 0; i < 4; i++) {
        complete_focus(&model, now_ms);
        assert(model.pending_break_min == (i == 3 ? 15 : 5));
        assert(pomodoro_model_skip_break(&model));
        now_ms += 2000000;
    }
    assert(model.pomodoro_round == 0);
    assert(model.completed_sessions == 4);
    assert(pomodoro_model_cat_stage(&model) == 1);
    uint32_t current, target;
    pomodoro_model_growth(&model, &current, &target);
    assert(current == 1 && target == 5);

    static const uint32_t sessions[] = { 0, 2, 3, 7, 8, 14, 15, 24, 25, 30 };
    static const uint8_t stages[] =   { 0, 0, 1, 1, 2, 2, 3, 3, 4, 4 };
    for (size_t i = 0; i < sizeof(sessions) / sizeof(sessions[0]); i++) {
        model.completed_sessions = sessions[i];
        assert(pomodoro_model_cat_stage(&model) == stages[i]);
    }
}

static void test_break_timer(void) {
    pomodoro_model_t model;
    pomodoro_model_defaults(&model);
    model.state = POMODORO_BREAK_PROMPT;
    model.pending_break_min = 5;
    assert(pomodoro_model_start_break(&model, 1000));
    assert(pomodoro_model_tick(&model, 300999) == POMODORO_EVENT_NONE);
    assert(pomodoro_model_tick(&model, 301000) == POMODORO_EVENT_BREAK_COMPLETE);
    assert(model.state == POMODORO_IDLE);
}

static void test_restore_is_safe(void) {
    pomodoro_model_t model;
    pomodoro_model_defaults(&model);
    model.state = POMODORO_FOCUS_RUNNING;
    model.remaining_sec = 321;
    model.deadline_ms = 999999;
    pomodoro_model_restore(&model);
    assert(model.state == POMODORO_FOCUS_PAUSED);
    assert(model.remaining_sec == 321);
    assert(model.deadline_ms == 0);

    model.state = POMODORO_IDLE;
    model.reward_pending = true;
    pomodoro_model_restore(&model);
    assert(model.state == POMODORO_REWARD);
}

static void test_session_metadata(void) {
    pomodoro_model_t model;
    pomodoro_model_defaults(&model);
    assert(pomodoro_model_start_focus_at(&model, 1000, 1700000000));
    assert(model.session_start_epoch == 1700000000);
    assert(model.session_pause_count == 0);
    assert(pomodoro_model_pause(&model, 2000));
    assert(model.session_pause_count == 1);
    assert(pomodoro_model_resume(&model, 5000));
    assert(pomodoro_model_pause(&model, 6000));
    assert(model.session_pause_count == 2);
    assert(pomodoro_model_resume(&model, 9000));
    assert(pomodoro_model_tick(&model, 9000 + (uint64_t)25 * 60000) ==
           POMODORO_EVENT_FOCUS_COMPLETE);
    assert(model.session_start_epoch == 1700000000);
    /* Reward finish clears the session metadata. */
    assert(pomodoro_model_tick(&model, 9000 + (uint64_t)25 * 60000 + POMODORO_REWARD_MS) ==
           POMODORO_EVENT_REWARD_FINISHED);
    assert(model.session_start_epoch == 0);
    assert(model.session_pause_count == 0);

    /* Abandon clears the session metadata. */
    assert(pomodoro_model_skip_break(&model));
    assert(pomodoro_model_start_focus_at(&model, 20000, 1700005000));
    assert(pomodoro_model_pause(&model, 21000));
    assert(pomodoro_model_request_abandon(&model, 22000));
    assert(pomodoro_model_confirm_abandon(&model));
    assert(model.session_start_epoch == 0);
    assert(model.session_pause_count == 0);
}
static void test_rest_skip_confirm(void) {
    pomodoro_model_t model;
    pomodoro_model_defaults(&model);
    /* Reach a running 5-minute rest. */
    complete_focus(&model, 0);
    assert(model.state == POMODORO_BREAK_PROMPT);
    assert(model.pending_break_min == 5);
    assert(pomodoro_model_start_break(&model, 10000));
    assert(model.state == POMODORO_BREAK_RUNNING);

    /* A running rest ignores UP: only a paused rest can be skipped. */
    assert(!pomodoro_model_request_skip_rest(&model, 40000));
    assert(model.state == POMODORO_BREAK_RUNNING);
    assert(pomodoro_model_tick(&model, 40000) == POMODORO_EVENT_NONE);
    assert(model.break_remaining_sec == 270);

    /* Pause (OK), then first UP: the SKIP? prompt opens and 5 s timer arms. */
    assert(pomodoro_model_pause(&model, 40000));
    assert(model.state == POMODORO_BREAK_PAUSED);
    assert(pomodoro_model_request_skip_rest(&model, 50000));
    assert(model.state == POMODORO_BREAK_SKIP_CONFIRM);
    assert(model.confirm_deadline_ms == 50000 + POMODORO_CONFIRM_MS);
    assert(pomodoro_model_tick(&model, 54000) == POMODORO_EVENT_NONE);
    assert(model.state == POMODORO_BREAK_SKIP_CONFIRM);

    /* Cancel (DOWN/OK): back to the paused rest, resumable with full remaining time. */
    assert(pomodoro_model_cancel_skip_rest(&model, 54000));
    assert(model.state == POMODORO_BREAK_PAUSED);
    assert(model.break_remaining_sec == 270);
    assert(pomodoro_model_resume(&model, 60000));
    assert(model.state == POMODORO_BREAK_RUNNING);
    assert(pomodoro_model_tick(&model, 60000 + 270000) == POMODORO_EVENT_BREAK_COMPLETE);
    assert(model.state == POMODORO_IDLE);

    /* Timeout also cancels back to the paused rest. */
    model.state = POMODORO_BREAK_PROMPT;
    model.pending_break_min = 5;
    assert(pomodoro_model_start_break(&model, 400000));
    assert(pomodoro_model_pause(&model, 410000));
    assert(pomodoro_model_request_skip_rest(&model, 420000));
    assert(pomodoro_model_tick(&model, 420000 + POMODORO_CONFIRM_MS) ==
           POMODORO_EVENT_CONFIRM_TIMEOUT);
    assert(model.state == POMODORO_BREAK_PAUSED);
    assert(pomodoro_model_resume(&model, 500000));
    assert(model.state == POMODORO_BREAK_RUNNING);

    /* Second UP after pausing: the rest is skipped to idle, ready for the next
       focus. No counters change and no break record/event is produced. */
    assert(pomodoro_model_pause(&model, 510000));
    const uint32_t sessions = model.completed_sessions;
    const uint32_t minutes = model.completed_focus_min;
    assert(pomodoro_model_request_skip_rest(&model, 510000));
    assert(pomodoro_model_confirm_skip_rest(&model));
    assert(model.state == POMODORO_IDLE);
    assert(model.break_remaining_sec == 0);
    assert(model.remaining_sec == 25 * 60);
    assert(model.completed_sessions == sessions);
    assert(model.completed_focus_min == minutes);
    assert(pomodoro_model_tick(&model, 510000 + 60000) == POMODORO_EVENT_NONE);
    assert(pomodoro_model_start_focus_at(&model, 520000, 1700000000));
    assert(model.state == POMODORO_FOCUS_RUNNING);

    /* Unrelated states reject the request. */
    assert(!pomodoro_model_request_skip_rest(&model, 530000));
    model.state = POMODORO_FOCUS_PAUSED;
    assert(!pomodoro_model_request_skip_rest(&model, 540000));

    /* A power loss while the prompt is open restores as a paused rest. */
    model.state = POMODORO_BREAK_SKIP_CONFIRM;
    model.break_remaining_sec = 123;
    pomodoro_model_restore(&model);
    assert(model.state == POMODORO_BREAK_PAUSED);
    assert(model.break_remaining_sec == 123);
}

int main(void) {
    test_defaults_and_selection();
    test_focus_pause_resume_and_completion();
    test_abandon_timeout_and_confirm();
    test_break_cycle_and_growth();
    test_break_timer();
    test_rest_skip_confirm();
    test_restore_is_safe();
    test_session_metadata();
    puts("pomodoro_model: all tests passed");
    return 0;
}
