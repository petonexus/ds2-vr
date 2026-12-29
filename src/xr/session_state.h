#pragma once

#include <openxr/openxr.h>

namespace xr {

enum class SessionStatePolicyStatus {
    Complete,
    AlreadyTerminal,
    ActionPending,
    InvalidState,
    InvalidTransition,
    NonMonotonicTime,
    RunningStateMismatch,
    ActionMismatch,
    ActionFailed,
};

enum class SessionStateAction {
    None,
    BeginPrimaryStereo,
    EndSession,
    Terminate,
};

struct SessionStatePolicy {
    XrSessionState state = XR_SESSION_STATE_UNKNOWN;
    XrTime last_change_time = 0;
    bool has_observed_state = false;
    bool session_running = false;
    bool terminal = false;
    bool loss_pending = false;
    SessionStateAction pending_action =
        SessionStateAction::None;
};

struct SessionStateDecision {
    SessionStatePolicyStatus status =
        SessionStatePolicyStatus::InvalidState;
    SessionStateAction action = SessionStateAction::None;
    XrResult action_result = XR_SUCCESS;
    SessionStatePolicy policy{};
};

SessionStateDecision ObserveSessionState(
    const SessionStatePolicy& current,
    XrSessionState next_state,
    XrTime change_time);

SessionStateDecision CompleteSessionStateAction(
    const SessionStatePolicy& current,
    SessionStateAction completed_action,
    XrResult action_result);

const char* SessionStatePolicyStatusName(
    SessionStatePolicyStatus status);
const char* SessionStateActionName(SessionStateAction action);

} // namespace xr
