#pragma once

#ifndef _WIN32
#include <cstdint>

// State shared by host libraries that do not link to each other, the counterpart of the named objects the Windows build uses. The words
// live in libc, which every library already resolves from the process, so each library sees the same ones.
enum class ProcessFlag : std::uint32_t { SafeAvPlayerTransition, BlowInput, DialogueLineActive, DialogueRequest, Count };

extern "C" std::uint32_t* ProcessFlags_nid_no_patch();

inline std::uint32_t& ProcessFlagWord(ProcessFlag flag) { return ProcessFlags_nid_no_patch()[static_cast<std::uint32_t>(flag)]; }

#endif
