#include "xr/session_state.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        std::exit(1);
    }
}

xr::SessionStatePolicy Observe(
    const xr::SessionStatePolicy& policy,
    XrSessionState state,
    XrTime time,
    xr::SessionStateAction expected_action) {
    const auto decision =
        xr::ObserveSessionState(policy, state, time);
    Require(decision.status ==
                xr::SessionStatePolicyStatus::Complete &&
                decision.action == expected_action,
            "expected state transition and action");
    return decision.policy;
}

xr::SessionStatePolicy CompleteAction(
    const xr::SessionStatePolicy& policy,
    xr::SessionStateAction action) {
    const auto decision = xr::CompleteSessionStateAction(
        policy, action, XR_SUCCESS);
    Require(decision.status ==
                xr::SessionStatePolicyStatus::Complete &&
                decision.action ==
                    xr::SessionStateAction::None,
            "expected successful action completion");
    return decision.policy;
}

} // namespace

int main() {
    using namespace xr;

    SessionStatePolicy policy{};
    policy = Observe(policy, XR_SESSION_STATE_IDLE, 10,
                     SessionStateAction::None);
    policy = Observe(policy, XR_SESSION_STATE_READY, 20,
                     SessionStateAction::BeginPrimaryStereo);
    Require(policy.pending_action ==
                SessionStateAction::BeginPrimaryStereo &&
                !policy.session_running,
            "READY requests begin without assuming call success");
    Require(ObserveSessionState(
                policy, XR_SESSION_STATE_SYNCHRONIZED, 30).status ==
                SessionStatePolicyStatus::ActionPending,
            "state consumption pauses until the pending call completes");
    policy = CompleteAction(
        policy, SessionStateAction::BeginPrimaryStereo);
    Require(policy.session_running,
            "successful begin marks the session running");
    policy = Observe(policy, XR_SESSION_STATE_SYNCHRONIZED, 30,
                     SessionStateAction::None);
    policy = Observe(policy, XR_SESSION_STATE_VISIBLE, 40,
                     SessionStateAction::None);
    policy = Observe(policy, XR_SESSION_STATE_FOCUSED, 50,
                     SessionStateAction::None);
    policy = Observe(policy, XR_SESSION_STATE_VISIBLE, 60,
                     SessionStateAction::None);
    policy = Observe(policy, XR_SESSION_STATE_SYNCHRONIZED, 70,
                     SessionStateAction::None);
    policy = Observe(policy, XR_SESSION_STATE_STOPPING, 80,
                     SessionStateAction::EndSession);
    policy = CompleteAction(policy, SessionStateAction::EndSession);
    Require(!policy.session_running,
            "successful end clears the running state");
    policy = Observe(policy, XR_SESSION_STATE_IDLE, 90,
                     SessionStateAction::None);
    policy = Observe(policy, XR_SESSION_STATE_EXITING, 100,
                     SessionStateAction::Terminate);
    Require(policy.terminal && !policy.loss_pending,
            "EXITING terminates without claiming instance loss");
    Require(ObserveSessionState(
                policy, XR_SESSION_STATE_IDLE, 110).status ==
                SessionStatePolicyStatus::AlreadyTerminal,
            "terminal policy rejects further events");

    SessionStatePolicy invalid{};
    Require(ObserveSessionState(
                invalid, XR_SESSION_STATE_READY, 10).status ==
                SessionStatePolicyStatus::InvalidTransition,
            "READY cannot precede the initial IDLE event");
    invalid = Observe(invalid, XR_SESSION_STATE_IDLE, 10,
                      SessionStateAction::None);
    Require(ObserveSessionState(
                invalid, XR_SESSION_STATE_IDLE, 20).status ==
                SessionStatePolicyStatus::InvalidTransition,
            "duplicate state-change events fail closed");
    Require(ObserveSessionState(
                invalid, XR_SESSION_STATE_READY, 9).status ==
                SessionStatePolicyStatus::NonMonotonicTime,
            "event timestamps cannot move backward");
    Require(ObserveSessionState(
                invalid, XR_SESSION_STATE_UNKNOWN, 20).status ==
                SessionStatePolicyStatus::InvalidState,
            "UNKNOWN is not accepted as a runtime state-change event");

    invalid = Observe(invalid, XR_SESSION_STATE_READY, 20,
                      SessionStateAction::BeginPrimaryStereo);
    Require(CompleteSessionStateAction(
                invalid, SessionStateAction::EndSession,
                XR_SUCCESS).status ==
                SessionStatePolicyStatus::ActionMismatch,
            "the wrong API completion cannot satisfy a pending action");
    const auto begin_failed = CompleteSessionStateAction(
        invalid, SessionStateAction::BeginPrimaryStereo,
        XR_ERROR_SESSION_NOT_READY);
    Require(begin_failed.status ==
                SessionStatePolicyStatus::ActionFailed &&
                begin_failed.action == SessionStateAction::Terminate &&
                begin_failed.policy.terminal &&
                !begin_failed.policy.session_running,
            "failed begin terminates without assuming session ownership");

    const auto begin_loss = CompleteSessionStateAction(
        invalid, SessionStateAction::BeginPrimaryStereo,
        XR_SESSION_LOSS_PENDING);
    Require(begin_loss.status ==
                SessionStatePolicyStatus::Complete &&
                begin_loss.action == SessionStateAction::Terminate &&
                begin_loss.policy.terminal && begin_loss.policy.loss_pending &&
                !begin_loss.policy.session_running,
            "loss-pending success terminates without assuming begin completed");

    SessionStatePolicy loss{};
    loss = Observe(loss, XR_SESSION_STATE_IDLE, 10,
                   SessionStateAction::None);
    loss = Observe(loss, XR_SESSION_STATE_READY, 20,
                   SessionStateAction::BeginPrimaryStereo);
    loss = CompleteAction(loss,
                          SessionStateAction::BeginPrimaryStereo);
    const auto loss_decision = ObserveSessionState(
        loss, XR_SESSION_STATE_LOSS_PENDING, 30);
    Require(loss_decision.status ==
                SessionStatePolicyStatus::Complete &&
                loss_decision.action ==
                    SessionStateAction::Terminate &&
                loss_decision.policy.terminal &&
                loss_decision.policy.loss_pending &&
                loss_decision.policy.session_running,
            "LOSS_PENDING terminates without inventing an end call");

    SessionStatePolicy not_running{};
    not_running.state = XR_SESSION_STATE_READY;
    not_running.last_change_time = 10;
    not_running.has_observed_state = true;
    Require(ObserveSessionState(
                not_running, XR_SESSION_STATE_SYNCHRONIZED, 20).status ==
                SessionStatePolicyStatus::RunningStateMismatch,
            "renderable states require a confirmed successful begin");

    Require(std::string(SessionStatePolicyStatusName(
                SessionStatePolicyStatus::ActionFailed)) ==
                "action_failed" &&
                std::string(SessionStateActionName(
                    SessionStateAction::BeginPrimaryStereo)) ==
                "begin_primary_stereo",
            "policy telemetry names remain stable");

    std::cout << "[PASS] OpenXR session-state policy is pure, strict, and fail-closed.\n";
    return 0;
}
