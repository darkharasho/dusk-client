// In-stream overlay for Dusk: a persistent draggable handle and the
// compact menu it drops down.
//
// This is a fork addition, not upstream Moonlight. It reuses the existing
// overlay pipeline rather than adding a rendering path: every renderer
// already uploads one SDL_Surface per OverlayType and composites it over
// the decoded frame, and nothing in that path assumes the surface holds
// text.
//
// # How the mouse works, and why there is no cursor of our own
//
// While streaming, Moonlight captures the mouse: the cursor is hidden and
// only relative deltas reach us, so there is no pointer to hit-test with.
// The first attempt at this drew a synthetic cursor from accumulated
// deltas. It was a mistake -- it drifted from the real pointer, and any
// moment we stopped receiving motion left it stranded on screen next to
// the system cursor.
//
// So the menu releases mouse capture while it is open and restores it on
// close. Moonlight already has that machinery for unbinding the mouse, and
// it hands back the real system cursor, correctly drawn and positioned by
// the OS, for free. The cost is that with the mouse captured the handle
// cannot be hovered -- there is genuinely nothing to hover with -- so the
// hotkey is the way in, and once the menu is open everything is clickable.
//
// The menu deliberately owns no Session state. Actions are dispatched
// through Session the same way the keyboard shortcuts in
// input/keyboard.cpp are, so there is exactly one place where each action
// is implemented.

#pragma once

#include <QByteArray>

#include "SDL_compat.h"
#include <SDL_ttf.h>

namespace Overlay {

class OverlayManager;

class Menu
{
public:
    explicit Menu(OverlayManager* manager);
    ~Menu();

    bool isMenuOpen() const { return m_MenuOpen; }

    void setMenuOpen(bool open);
    void toggleMenu() { setMenuOpen(!m_MenuOpen); }

    /// Draw the handle, and the menu if it is open.
    void refresh();

    /// Returns true when the menu consumed the key. An open menu swallows
    /// the keyboard entirely rather than letting stray keys through to the
    /// host, which would type into whatever is running over there.
    bool handleKeyEvent(const SDL_KeyboardEvent* event);

    /// Pointer input, in window coordinates. Returns true when the overlay
    /// consumed the event, in which case the caller must not forward it to
    /// the host or act on it itself.
    ///
    /// `usable` is false when the pointer position is meaningless, which is
    /// the case while the mouse is captured in relative mode.
    bool handleMouseMotion(int x, int y, bool usable);
    bool handleMouseButton(int button, bool pressed, int x, int y, bool usable);

    void setWindowSize(int width, int height);

    /// Stream the host's display `index`, counting from zero. The display
    /// picker uses this, and so does Dusk when it asks over the channel.
    void switchHostDisplay(int index);

    /// How many displays the host has, as Dusk heard it from the host.
    /// The picker offers that many, and none at all for a single display.
    void setHostDisplayCount(int count);

    /// Where the video sits inside the output surface, as 0..1 fractions of
    /// it. Renderers report it each frame; it is stored normalised so the
    /// same rect serves both the renderer's display space and window
    /// coordinates, which differ on a HiDPI display.
    void setVideoRect(int x, int y, int w, int h, int surfaceWidth, int surfaceHeight);

    /// Where the handle and menu sit, in a renderer's display space. They
    /// move, unlike the fixed corners the other overlays use, so renderers
    /// ask rather than hardcode.
    void handleOrigin(int displayWidth, int displayHeight, int surfaceWidth,
                      int surfaceHeight, int* x, int* y);
    void menuOrigin(int displayWidth, int displayHeight, int surfaceWidth,
                    int surfaceHeight, int* x, int* y);

    /// Draw a notice card: a line of text in a panel, with an accent bar
    /// down its leading edge and an optional second line under it.
    ///
    /// Returns a surface the caller owns, or nullptr if the font would not
    /// open -- in which case the caller should leave the old text path
    /// alone rather than show nothing.
    ///
    /// `key` is drawn in the accent colour and `detail` after it in grey,
    /// which is how a shortcut and what it does share one line. Either may
    /// be null. `accent` false is the quiet form, for a notice that reports
    /// something ending rather than something taken: no amber anywhere.
    ///
    /// The inset from the corner is transparent padding inside the surface
    /// rather than a position, because every renderer puts this overlay
    /// flush into the bottom-left and teaching eight of them otherwise
    /// would be a far larger change than the look is worth.
    SDL_Surface* renderNotice(const char* text, const char* key,
                              const char* detail, bool accent);

private:
    enum Action {
        ActionStats,
        ActionSwitchDisplay,
        ActionSuper,
        ActionFullScreen,
        ActionReleaseMouse,
        ActionReleaseKeys,
        ActionMinimize,
        ActionOpenDusk,
        ActionDisconnect,
        ActionEndSession,
        ActionMax
    };

