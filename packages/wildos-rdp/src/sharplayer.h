#pragma once

#include <QRegion>
#include <QSize>

#include <memory>
#include <vector>

class QWindow;
struct wl_buffer;
struct wl_subsurface;
struct wl_surface;
struct wp_viewport;

// What Windows drew for a window, handed to the compositor at Windows' own
// pixels on a surface of its own laid over the window.
//
// Qt never draws a window at a pixel ratio below 1, so on a screen scaled
// below 100% a window's picture is made at its logical size, larger than
// the screen's pixels, and the compositor shrinks it back. Windows' pixels
// were enlarged into that picture and then shrunk again, and came out
// blurred (#228). Here the compositor gets them as they are and is told the
// logical size they cover, so it puts them on the screen one for one.
class SharpLayer
{
public:
    explicit SharpLayer(QWindow *window);
    ~SharpLayer();
    SharpLayer(const SharpLayer &) = delete;
    SharpLayer &operator=(const SharpLayer &) = delete;

    // Whether the compositor can take it at all (Wayland, with sub-surfaces
    // and viewports).
    static bool available();

    // Shows Windows' picture, `size` pixels of it at `data`, over the window:
    // `scale` of its pixels to a logical unit, cut to the window's `window`
    // logical size. `damage` is what changed since the last call, in the
    // picture's pixels. False when it could not be shown; the window's own
    // picture underneath is all there is then, and hide() should follow.
    bool show(const uchar *data, int stride, QSize size, bool opaque, const QRegion &damage, double scale, QSize window);
    // Takes it off the window, leaving the window's own picture.
    void hide();
    // Lets go of everything; the window's surface is about to go.
    void reset();
    bool shown() const { return m_shown; }

private:
    struct Buffer;
    bool ensure();
    Buffer *buffer(QSize size, bool opaque);

    QWindow *m_window;
    wl_surface *m_parent = nullptr;
    wl_surface *m_surface = nullptr;
    wl_subsurface *m_subsurface = nullptr;
    wp_viewport *m_viewport = nullptr;
    std::vector<std::unique_ptr<Buffer>> m_buffers;
    QSize m_destination;
    bool m_shown = false;
};
