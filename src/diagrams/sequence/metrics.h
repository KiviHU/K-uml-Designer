#pragma once

// Distances in a sequence diagram, in world units.

namespace kuml::sequence {

inline constexpr float kTop = 40.0f;        // top edge of the heads, unless they are moved down
inline constexpr float kSnap = 12.0f;       // closer than this, a moved head lines up with another, and
                                            // the end of a resized bar with an event
inline constexpr float kHeadHeight = 32.0f; // one line of text with padding
inline constexpr float kHeadWidth = 100.0f; // at least
inline constexpr float kHeadGap = 40.0f;    // between two heads
inline constexpr float kFirstRow = 38.0f;   // from the heads to the first message

inline constexpr float kRowGap = 30.0f;    // room for the text above a message
inline constexpr float kLoopHeight = 40.0f; // of a message to the same lifeline, unless the user changes it
inline constexpr float kLeastLoopHeight = 15.0f;
inline constexpr float kLoopGap = 15.0f; // above such a message, whose text is beside it
inline constexpr float kLoopWidth = 30.0f;
inline constexpr float kReplyGap = 40.0f;  // from a call to its own reply, unless the user changes it
inline constexpr float kLeastReplyGap = 20.0f;
inline constexpr float kCreateGap = 50.0f; // around a head in the middle of the diagram
inline constexpr float kTail = 60.0f;      // lifeline below the last event, room for the next one
inline constexpr float kMinLine = 200.0f;  // height of an empty lifeline

inline constexpr float kFragmentHeader = 30.0f;
inline constexpr float kTabHeight = 24.0f;
inline constexpr float kOperandTop = 50.0f;    // guard and the text of the first message
inline constexpr float kOperandBottom = 40.0f; // below the last message
inline constexpr float kOperandHeight = 70.0f; // when empty
inline constexpr float kBlockGap = 20.0f;      // around a nested fragment, on all sides
inline constexpr float kUseHeight = 70.0f;

inline constexpr float kBarWidth = 10.0f;
inline constexpr float kBarOffset = 5.0f; // of an execution inside another one
inline constexpr float kBarHeight = 20.0f; // of an execution with a single event
inline constexpr float kFreeBarHeight = 40.0f;
inline constexpr float kBarMargin = 8.0f; // from a bar of free length to the next event
inline constexpr float kCrossSize = 20.0f;
inline constexpr float kLooseLength = 60.0f; // of a lost or found message, at least

} // namespace kuml::sequence
