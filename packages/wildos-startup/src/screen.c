/* The screen, through the kernel's framebuffer or the graphics driver itself.
 *
 * At this point of start-up the screen belongs to whichever graphics driver
 * has loaded (the PC's own, at the panel's full size) or, failing that, to
 * the picture the firmware left. Both appear as /dev/fb0. The manager draws
 * into memory and writes each finished frame to it.
 *
 * Written, not mapped: a graphics driver's framebuffer is a copy the driver
 * sends to the screen when told it changed. A write() tells it; changes made
 * through a mapping are only noticed by some drivers.
 *
 * NVIDIA's own driver gives no framebuffer (its console crashes the kernel,
 * so Loomra OS turns it off), and the firmware's picture can be the wrong
 * shape: an RTX 3090 offers a 3840x1080 screen nothing wider than 1024x768,
 * which the screen stretches. When /dev/fb0 is only the firmware's picture
 * and a graphics driver is there, the manager sets the screen's own mode
 * through the driver instead and draws into a buffer of that size.
 */
#include "sm.h"

#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

struct sm_screen {
    int fd, tty;
    unsigned w, h;
    cairo_surface_t *surface;
    /* /dev/fb0 */
    unsigned char *frame;
    size_t frame_size;
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    /* The graphics driver's own screen. */
    bool kms;
    unsigned char *map;
    uint64_t map_size;
    uint32_t pitch, handle, fb_id;
};

static int xioctl(int fd, unsigned long req, void *arg)
{
    int r;
    do
        r = ioctl(fd, req, arg);
    while (r < 0 && (errno == EINTR || errno == EAGAIN));
    return r;
}

static void tty_graphics(struct sm_screen *s)
{
    /* Graphics mode keeps the text console from writing over the picture. */
    s->tty = open("/dev/tty0", O_RDWR | O_CLOEXEC);
    if (s->tty >= 0)
        ioctl(s->tty, KDSETMODE, KD_GRAPHICS);
}

/* The first connected screen on this card, in its preferred mode, on a CRTC
 * that can drive it. Two passes for each list: count, then fetch. */
static bool kms_setup(struct sm_screen *s, int fd)
{
    struct drm_mode_card_res res = {0};
    if (xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) || !res.count_connectors || !res.count_crtcs)
        return false;
    uint32_t *conns = calloc(res.count_connectors, sizeof *conns);
    uint32_t *crtcs = calloc(res.count_crtcs, sizeof *crtcs);
    uint32_t *encs = calloc(res.count_encoders ? res.count_encoders : 1, sizeof *encs);
    res.connector_id_ptr = (uintptr_t)conns;
    res.crtc_id_ptr = (uintptr_t)crtcs;
    res.encoder_id_ptr = (uintptr_t)encs;
    res.count_fbs = 0;
    bool ok = false;
    if (xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res))
        goto out;

    for (uint32_t i = 0; i < res.count_connectors && !ok; i++) {
        struct drm_mode_get_connector c = {.connector_id = conns[i]};
        if (xioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) || c.connection != 1 || !c.count_modes)
            continue;
        uint32_t nmodes = c.count_modes, nencs = c.count_encoders;
        struct drm_mode_modeinfo *modes = calloc(nmodes, sizeof *modes);
        uint32_t *cencs = calloc(nencs ? nencs : 1, sizeof *cencs);
        c.modes_ptr = (uintptr_t)modes;
        c.encoders_ptr = (uintptr_t)cencs;
        c.count_props = 0;
        c.props_ptr = c.prop_values_ptr = 0;
        if (xioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) || !c.count_modes) {
            free(modes);
            free(cencs);
            continue;
        }
        nmodes = c.count_modes < nmodes ? c.count_modes : nmodes;
        nencs = c.count_encoders < nencs ? c.count_encoders : nencs;
        struct drm_mode_modeinfo *mode = &modes[0];
        for (uint32_t m = 0; m < nmodes; m++)
            if (modes[m].type & DRM_MODE_TYPE_PREFERRED) {
                mode = &modes[m];
                break;
            }

        /* The CRTC already lighting this screen, else any free one its
         * encoders can use. */
        uint32_t crtc = 0;
        for (uint32_t e = 0; e < nencs && !crtc; e++) {
            struct drm_mode_get_encoder enc = {.encoder_id = cencs[e]};
            if (xioctl(fd, DRM_IOCTL_MODE_GETENCODER, &enc))
                continue;
            if (enc.encoder_id == c.encoder_id && enc.crtc_id) {
                crtc = enc.crtc_id;
                break;
            }
            for (uint32_t k = 0; k < res.count_crtcs && !crtc; k++)
                if (enc.possible_crtcs & (1u << k))
                    crtc = crtcs[k];
        }

        if (crtc) {
            struct drm_mode_create_dumb dumb = {.width = mode->hdisplay, .height = mode->vdisplay,
                                                .bpp = 32};
            if (!xioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &dumb)) {
                struct drm_mode_fb_cmd fb = {.width = dumb.width, .height = dumb.height,
                                             .pitch = dumb.pitch, .bpp = 32, .depth = 24,
                                             .handle = dumb.handle};
                struct drm_mode_map_dumb map = {.handle = dumb.handle};
                void *p = MAP_FAILED;
                if (!xioctl(fd, DRM_IOCTL_MODE_ADDFB, &fb)
                    && !xioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map))
                    p = mmap(NULL, dumb.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
                             (off_t)map.offset);
                if (p != MAP_FAILED) {
                    memset(p, 0, dumb.size);
                    struct drm_mode_crtc set = {.crtc_id = crtc, .fb_id = fb.fb_id,
                                                .set_connectors_ptr = (uintptr_t)&conns[i],
                                                .count_connectors = 1, .mode = *mode,
                                                .mode_valid = 1};
                    if (!xioctl(fd, DRM_IOCTL_MODE_SETCRTC, &set)) {
                        s->map = p;
                        s->map_size = dumb.size;
                        s->pitch = dumb.pitch;
                        s->handle = dumb.handle;
                        s->fb_id = fb.fb_id;
                        s->w = mode->hdisplay;
                        s->h = mode->vdisplay;
                        ok = true;
                    } else {
                        munmap(p, dumb.size);
                    }
                }
                if (!ok) {
                    if (fb.fb_id)
                        xioctl(fd, DRM_IOCTL_MODE_RMFB, &fb.fb_id);
                    struct drm_mode_destroy_dumb d = {.handle = dumb.handle};
                    xioctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
                }
            }
        }
        free(modes);
        free(cencs);
    }
