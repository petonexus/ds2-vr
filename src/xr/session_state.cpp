#include "xr/session_state.h"

namespace xr {
namespace {

bool IsKnownState(XrSessionState state) {
    switch (state) {
    case XR_SESSION_STATE_IDLE:
    case XR_SESSION_STATE_READY:
    case XR_SESSION_STATE_SYNCHRONIZED:
    case XR_SESSION_STATE_VISIBLE:
    case XR_SESSION_STATE_FOCUSED:
    case XR_SESSION_STATE_STOPPING:
    case XR_SESSION_STATE_LOSS_PENDING:
    case XR_SESSION_STATE_EXITING:
        return true;
    default:
        return false;
    }
}

bool IsTransitionAllowed(XrSessionState current, XrSessionState next) {
    if (next == XR_SESSION_STATE_LOSS_PENDING) {
        return current != XR_SESSION_STATE_LOSS_PENDING &&
            current != XR_SESSION_STATE_EXITING;
    }
    if (next == XR_SESSION_STATE_EXITING) {
        return current != XR_SESSION_STATE_LOSS_PENDING &&
            current != XR_SESSION_STATE_EXITING;
    }
    switch (current) {
    case XR_SESSION_STATE_UNKNOWN:
        return next == XR_SESSION_STATE_IDLE;
    case XR_SESSION_STATE_IDLE:
        return next == XR_SESSION_STATE_READY;
    case XR_SESSION_STATE_READY:
        return next == XR_SESSION_STATE_SYNCHRONIZED ||
            next == XR_SESSION_STATE_STOPPING;
    case XR_SESSION_STATE_SYNCHRONIZED:
        return next == XR_SESSION_STATE_VISIBLE ||
            next == XR_SESSION_STATE_STOPPING;
    case XR_SESSION_STATE_VISIBLE:
        return next == XR_SESSION_STATE_FOCUSED ||
            next == XR_SESSION_STATE_SYNCHRONIZED ||
            next == XR_SESSION_STATE_STOPPING;
    case XR_SESSION_STATE_FOCUSED:
        return next == XR_SESSION_STATE_VISIBLE ||
            next == XR_SESSION_STATE_STOPPING;
    case XR_SESSION_STATE_STOPPING:
        return next == XR_SESSION_STATE_IDLE;
    default:
        return false;
    }
}

SessionStateDecision Failure(
    const SessionStatePolicy& current,
    SessionStatePolicyStatus status,
    XrResult action_result = XR_SUCCESS) {
    SessionStateDecision decision{};
    decision.status = status;
    decision.action_result = action_result;
    decision.policy = current;
    return decision;
}

} // namespace

SessionStateDecision ObserveSessionState(
    const SessionStatePolicy& current,
    XrSessionState next_state,
    XrTime change_time) {
    if (current.terminal) {
        return Failure(
            current, SessionStatePolicyStatus::AlreadyTerminal);
    }
    if (current.pending_action != SessionStateAction::None) {
        return Failure(
            current, SessionStatePolicyStatus::ActionPending);
    }
    if (!IsKnownState(next_state)) {
        return Failure(
            current, SessionStatePolicyStatus::InvalidState);
    }
    if (current.has_observed_state &&
        change_time < current.last_change_time) {
        return Failure(
            current, SessionStatePolicyStatus::NonMonotonicTime);
    }
    if (!IsTransitionAllowed(current.state, next_state)) {
        return Failure(
            current, SessionStatePolicyStatus::InvalidTransition);
    }
    if ((next_state == XR_SESSION_STATE_IDLE && current.session_running) ||
        ((next_state == XR_SESSION_STATE_SYNCHRONIZED ||
          next_state == XR_SESSION_STATE_VISIBLE ||
          next_state == XR_SESSION_STATE_FOCUSED) &&
         !current.session_running)) {
        return Failure(
            current, SessionStatePolicyStatus::RunningStateMismatch);
    }

    SessionStateDecision decision{};
    decision.status = SessionStatePolicyStatus::Complete;
    decision.policy = current;
    decision.policy.state = next_state;
    decision.policy.last_change_time = change_time;
    decision.policy.has_observed_state = true;
    if (next_state == XR_SESSION_STATE_READY) {
        decision.action = SessionStateAction::BeginPrimaryStereo;
        decision.policy.pending_action = decision.action;
    } else if (next_state == XR_SESSION_STATE_STOPPING) {
        if (!current.session_running) {
            return Failure(
                current,
                SessionStatePolicyStatus::RunningStateMismatch);
        }
        decision.action = SessionStateAction::EndSession;
        decision.policy.pending_action = decision.action;
    } else if (next_state == XR_SESSION_STATE_LOSS_PENDING ||
               next_state == XR_SESSION_STATE_EXITING) {
        decision.action = SessionStateAction::Terminate;
        decision.policy.terminal = true;
        decision.policy.loss_pending =
            next_state == XR_SESSION_STATE_LOSS_PENDING;
    }
    return decision;
}

SessionStateDecision CompleteSessionStateAction(
    const SessionStatePolicy& current,
    SessionStateAction completed_action,
    XrResult action_result) {
    if (current.terminal) {
        return Failure(
            current, SessionStatePolicyStatus::AlreadyTerminal,
            action_result);
    }
    if (current.pending_action == SessionStateAction::None ||
        completed_action == SessionStateAction::None ||
        completed_action != current.pending_action) {
        return Failure(
            current, SessionStatePolicyStatus::ActionMismatch,
            action_result);
    }

    SessionStateDecision decision{};
    decision.action_result = action_result;
    decision.policy = current;
    decision.policy.pending_action = SessionStateAction::None;
    if (action_result == XR_SESSION_LOSS_PENDING) {
        decision.status = SessionStatePolicyStatus::Complete;
        decision.action = SessionStateAction::Terminate;
        decision.policy.terminal = true;
        decision.policy.loss_pending = true;
        return decision;
    }
    if (XR_FAILED(action_result)) {
        decision.status = SessionStatePolicyStatus::ActionFailed;
        decision.action = SessionStateAction::Terminate;
        decision.policy.terminal = true;
        return decision;
    }
    if (completed_action ==
        SessionStateAction::BeginPrimaryStereo) {
        decision.policy.session_running = true;
    } else if (completed_action == SessionStateAction::EndSession) {
        decision.policy.session_running = false;
    }
    decision.status = SessionStatePolicyStatus::Complete;
    return decision;
}

const char* SessionStatePolicyStatusName(
    SessionStatePolicyStatus status) {
    switch (status) {
    case SessionStatePolicyStatus::Complete:
        return "success";
    case SessionStatePolicyStatus::AlreadyTerminal:
        return "already_terminal";
    case SessionStatePolicyStatus::ActionPending:
        return "action_pending";
    case SessionStatePolicyStatus::InvalidState:
        return "invalid_state";
    case SessionStatePolicyStatus::InvalidTransition:
        return "invalid_transition";
    case SessionStatePolicyStatus::NonMonotonicTime:
        return "non_monotonic_time";
    case SessionStatePolicyStatus::RunningStateMismatch:
        return "running_state_mismatch";
    case SessionStatePolicyStatus::ActionMismatch:
        return "action_mismatch";
    case SessionStatePolicyStatus::ActionFailed:
        return "action_failed";
    }
    return "unknown";
}

const char* SessionStateActionName(SessionStateAction action) {
    switch (action) {
    case SessionStateAction::None:
        return "none";
    case SessionStateAction::BeginPrimaryStereo:
        return "begin_primary_stereo";
    case SessionStateAction::EndSession:
        return "end_session";
    case SessionStateAction::Terminate:
        return "terminate";
    }
    return "unknown";
}

} // namespace xr
