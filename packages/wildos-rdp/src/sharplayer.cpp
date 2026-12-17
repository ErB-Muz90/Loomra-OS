#include "sharplayer.h"

#include "wayland.h"

#include <QRect>

#include <wayland-client.h>

#include "viewporter-client-protocol.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

namespace
{
// Two are enough when the compositor keeps up; a third covers one that is
// still on screen while the next frame comes.
constexpr size_t maxBuffers = 3;
}

struct SharpLayer::Buffer {
    wl_buffer *buffer = nullptr;
    uchar *map = nullptr;
    size_t bytes = 0;
    QSize size;
    int stride = 0;
    bool opaque = true;
    // Held by the compositor until it lets go.
    bool busy = false;
    // What it still lacks of the latest picture.
    QRegion stale;

    ~Buffer()
    {
        if (buffer) {
            wl_buffer_destroy(buffer);
        }
        if (map) {
            munmap(map, bytes);
        }
    }

    static void released(void *data, wl_buffer *)
    {
        static_cast<Buffer *>(data)->busy = false;
    }
};

SharpLayer::SharpLayer(QWindow *window)
    : m_window(window)
{
}

SharpLayer::~SharpLayer()
{
    reset();
}

bool SharpLayer::available()
{
    const WaylandExtras &w = WaylandExtras::instance();
    return w.display() && w.compositor() && w.subcompositor() && w.viewporter() && w.shm();
}

bool SharpLayer::ensure()
{
    if (!available()) {
        return false;
    }
    WaylandExtras &w = WaylandExtras::instance();
    wl_surface *parent = w.surface(m_window);
    if (!parent) {
        reset();
        return false;
    }
    if (parent == m_parent && m_surface) {
        return true;
    }
    reset();
    m_parent = parent;
    m_surface = wl_compositor_create_surface(w.compositor());
    m_subsurface = wl_subcompositor_get_subsurface(w.subcompositor(), m_surface, parent);
    // Its own frames go to the screen as they come, not with the window's.
    wl_subsurface_set_desync(m_subsurface);
    // Clicks and the pointer go through to the window under it.
    wl_region *none = wl_compositor_create_region(w.compositor());
    wl_surface_set_input_region(m_surface, none);
    wl_region_destroy(none);
    m_viewport = wp_viewporter_get_viewport(w.viewporter(), m_surface);
    return true;
}

SharpLayer::Buffer *SharpLayer::buffer(QSize size, bool opaque)
{
    for (auto it = m_buffers.begin(); it != m_buffers.end();) {
        Buffer *b = it->get();
        if (b->size != size || b->opaque != opaque) {
            if (!b->busy) {
                it = m_buffers.erase(it);
                continue;
            }
        } else if (!b->busy) {
            return b;
        }
        ++it;
    }
    if (m_buffers.size() >= maxBuffers) {
        return nullptr;
    }
    auto b = std::make_unique<Buffer>();
    b->size = size;
    b->opaque = opaque;
    b->stride = size.width() * 4;
    b->bytes = size_t(b->stride) * size_t(size.height());
    const int fd = memfd_create("wildos-rdp-window", MFD_CLOEXEC);
    if (fd < 0) {
        return nullptr;
    }
    if (ftruncate(fd, off_t(b->bytes)) != 0) {
        close(fd);
        return nullptr;
    }
    void *map = mmap(nullptr, b->bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        close(fd);
        return nullptr;
    }
    b->map = static_cast<uchar *>(map);
    wl_shm_pool *pool = wl_shm_create_pool(WaylandExtras::instance().shm(), fd, int32_t(b->bytes));
    b->buffer = wl_shm_pool_create_buffer(pool, 0, size.width(), size.height(), b->stride,
                                          opaque ? WL_SHM_FORMAT_XRGB8888 : WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    static const wl_buffer_listener listener = {Buffer::released};
    wl_buffer_add_listener(b->buffer, &listener, b.get());
    b->stale = QRect(QPoint(0, 0), size);
    m_buffers.push_back(std::move(b));
    return m_buffers.back().get();
}

bool SharpLayer::show(const uchar *data, int stride, QSize size, bool opaque, const QRegion &damage, double scale, QSize window)
{
    if (!data || size.isEmpty() || window.isEmpty() || scale <= 0 || !ensure()) {
        return false;
    }
    Buffer *b = buffer(size, opaque);
    if (!b) {
        return false;
    }
    const QRect all(QPoint(0, 0), size);
    const QRegion changed = m_shown ? damage.intersected(all) : QRegion(all);
    for (auto &other : m_buffers) {
        if (other.get() != b) {
            other->stale += changed;
        }
    }
    const QRegion copy = b->stale + changed;
    for (const QRect &r : copy) {
        for (int y = r.top(); y <= r.bottom(); ++y) {
            std::memcpy(b->map + qsizetype(y) * b->stride + qsizetype(r.left()) * 4, data + qsizetype(y) * stride + qsizetype(r.left()) * 4,
                        size_t(r.width()) * 4);
        }
    }
    b->stale = QRegion();

    // The picture covers the same logical size the window's own picture of
    // it does, cut where the window ends (a window just made smaller than
    // what Windows last drew).
    const QSize destination(std::clamp(int(std::lround(size.width() / scale)), 1, window.width()),
                            std::clamp(int(std::lround(size.height() / scale)), 1, window.height()));
    const double sourceWidth = std::min(double(size.width()), destination.width() * scale);
    const double sourceHeight = std::min(double(size.height()), destination.height() * scale);
    wp_viewport_set_source(m_viewport, wl_fixed_from_int(0), wl_fixed_from_int(0), wl_fixed_from_double(sourceWidth),
                           wl_fixed_from_double(sourceHeight));
    wp_viewport_set_destination(m_viewport, destination.width(), destination.height());
    if (destination != m_destination || !m_shown) {
        WaylandExtras &w = WaylandExtras::instance();
        wl_region *region = wl_compositor_create_region(w.compositor());
        if (opaque) {
            wl_region_add(region, 0, 0, destination.width(), destination.height());
        }
        wl_surface_set_opaque_region(m_surface, region);
        wl_region_destroy(region);
        m_destination = destination;
    }
    wl_surface_attach(m_surface, b->buffer, 0, 0);
    for (const QRect &r : changed) {
        wl_surface_damage_buffer(m_surface, r.x(), r.y(), r.width(), r.height());
    }
    b->busy = true;
    wl_surface_commit(m_surface);
    wl_display_flush(WaylandExtras::instance().display());
    m_shown = true;
    return true;
}

void SharpLayer::hide()
{
    if (!m_shown) {
        return;
    }
    m_shown = false;
    if (m_surface) {
        wl_surface_attach(m_surface, nullptr, 0, 0);
        wl_surface_commit(m_surface);
        wl_display_flush(WaylandExtras::instance().display());
    }
}

void SharpLayer::reset()
{
    if (m_viewport) {
        wp_viewport_destroy(m_viewport);
        m_viewport = nullptr;
    }
    if (m_subsurface) {
        wl_subsurface_destroy(m_subsurface);
        m_subsurface = nullptr;
    }
    if (m_surface) {
        wl_surface_destroy(m_surface);
        m_surface = nullptr;
    }
    m_buffers.clear();
    m_parent = nullptr;
    m_destination = QSize();
    m_shown = false;
}