out:
    free(conns);
    free(crtcs);
    free(encs);
    return ok;
}

/* A card that is a graphics driver's own (not simpledrm's copy of the
 * firmware's picture), with a screen connected. */
static bool kms_open(struct sm_screen *s)
{
    for (int tries = 0; tries < 10; tries++) {
        for (int n = 0; n < 8; n++) {
            char path[32];
            snprintf(path, sizeof path, "/dev/dri/card%d", n);
            int fd = open(path, O_RDWR | O_CLOEXEC);
            if (fd < 0)
                continue;
            char name[64] = "";
            struct drm_version v = {.name = name, .name_len = sizeof name - 1};
            struct drm_get_cap cap = {.capability = DRM_CAP_DUMB_BUFFER};
            if (!xioctl(fd, DRM_IOCTL_VERSION, &v) && strcmp(name, "simpledrm")
                && !xioctl(fd, DRM_IOCTL_GET_CAP, &cap) && cap.value
                && kms_setup(s, fd)) {
                s->fd = fd;
                s->kms = true;
                fprintf(stderr, "screen: %s %ux%u, set by the manager\n", name, s->w, s->h);
                return true;
            }
            close(fd);
        }
        usleep(100000);
    }
    return false;
}

/* The picture the firmware left, which is all /dev/fb0 is when no driver
 * that gives one has loaded. */
static bool fb_is_firmware(const char *id)
{
    return !strcmp(id, "EFI VGA") || !strcmp(id, "VESA VGA") || !strncmp(id, "simple", 6);
}

static bool fb_open(struct sm_screen *s)
{
    /* The driver's screen can register a moment after the driver does. */
    for (int tries = 0; tries < 30 && s->fd < 0; tries++) {
        s->fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
        if (s->fd < 0)
            usleep(100000);
    }
    if (s->fd < 0 || ioctl(s->fd, FBIOGET_VSCREENINFO, &s->var)
        || ioctl(s->fd, FBIOGET_FSCREENINFO, &s->fix)
        || (s->var.bits_per_pixel != 32 && s->var.bits_per_pixel != 16)) {
        if (s->fd >= 0)
            close(s->fd);
        s->fd = -1;
        return false;
    }
    return true;
}

