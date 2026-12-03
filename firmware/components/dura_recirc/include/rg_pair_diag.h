#pragma once
/* Diagnostic vocabulary only; never serialized. No frame or credential data
 * crosses the controller's diagnostic callback. */
typedef enum {
    PD_WINDOW, PD_MATCH, PD_CONFIRM, PD_MEMBER, PD_ORIGIN_SAVE, PD_FOLLOWER_SAVE,
    PD_NVS, PD_STAGES
} rg_pair_stage;
typedef enum {
    PD_OPEN, PD_CLOSE, PD_TIMEOUT, PD_LOCAL, PD_SIGN_FAILED, PD_OFFLINE,
    PD_SUBMIT_OK, PD_SUBMIT_FAILED, PD_QUEUED, PD_QUEUE_FULL, PD_STALE,
    PD_LENGTH, PD_TRANSPORT, PD_DEST, PD_SOURCE, PD_PHASE, PD_AUTH, PD_GROUP,
    PD_ROLE, PD_NOT_CONFIRMED, PD_VALID, PD_STORED_VALID, PD_OK, PD_FAILED,
    PD_BLOCKED, PD_OPEN_FAILED, PD_SET_FAILED, PD_COMMIT_FAILED, PD_RESULTS
} rg_pair_result;