    /// What the picker offers when Dusk has not said how many displays
    /// the host has: a host without Dusk, or with one too old to count.
    /// Sunshine switches between up to twelve on Ctrl+Alt+Shift+F1..F12,
    /// and a pick past the last one it has streams that last one.
    static const int k_FallbackDisplayCount = 8;

    /// Rows on the display page, not counting Back.
    int displayCount() const;

    /// The menu has two pages: the actions, and the display picker. A
    /// submenu rather than eight more rows, because the whole point of
    /// this thing is to cover as little of the game as possible.
    enum Page {
        PageMain,
        PageDisplays,
    };

    void repaintHandle();
    void repaintMenu();
    void activate(int index);
    const char* labelFor(int index) const;
    int rowCount() const;

    /// Rows on the main page are actions, minus any that do not apply:
    /// Open Dusk only means something when Dusk launched the stream.
    bool actionShown(int action) const;
    int actionAt(int row) const;
    int rowOf(int action) const;

    /// Press a hotkey on the host.
    ///
    /// Sent rather than typed: Ctrl+Alt+Shift is also Moonlight's own
    /// shortcut prefix, and on macOS the user would have to know that
    /// Option stands in for Alt. Going through the protocol sidesteps both.
    void sendHostHotkey(short keyCode);

    /// Tap Super on the host: the Windows key, which opens its Start menu
    /// and is how someone inside a fullscreen game gets at anything else
    /// running over there.
    ///
    /// A row rather than only a setting, because the setting it would
    /// otherwise be — Dusk's *Send the Windows key to the other machine* —
    /// pays for the key by taking it off the machine you are sitting at for
    /// the length of the stream. This asks for one press and costs nothing
    /// in between, and it still works where keyboard capture does not:
    /// a Mac that has not granted it, a compositor that will not give it up.
    void sendSuper();

    void setEngaged(bool engaged);

    bool openFont();
    void loadPosition();
    void savePosition();

    int menuWidth() const;
    int menuHeight() const;
    bool pointInHandle(int x, int y) const;

    /// The handle's top-left corner within the video, in a space `spaceW` x
    /// `spaceH` wide. One function for drawing and hit-testing alike, so the
    /// two cannot drift apart.
    void anchorIn(int spaceW, int spaceH, int itemW, int itemH, int* x, int* y) const;

    /// The video rect in a space of the given size.
    void videoIn(int spaceW, int spaceH, int* x0, int* y0, int* x1, int* y1) const;
    int itemAtPoint(int x, int y) const;

    void drawRect(SDL_Surface* surface, int x, int y, int w, int h, SDL_Color color);
    void drawText(SDL_Surface* surface, TTF_Font* font, const char* text, int x, int y, SDL_Color color);
    /// Clear the pixels outside a rounded rectangle, so a panel drawn with
    /// square fills ends up with soft corners.
    void roundCorners(SDL_Surface* surface, int x, int y, int w, int h, int radius);

    OverlayManager* m_Manager;

    bool m_MenuOpen;
    Page m_Page;
    /// How many displays the host has; zero until Dusk says.
    int m_HostDisplays;
    int m_Selected;
    bool m_HandleHot;
    bool m_Engaged;

    /// Whether capture was on before the menu took it, so closing restores
    /// what the user had rather than assuming.
    bool m_RestoreCapture;

    /// Whether a left press was ours, so its release is ours too.
    ///
    /// A row that closes the menu leaves the button still down. By the time
    /// it comes up the menu is gone, and without this the release falls
    /// through to the click-to-capture path, which hands the pointer right
    /// back -- which is Release the mouse appearing to do nothing at all.
    bool m_TookLeftPress;

    // Normalised 0..1 anchor for the handle, so it survives a resolution
    // change.
    float m_HandleX;
    float m_HandleY;

    // The video rect, as 0..1 fractions of the output surface. Defaults to
    // the whole of it, which is what a matching aspect ratio gives anyway.
    float m_VideoX0;
    float m_VideoY0;
    float m_VideoX1;
    float m_VideoY1;

    bool m_Dragging;
    bool m_DragMoved;
    int m_DragOffsetX;
    int m_DragOffsetY;

    int m_WindowWidth;
    int m_WindowHeight;

    TTF_Font* m_Font;
    TTF_Font* m_TitleFont;
    /// Larger than the menu's: a notice is read from wherever the player
    /// is sitting, while the menu is read by someone who just clicked it.
    TTF_Font* m_NoticeFont;
    QByteArray m_FontData;
};

}