struct sm_screen *sm_screen_open(void)
{
    struct sm_screen *s = calloc(1, sizeof *s);
    s->fd = -1;
    s->tty = -1;
    bool fb = fb_open(s);
    if ((!fb || fb_is_firmware(s->fix.id)) && access("/dev/dri", F_OK) == 0) {
        int fb_fd = s->fd;
        s->fd = -1;
        if (kms_open(s)) {
            if (fb_fd >= 0)
                close(fb_fd);
            tty_graphics(s);
            s->surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, (int)s->w, (int)s->h);
            return s;
        }
        s->fd = fb_fd;
    }
    if (!fb) {
        free(s);
        return NULL;
    }
    s->w = s->var.xres;
    s->h = s->var.yres;
    s->frame_size = (size_t)s->fix.line_length * s->var.yres;
    s->frame = calloc(1, s->frame_size);
    /* In the start-up log, for telling which screen a report is about. */
    fprintf(stderr, "screen: %s %ux%u, %u bits\n", s->fix.id, s->var.xres, s->var.yres,
            s->var.bits_per_pixel);
    tty_graphics(s);
    s->surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, (int)s->w, (int)s->h);
    return s;
}

cairo_surface_t *sm_screen_surface(struct sm_screen *s)
{
    return s->surface;
}

static void kms_present(struct sm_screen *s, const unsigned char *src, int stride)
{
    for (unsigned y = 0; y < s->h; y++)
        memcpy(s->map + (size_t)y * s->pitch, src + (size_t)y * stride, (size_t)s->w * 4);
    /* Drivers that keep a copy of the buffer are told it changed; the rest
     * show it as it is and refuse the call. */
    struct drm_mode_fb_dirty_cmd dirty = {.fb_id = s->fb_id};
    xioctl(s->fd, DRM_IOCTL_MODE_DIRTYFB, &dirty);
}

void sm_screen_present(struct sm_screen *s)
{
    cairo_surface_flush(s->surface);
    const unsigned char *src = cairo_image_surface_get_data(s->surface);
    int stride = cairo_image_surface_get_stride(s->surface);
    if (s->kms) {
        kms_present(s, src, stride);
        return;
    }
    unsigned char *dst = s->frame;
    bool same = s->var.bits_per_pixel == 32 && s->var.red.offset == 16 && s->var.blue.offset == 0;
    for (unsigned y = 0; y < s->var.yres; y++) {
        const uint32_t *in = (const uint32_t *)(src + (size_t)y * stride);
        unsigned char *row = dst + (size_t)y * s->fix.line_length
                           + (size_t)s->var.xoffset * (s->var.bits_per_pixel / 8);
        if (same) {
            memcpy(row, in, (size_t)s->var.xres * 4);
        } else if (s->var.bits_per_pixel == 32) {
            uint32_t *out = (uint32_t *)row;
            for (unsigned x = 0; x < s->var.xres; x++)
                out[x] = ((in[x] >> 16 & 255) << s->var.red.offset)
                       | ((in[x] >> 8 & 255) << s->var.green.offset)
                       | ((in[x] & 255) << s->var.blue.offset);
        } else {
            uint16_t *out = (uint16_t *)row;
            for (unsigned x = 0; x < s->var.xres; x++)
                out[x] = (uint16_t)(((in[x] >> 19 & 31) << 11) | ((in[x] >> 10 & 63) << 5)
                                    | (in[x] >> 3 & 31));
        }
    }
    off_t at = (off_t)s->var.yoffset * s->fix.line_length;
    for (size_t done = 0; done < s->frame_size;) {
        ssize_t n = pwrite(s->fd, s->frame + done, s->frame_size - done, at + (off_t)done);
        if (n <= 0)
            break;
        done += (size_t)n;
    }
}

/* `text` hands the screen back to the text console; without it the last
 * frame stays up for the boot screen to take over from. The driver's
 * screen goes dark when the manager lets go of it, until the boot screen
 * sets its own. */
void sm_screen_close(struct sm_screen *s, bool text)
{
    cairo_surface_destroy(s->surface);
    free(s->frame);
    if (s->kms) {
        munmap(s->map, s->map_size);
        xioctl(s->fd, DRM_IOCTL_MODE_RMFB, &s->fb_id);
        struct drm_mode_destroy_dumb d = {.handle = s->handle};
        xioctl(s->fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
    }
    if (s->tty >= 0) {
        if (text)
            ioctl(s->tty, KDSETMODE, KD_TEXT);
        close(s->tty);
    }
    close(s->fd);
    free(s);
}
