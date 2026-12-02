#pragma once
// fs_motion.h — the transitions of the launcher's Sala pages (docs/DESIGN.md
// section 12): a page fades in when it changes, a dialog rises over the page it
// came from and fades away from it, and one focus ring glides between controls.
//
// Only the picture moves. Input, focus and what a press does are Dear ImGui's
// and happen at once: nothing here waits for an animation, delays an action or
// takes part in one. A closed dialog fades as a copy of its last frame that
// cannot be clicked or focused.
//
// While the focus is moving, the launcher's loop is woken after each frame so
// that it draws at the display's rate instead of pausing for input first.

#include <memory>

namespace fsr::motion {

// Wakes the launcher's loop, so that the next frame is drawn as soon as the
// display allows. For a picture that moves by itself.
void wake_loop();

class Motion {
public:
    // `wake`: wake the launcher's loop while the focus moves. The pause menu draws
    // inside the game's window, which presents every frame anyway.
    explicit Motion(bool wake = true);
    ~Motion();
    Motion(const Motion&) = delete;
    Motion& operator=(const Motion&) = delete;

    // In the launcher's window, before the pages draw: from here to end() Dear
    // ImGui's own focus outline is hidden, for the ring to replace it.
    void begin();
    // The page this frame draws; another one than last frame's fades in.
    void page(int key);
    // How lit (0..1) a control that draws its own highlight is, going to `on`.
    float highlight(const char* name, bool on);
    // The last item marks its own focus: the ring fades out as it gets there.
    void own_mark();
    // Where the underline of the active tab is, going to tab `tab` at `x`.
    float underline(int tab, float x);
    // Once everything is drawn.
    void end();

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace fsr::motion
