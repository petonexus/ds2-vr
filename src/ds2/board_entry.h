#pragma once

#include <atomic>
#include <cstdint>
#include <string>

#include "core/live.h"
#include "decima/camera_look.h"

namespace ds2 {

void StartBoardEntry(const live::Host& host, std::uintptr_t first_person, const std::atomic<std::uint64_t>& room,
                     bool (*controls_available)());
void NoteBoardEntryPress(const void* player, std::uint64_t target, std::uint64_t now);
void NoteBoardEntryRelease(std::uint64_t now);
void CancelBoardEntry();
void ClearBoardEntry();
bool BoardEntryOwnsSteering(const void* mode, std::uint64_t now);
bool BeginBoardEntryCamera(const void* mode, std::uintptr_t first_person, std::uint64_t now);
bool EndBoardEntryCamera(bool completed);
std::uint16_t ReadBoardEntryParameter(live::Original<decima::SubjectiveParameter>& original, void* module, void* blend);
std::string BoardEntryReport();
std::string LastClipReport();  // of any clip, whether the mod left it out or not

}  // namespace ds2
