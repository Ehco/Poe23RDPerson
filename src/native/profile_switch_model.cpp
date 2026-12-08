#include "profile_switch_model.h"

unsigned long long g_last_apply_txn = 0;

#include <cstring>

namespace poe2tpc
{
ProfileSwitchModel::ProfileSwitchModel(ThirdPersonProfile third_person) noexcept
    : third_person_(third_person)
{
}

ProfileStepResult ProfileSwitchModel::result(ProfileTransition transition, CameraTransactionResult transaction) const noexcept
{
    ProfileStepResult r{};
    r.mode = mode_;
    r.restore_state = restore_state_;
    r.transition = transition;
    r.transaction = transaction;
    r.control_enabled = mode_ == ProfileMode::third_person && !faulted_;
    r.dirty = dirty_;
    r.control_write_count = control_write_count_;
    r.restore_write_count = restore_write_count_;
    r.abandoned_excursion_count = abandoned_excursion_count_;
    return r;
}

void ProfileSwitchModel::clear_session_memories() noexcept
{
    // Only the camera preimage is dropped: the session identity stays as the adoption anchor,
    // so a clean restore-then-re-enter cycle does not read as a world load.
    native_snapshot_ = {};
    has_native_snapshot_ = false;
}

ProfileStepResult ProfileSwitchModel::apply_third_person(CameraMemoryAccess& access, const CameraLayout& layout,
    const ProfileFrame& frame) noexcept
{
    if (!third_person_.valid())
    {
        third_person_requested_ = false;
        return result(ProfileTransition::rejected_fault, CameraTransactionResult::invalid_argument);
    }
    if (!third_person_.write_fields)
    {
        // v77 rig orbit: the profile only owns the mode/F8 state; the A-offset channel
        // writes the camera. No layout fields are touched (they are engine-owned here).
        mode_ = ProfileMode::third_person;
        dirty_ = true;
        third_person_requested_ = false;
        ++dbg_applied;
        return result(ProfileTransition::entered_third_person, CameraTransactionResult::success);
    }
    if (has_native_snapshot_)
    {
        // The look-at point stays with the game's own target; our distance/pitch own the
        // framing. The look-at slots carry the preimage target values so the camera orbits
        // the same point the engine is looking at.
        float target_x = third_person_.target_x;
        float target_y = third_person_.target_y;
        float target_z = third_person_.target_z;
        std::memcpy(&target_x, native_snapshot_.fields[field_target_x].data(), sizeof(float));
        std::memcpy(&target_y, native_snapshot_.fields[field_target_y].data(), sizeof(float));
        std::memcpy(&target_z, native_snapshot_.fields[field_target_z].data(), sizeof(float));
        const std::array<float, camera_field_count> values{
            third_person_.distance, 0.0F, third_person_.pitch,
            target_x, target_y, target_z};
        // Distance, pitch and the look-at point are ours in third person; yaw is left to the
        // mouse-look model (which owns it exclusively while control is enabled).
        const std::array<bool, camera_field_count> apply{true, false, true, true, true, true};
        CameraWriteJournal journal{};
        const CameraTransactionResult txn = write_camera_fields(access, frame.camera, layout, values, apply, journal, frame.verify_writes);
        control_write_count_ += journal.attempted;
        if (txn == CameraTransactionResult::success)
        {
            mode_ = ProfileMode::third_person;
            dirty_ = true;
            ++dbg_applied;
            return result(ProfileTransition::entered_third_person, txn);
        }
        // A refused transaction left the camera byte-identical (or was rolled back); stay native.
        faulted_ = txn == CameraTransactionResult::restore_failed;
        third_person_requested_ = false;
        ++dbg_rejected;
        g_last_apply_txn = static_cast<unsigned long long>(static_cast<unsigned>(txn));
        return result(ProfileTransition::rejected_fault, txn);
    }
    third_person_requested_ = false;
    return result(ProfileTransition::rejected_fault, CameraTransactionResult::invalid_argument);
}

ProfileStepResult ProfileSwitchModel::restore_native(CameraMemoryAccess& access, const CameraLayout& layout,
    const ProfileFrame& frame) noexcept
{
    third_person_requested_ = false;
    if (!third_person_.write_fields)
    {
        mode_ = ProfileMode::native;
        dirty_ = false;
        restore_state_ = ProfileRestoreState::clean;
        return result(ProfileTransition::returned_native, CameraTransactionResult::success);
    }
    if (!has_native_snapshot_ || session_ != frame.session || !frame.session.valid())
    {
        // No valid preimage: either the excursion was already abandoned (session lost) or we
        // were never in third person. Nothing to restore, mode falls to native.
        mode_ = ProfileMode::native;
        dirty_ = false;
        return result(ProfileTransition::returned_native, CameraTransactionResult::success);
    }
    CameraWriteJournal journal{};
    const CameraTransactionResult txn = restore_camera_raw(access, frame.camera, layout, native_snapshot_, journal);
    restore_write_count_ += journal.restore_attempted;
    if (txn == CameraTransactionResult::success)
    {
        mode_ = ProfileMode::native;
        restore_state_ = ProfileRestoreState::verified;
        dirty_ = false;
        clear_session_memories();
        return result(ProfileTransition::returned_native, txn);
    }
    if (txn == CameraTransactionResult::restore_failed)
    {
        // We could not confirm the preimage. The bytes we hold may or may not still be resident.
        // Report honestly; control stays latched off for this session.
        mode_ = ProfileMode::native;
        restore_state_ = ProfileRestoreState::impossible;
        faulted_ = true;
        dirty_ = false;
        return result(ProfileTransition::returned_native, txn);
    }
    return result(ProfileTransition::none, txn);
}

ProfileStepResult ProfileSwitchModel::step(CameraMemoryAccess& access, const CameraLayout& layout,
    const ProfileFrame& frame) noexcept
{
    if (frame.stop_requested)
    {
        return restore_native(access, layout, frame);
    }

    ++dbg_steps;
    const bool session_changed = session_ != frame.session;
    if (session_changed)
    {
        if (dirty_ && mode_ == ProfileMode::third_person)
        {
            // The game replaced or freed our camera object mid-excursion; the native bytes
            // died with it. Abandon explicitly and keep the player's intent.
            ++abandoned_excursion_count_;
            ++dbg_abandoned;
            restore_state_ = ProfileRestoreState::abandoned;
            dirty_ = false;
            if (frame.session.valid() && frame.camera != nullptr)
            {
                // World load: the player's intent survives and is re-applied on this very
                // frame below, so a loading screen never strands the player in native view.
                third_person_requested_ = true;
            }
            else
            {
                // Camera lost: excursion over, intent dropped; the player presses F8 again.
                third_person_requested_ = false;
                mode_ = ProfileMode::native;
            }
        }
        // The old object's preimage dies with it: we never hold stale bytes that could
        // later be applied to a new camera object.
        has_native_snapshot_ = false;
        clear_session_memories();
        if (!frame.session.valid() || frame.camera == nullptr)
        {
            return result(ProfileTransition::none, CameraTransactionResult::success);
        }
        // First valid frame adopts its identity: without this, session_ would stay empty,
        // every frame would look like a world load, and the hotkey branch below (which
        // captures the session) would be unreachable forever.
        session_ = frame.session;
        if (third_person_requested_)
        {
            if (!capture_camera_raw(access, frame.camera, layout, native_snapshot_))
            {
                third_person_requested_ = false; // unreadable preimage: intent cannot survive
                return result(ProfileTransition::none, CameraTransactionResult::capture_failed);
            }
            has_native_snapshot_ = true;
            return apply_third_person(access, layout, frame);
        }
        return result(ProfileTransition::none, CameraTransactionResult::success);
    }

    if (!frame.session.valid() || frame.camera == nullptr)
    {
        return result(ProfileTransition::none, CameraTransactionResult::success);
    }

    if (mode_ == ProfileMode::third_person && !frame.foreground && !frame.toggle_down &&
        !frame.hold_unfocused)
    {
        // Alt-tab / focus loss while our writes are live: hand the camera back
        // immediately (unless hold_unfocused keeps third person across the tab-out).
        return restore_native(access, layout, frame);
    }

    if ((!frame.foreground || faulted_) && !frame.toggle_down)
    {
        return result(ProfileTransition::none, CameraTransactionResult::success);
    }

    // Rig auto-enter: its own path, not the F8 armed latch (an auto-enter edge
    // every tick used to hold toggle_down true forever and jam key_armed_ on).
    if (frame.auto_enter && !frame.toggle_down && mode_ != ProfileMode::third_person &&
        frame.foreground && !faulted_)
    {
        if (!has_native_snapshot_)
        {
            if (!capture_camera_raw(access, frame.camera, layout, native_snapshot_))
            {
                ++dbg_rejected;
                return result(ProfileTransition::rejected_fault, CameraTransactionResult::capture_failed);
            }
            session_ = frame.session;
            has_native_snapshot_ = true;
        }
        return apply_third_person(access, layout, frame);
    }

    if (frame.toggle_down)
    {
        if (!key_armed_)
        {
            key_armed_ = true;
            // v56: discovery can lag the hotkey by minutes. Hold the intent now and
            // let the session-adoption block apply it the moment the camera validates.
            if (frame.camera == nullptr || !frame.session.valid())
            {
                third_person_requested_ = (mode_ != ProfileMode::third_person);
                return result(ProfileTransition::none, CameraTransactionResult::success);
            }
            if (mode_ == ProfileMode::third_person)
            {
                return restore_native(access, layout, frame);
            }
            if (!has_native_snapshot_)
            {
                if (!capture_camera_raw(access, frame.camera, layout, native_snapshot_))
                {
                    ++dbg_rejected;
                    g_last_apply_txn = static_cast<unsigned long long>(static_cast<unsigned>(CameraTransactionResult::capture_failed));
                    return result(ProfileTransition::rejected_fault, CameraTransactionResult::capture_failed);
                }
                session_ = frame.session;
                has_native_snapshot_ = true;
            }
            third_person_requested_ = true;
            return apply_third_person(access, layout, frame);
        }
        return result(ProfileTransition::none, CameraTransactionResult::success);
    }
    key_armed_ = false;
    return result(ProfileTransition::none, CameraTransactionResult::success);
}
}
