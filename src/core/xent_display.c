#include "xent/xent_display.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct XentDlPathSeg {
	uint32_t verb_off;
	uint32_t verb_len;
	uint32_t float_off;
	uint32_t float_len;
} XentDlPathSeg;

typedef struct XentDlWireHeader {
	uint32_t magic;
	uint32_t version;
	uint32_t ncmd;
	uint32_t strings_len;
	uint32_t npath;
	uint32_t verbs_len;
	uint32_t floats_len;
	uint32_t reserved;
} XentDlWireHeader;

#define XENT_DL_WIRE_MAGIC   0x314c4458u
#define XENT_DL_WIRE_VERSION 1u

struct XentDlBuilder {
	XentDlCmd     *cmds;
	uint32_t       count;
	uint32_t       capacity;
	char          *strings;
	uint32_t       strings_len;
	uint32_t       strings_cap;
	XentDlPathSeg *paths;
	uint32_t       npath;
	uint32_t       path_cap;
	uint8_t       *verbs;
	uint32_t       verbs_len;
	uint32_t       verbs_cap;
	float         *floats;
	uint32_t       floats_len;
	uint32_t       floats_cap;
	uint32_t       open_path;
	int32_t        clip_depth;
	int32_t        transform_depth;
	int32_t        opacity_depth;
};

struct XentDl {
	XentDlCmd     *cmds;
	uint32_t       count;
	char          *strings;
	uint32_t       strings_len;
	XentDlPathSeg *paths;
	uint32_t       npath;
	uint8_t       *verbs;
	uint32_t       verbs_len;
	float         *floats;
	uint32_t       floats_len;
};

XentDlBuilder *xent_dl_begin(void) {
	XentDlBuilder *b = ( XentDlBuilder * ) calloc(1, sizeof(XentDlBuilder));
	if (b) b->open_path = UINT32_MAX;
	return b;
}

void xent_dl_abort(XentDlBuilder *b) {
	if (!b) return;
	free(b->cmds);
	free(b->strings);
	free(b->paths);
	free(b->verbs);
	free(b->floats);
	free(b);
}

static bool display_finite(float v) { return isfinite(( double ) v) != 0; }

static bool display_finite_rect(XentRect r) {
	return display_finite(r.x)
	    && display_finite(r.y)
	    && display_finite(r.w)
	    && display_finite(r.h)
	    && r.w >= 0.0f
	    && r.h >= 0.0f;
}

static bool display_has_area(XentRect r) { return r.w > 0.0f && r.h > 0.0f; }

static bool display_finite_affine(XentAffine2 const *m) {
	return display_finite(m->m00)
	    && display_finite(m->m01)
	    && display_finite(m->m02)
	    && display_finite(m->m10)
	    && display_finite(m->m11)
	    && display_finite(m->m12);
}

static bool display_cap_ok(XentStrokeCap cap) { return ( unsigned ) cap <= ( unsigned ) XENT_STROKE_CAP_TRIANGLE; }

static bool display_join_ok(XentStrokeJoin join) { return ( unsigned ) join <= ( unsigned ) XENT_STROKE_JOIN_ROUND; }

static bool display_fill_ok(XentFillRule rule) { return ( unsigned ) rule <= ( unsigned ) XENT_FILL_NONZERO; }

static bool display_reserve_cmds(XentDlBuilder *b) {
	if (b->count < b->capacity) return true;
	uint32_t new_cap = b->capacity ? b->capacity * 2u : 32u;
	if (new_cap <= b->capacity) return false;
	XentDlCmd *n = ( XentDlCmd * ) realloc(b->cmds, sizeof(*n) * ( size_t ) new_cap);
	if (!n) return false;
	b->cmds     = n;
	b->capacity = new_cap;
	return true;
}

static bool display_push(XentDlBuilder *b, XentDlCmd cmd) {
	if (!b || !display_reserve_cmds(b)) return false;
	b->cmds [b->count++] = cmd;
	return true;
}

static uint32_t display_next_string_cap(uint32_t cap, uint32_t needed) {
	uint32_t new_cap = cap ? cap * 2u : 64u;
	while (new_cap < needed) {
		if (new_cap > UINT32_MAX / 2u) return 0u;
		new_cap *= 2u;
	}
	return new_cap;
}

static bool display_grow_strings(XentDlBuilder *b, uint32_t end) {
	if (end <= b->strings_cap) return true;
	uint32_t new_cap = display_next_string_cap(b->strings_cap, end);
	if (new_cap == 0u) return false;
	char *n = ( char * ) realloc(b->strings, ( size_t ) new_cap);
	if (!n) return false;
	b->strings     = n;
	b->strings_cap = new_cap;
	return true;
}

static bool display_append_string(XentDlBuilder *b, char const *utf8, uint32_t *out_off, uint32_t *out_len) {
	size_t len = utf8 ? strlen(utf8) : 0u;
	if (len > UINT32_MAX) return false;
	uint32_t need = ( uint32_t ) len;
	if (b->strings_len > UINT32_MAX - need - 1u) return false;
	uint32_t end = b->strings_len + need + 1u;
	if (!display_grow_strings(b, end)) return false;
	if (need) memcpy(b->strings + b->strings_len, utf8, ( size_t ) need);
	b->strings [b->strings_len + need] = '\0';
	*out_off                           = b->strings_len;
	*out_len                           = need;
	b->strings_len                     = end;
	return true;
}

bool xent_dl_fillrect(XentDlBuilder *b, XentRect rect, XentColor color) {
	if (!display_finite_rect(rect)) return false;
	if (!display_has_area(rect)) return true;
	XentDlCmd cmd    = {.op = XENT_DL_FILLRECT};
	cmd.u.geom.rect  = rect;
	cmd.u.geom.color = color;
	return display_push(b, cmd);
}

bool xent_dl_strokerect(XentDlBuilder *b, XentRect rect, XentColor color, float width) {
	if (!display_finite_rect(rect) || !display_finite(width) || width < 0.0f) return false;
	if (!display_has_area(rect) || width == 0.0f) return true;
	XentDlCmd cmd           = {.op = XENT_DL_STROKERECT};
	cmd.u.geom.rect         = rect;
	cmd.u.geom.color        = color;
	cmd.u.geom.stroke_width = width;
	return display_push(b, cmd);
}

bool xent_dl_fillrrect(XentDlBuilder *b, XentRect rect, float radius, XentColor color) {
	if (!display_finite_rect(rect) || !display_finite(radius) || radius < 0.0f) return false;
	if (!display_has_area(rect)) return true;
	XentDlCmd cmd     = {.op = XENT_DL_FILLRRECT};
	cmd.u.geom.rect   = rect;
	cmd.u.geom.color  = color;
	cmd.u.geom.radius = radius;
	return display_push(b, cmd);
}

bool xent_dl_strokerrect(XentDlBuilder *b, XentRect rect, float radius, XentColor color, float width) {
	if (!display_finite_rect(rect)
	    || !display_finite(radius)
	    || radius < 0.0f
	    || !display_finite(width)
	    || width < 0.0f)
		return false;
	if (!display_has_area(rect) || width == 0.0f) return true;
	XentDlCmd cmd           = {.op = XENT_DL_STROKERRECT};
	cmd.u.geom.rect         = rect;
	cmd.u.geom.color        = color;
	cmd.u.geom.radius       = radius;
	cmd.u.geom.stroke_width = width;
	return display_push(b, cmd);
}

bool xent_dl_drawtextstyle(
  XentDlBuilder *b, XentRect bounds, char const *utf8, XentTextStyle const *style, XentColor color
) {
	if (!b || !style || !display_finite_rect(bounds) || !display_finite(style->font_size) || style->font_size <= 0.0f)
		return false;
	if (style->h_align > 2u || style->v_align > 2u) return false;
	if (style->trim > XENT_TEXT_TRIM_PATH_ELLIPSIS) return false;
	if (( unsigned ) style->slant > ( unsigned ) XENT_FONT_SLANT_OBLIQUE || style->decorations > 3u) return false;
	uint32_t off = 0u, len = 0u;
	if (!display_append_string(b, utf8, &off, &len)) return false;
	uint32_t font_off = 0u, font_len = 0u;
	if (style->font_family
	    && style->font_family [0]
	    && !display_append_string(b, style->font_family, &font_off, &font_len))
		return false;
	uint32_t locale_off = 0u, locale_len = 0u;
	if (style->locale && style->locale [0] && !display_append_string(b, style->locale, &locale_off, &locale_len))
		return false;
	XentDlCmd cmd            = {.op = XENT_DL_DRAWTEXT};
	cmd.u.text.bounds        = bounds;
	cmd.u.text.text_offset   = off;
	cmd.u.text.text_len      = len;
	cmd.u.text.font_offset   = font_off;
	cmd.u.text.font_len      = font_len;
	cmd.u.text.locale_offset = locale_off;
	cmd.u.text.locale_len    = locale_len;
	cmd.u.text.font_size     = style->font_size;
	cmd.u.text.font_weight   = style->font_weight;
	cmd.u.text.h_align       = style->h_align;
	cmd.u.text.v_align       = style->v_align;
	cmd.u.text.flags         = style->flags;
	cmd.u.text.max_lines     = style->max_lines;
	cmd.u.text.trim          = ( uint8_t ) style->trim;
	cmd.u.text.style = ( uint8_t ) ((( unsigned ) style->slant & 3u) | ((( unsigned ) style->decorations & 3u) << 2));
	cmd.u.text.color = color;
	return display_push(b, cmd);
}

bool xent_dl_drawtext(
  XentDlBuilder *b, XentRect bounds, char const *utf8, float font_size, uint16_t font_weight, XentColor color
) {
	XentTextStyle style = {.font_size = font_size, .font_weight = font_weight};
	return xent_dl_drawtextstyle(b, bounds, utf8, &style, color);
}

bool xent_dl_drawimg(XentDlBuilder *b, XentRect bounds, XentResourceId image, XentImageFit stretch) {
	return xent_dl_drawframe(b, bounds, image, stretch, 0u, (XentInsets) {0});
}

bool xent_dl_drawframe(
  XentDlBuilder *b, XentRect bounds, XentResourceId image, XentImageFit stretch, uint32_t frame, XentInsets nine
) {
	if (image == XENT_RESOURCE_INVALID || !display_finite_rect(bounds)) return false;
	XentDlCmd cmd       = {.op = XENT_DL_DRAWIMG};
	cmd.u.image.bounds  = bounds;
	cmd.u.image.image   = image;
	cmd.u.image.stretch = stretch;
	cmd.u.image.frame   = frame;
	cmd.u.image.nine    = nine;
	return display_push(b, cmd);
}

bool xent_dl_pushcliprect(XentDlBuilder *b, XentRect rect) {
	if (!b || !display_finite_rect(rect)) return false;
	XentDlCmd cmd   = {.op = XENT_DL_PUSHCLIP_RECT};
	cmd.u.geom.rect = rect;
	if (!display_push(b, cmd)) return false;
	b->clip_depth++;
	return true;
}

bool xent_dl_pushcliprrect(XentDlBuilder *b, XentRect rect, float radius) {
	if (!b || !display_finite_rect(rect) || !display_finite(radius) || radius < 0.0f) return false;
	XentDlCmd cmd     = {.op = XENT_DL_PUSHCLIP_RRECT};
	cmd.u.geom.rect   = rect;
	cmd.u.geom.radius = radius;
	if (!display_push(b, cmd)) return false;
	b->clip_depth++;
	return true;
}

bool xent_dl_popclip(XentDlBuilder *b) {
	if (!b || b->clip_depth <= 0) return false;
	XentDlCmd cmd = {.op = XENT_DL_POPCLIP};
	if (!display_push(b, cmd)) return false;
	b->clip_depth--;
	return true;
}

bool xent_dl_pushtransform(XentDlBuilder *b, XentAffine2 m) {
	if (!b || !display_finite_affine(&m)) return false;
	XentDlCmd cmd     = {.op = XENT_DL_PUSHTRANSFORM};
	cmd.u.transform.m = m;
	if (!display_push(b, cmd)) return false;
	b->transform_depth++;
	return true;
}

bool xent_dl_poptransform(XentDlBuilder *b) {
	if (!b || b->transform_depth <= 0) return false;
	XentDlCmd cmd = {.op = XENT_DL_POPTRANSFORM};
	if (!display_push(b, cmd)) return false;
	b->transform_depth--;
	return true;
}

bool xent_dl_pushopacity(XentDlBuilder *b, float opacity) {
	if (!b || !display_finite(opacity) || opacity < 0.0f || opacity > 1.0f) return false;
	XentDlCmd cmd         = {.op = XENT_DL_PUSHOPACITY};
	cmd.u.opacity.opacity = opacity;
	if (!display_push(b, cmd)) return false;
	b->opacity_depth++;
	return true;
}

bool xent_dl_popopacity(XentDlBuilder *b) {
	if (!b || b->opacity_depth <= 0) return false;
	XentDlCmd cmd = {.op = XENT_DL_POPOPACITY};
	if (!display_push(b, cmd)) return false;
	b->opacity_depth--;
	return true;
}

bool xent_dl_fillellipse(XentDlBuilder *b, XentRect bounds, XentColor color) {
	if (!display_finite_rect(bounds)) return false;
	XentDlCmd cmd        = {.op = XENT_DL_FILLELLIPSE};
	cmd.u.ellipse.bounds = bounds;
	cmd.u.ellipse.color  = color;
	return display_push(b, cmd);
}

bool xent_dl_strokeellipse(XentDlBuilder *b, XentRect bounds, XentColor color, float width, XentStrokeCap cap) {
	if (!display_finite_rect(bounds) || !display_finite(width) || width < 0.0f || !display_cap_ok(cap)) return false;
	XentDlCmd cmd              = {.op = XENT_DL_STROKEELLIPSE};
	cmd.u.ellipse.bounds       = bounds;
	cmd.u.ellipse.color        = color;
	cmd.u.ellipse.stroke_width = width;
	cmd.u.ellipse.cap          = cap;
	return display_push(b, cmd);
}

bool xent_dl_strokearc(
  XentDlBuilder *b, XentRect bounds, float start_deg, float sweep_deg, XentColor color, float width, XentStrokeCap cap
) {
	if (!display_finite_rect(bounds)
	    || !display_finite(start_deg)
	    || !display_finite(sweep_deg)
	    || !display_finite(width)
	    || width < 0.0f
	    || !display_cap_ok(cap))
		return false;
	XentDlCmd cmd          = {.op = XENT_DL_STROKEARC};
	cmd.u.arc.bounds       = bounds;
	cmd.u.arc.start_deg    = start_deg;
	cmd.u.arc.sweep_deg    = sweep_deg;
	cmd.u.arc.color        = color;
	cmd.u.arc.stroke_width = width;
	cmd.u.arc.cap          = cap;
	return display_push(b, cmd);
}

bool xent_dl_strokeline(
  XentDlBuilder *b, float x0, float y0, float x1, float y1, XentColor color, float width, XentStrokeCap cap
) {
	if (!display_finite(x0)
	    || !display_finite(y0)
	    || !display_finite(x1)
	    || !display_finite(y1)
	    || !display_finite(width)
	    || width < 0.0f
	    || !display_cap_ok(cap))
		return false;
	XentDlCmd cmd           = {.op = XENT_DL_STROKELINE};
	cmd.u.line.x0           = x0;
	cmd.u.line.y0           = y0;
	cmd.u.line.x1           = x1;
	cmd.u.line.y1           = y1;
	cmd.u.line.color        = color;
	cmd.u.line.stroke_width = width;
	cmd.u.line.cap          = cap;
	return display_push(b, cmd);
}

bool xent_dl_pushclipellipse(XentDlBuilder *b, XentRect bounds) {
	if (!b || !display_finite_rect(bounds)) return false;
	XentDlCmd cmd        = {.op = XENT_DL_PUSHCLIP_ELLIPSE};
	cmd.u.ellipse.bounds = bounds;
	if (!display_push(b, cmd)) return false;
	b->clip_depth++;
	return true;
}

bool xent_dl_fillshape(XentDlBuilder *b, XentResourceId shape, XentRect bounds, XentColor color) {
	if (shape == XENT_RESOURCE_INVALID || !display_finite_rect(bounds)) return false;
	XentDlCmd cmd      = {.op = XENT_DL_FILLSHAPE};
	cmd.u.shape.bounds = bounds;
	cmd.u.shape.shape  = shape;
	cmd.u.shape.color  = color;
	return display_push(b, cmd);
}

bool xent_dl_filltri(XentDlBuilder *b, float x0, float y0, float x1, float y1, float x2, float y2, XentColor color) {
	if (!display_finite(x0)
	    || !display_finite(y0)
	    || !display_finite(x1)
	    || !display_finite(y1)
	    || !display_finite(x2)
	    || !display_finite(y2))
		return false;
	XentDlCmd cmd   = {.op = XENT_DL_FILLTRI};
	cmd.u.tri.x0    = x0;
	cmd.u.tri.y0    = y0;
	cmd.u.tri.x1    = x1;
	cmd.u.tri.y1    = y1;
	cmd.u.tri.x2    = x2;
	cmd.u.tri.y2    = y2;
	cmd.u.tri.color = color;
	return display_push(b, cmd);
}

static bool display_linear_axis_ok(float x0, float y0, float x1, float y1) {
	return display_finite(x0) && display_finite(y0) && display_finite(x1) && display_finite(y1);
}

bool xent_dl_strokerrectgrad(XentDlBuilder *b, XentRect rect, float radius, float width, XentLinearGrad const *grad) {
	if (!grad
	    || !display_finite_rect(rect)
	    || !display_finite(radius)
	    || radius < 0.0f
	    || !display_finite(width)
	    || width < 0.0f
	    || !display_linear_axis_ok(grad->x0, grad->y0, grad->x1, grad->y1)
	    || !display_finite(grad->s0)
	    || !display_finite(grad->s1))
		return false;
	XentDlCmd cmd             = {.op = XENT_DL_STROKERRECT_GRAD};
	cmd.u.linear.rect         = rect;
	cmd.u.linear.radius       = radius;
	cmd.u.linear.stroke_width = width;
	cmd.u.linear.x0           = grad->x0;
	cmd.u.linear.y0           = grad->y0;
	cmd.u.linear.x1           = grad->x1;
	cmd.u.linear.y1           = grad->y1;
	cmd.u.linear.s0           = grad->s0;
	cmd.u.linear.s1           = grad->s1;
	cmd.u.linear.c0           = grad->c0;
	cmd.u.linear.c1           = grad->c1;
	return display_push(b, cmd);
}

bool xent_dl_fillrectgrad(XentDlBuilder *b, XentRect rect, XentLinearGrad const *grad) {
	if (!grad
	    || !display_finite_rect(rect)
	    || !display_linear_axis_ok(grad->x0, grad->y0, grad->x1, grad->y1)
	    || !display_finite(grad->s0)
	    || !display_finite(grad->s1))
		return false;
	XentDlCmd cmd             = {.op = XENT_DL_FILLRECT_GRAD};
	cmd.u.linear.rect         = rect;
	cmd.u.linear.radius       = 0.0f;
	cmd.u.linear.stroke_width = 0.0f;
	cmd.u.linear.x0           = grad->x0;
	cmd.u.linear.y0           = grad->y0;
	cmd.u.linear.x1           = grad->x1;
	cmd.u.linear.y1           = grad->y1;
	cmd.u.linear.s0           = grad->s0;
	cmd.u.linear.s1           = grad->s1;
	cmd.u.linear.c0           = grad->c0;
	cmd.u.linear.c1           = grad->c1;
	return display_push(b, cmd);
}

bool xent_dl_fillrrectxy(XentDlBuilder *b, XentRect rect, float rx, float ry, XentColor color) {
	if (!display_finite_rect(rect) || !display_finite(rx) || !display_finite(ry) || rx < 0.0f || ry < 0.0f)
		return false;
	if (!display_has_area(rect)) return true;
	XentDlCmd cmd       = {.op = XENT_DL_FILLRRECT_XY};
	cmd.u.geom.rect     = rect;
	cmd.u.geom.color    = color;
	cmd.u.geom.radius   = rx;
	cmd.u.geom.radius_y = ry;
	return display_push(b, cmd);
}

bool xent_dl_strokerrectxy(XentDlBuilder *b, XentRect rect, float rx, float ry, XentColor color, float width) {
	if (!display_finite_rect(rect)
	    || !display_finite(rx)
	    || !display_finite(ry)
	    || rx < 0.0f
	    || ry < 0.0f
	    || !display_finite(width)
	    || width < 0.0f)
		return false;
	if (!display_has_area(rect) || width == 0.0f) return true;
	XentDlCmd cmd           = {.op = XENT_DL_STROKERRECT_XY};
	cmd.u.geom.rect         = rect;
	cmd.u.geom.color        = color;
	cmd.u.geom.radius       = rx;
	cmd.u.geom.radius_y     = ry;
	cmd.u.geom.stroke_width = width;
	return display_push(b, cmd);
}

static bool display_reserve_arr(void **buf, uint32_t *cap, uint32_t need, size_t elem) {
	if (need <= *cap) return true;
	uint32_t ncap = *cap ? *cap : 16u;
	while (ncap < need) {
		if (ncap > UINT32_MAX / 2u) return false;
		ncap *= 2u;
	}
	if (( size_t ) ncap > SIZE_MAX / elem) return false;
	void *p = realloc(*buf, ( size_t ) ncap * elem);
	if (!p) return false;
	*buf = p;
	*cap = ncap;
	return true;
}

static bool path_push_verb(XentDlBuilder *b, uint8_t verb, float const *vals, uint32_t nval) {
	if (!b || b->open_path >= b->npath) return false;
	if (b->verbs_len > UINT32_MAX - 1u || b->floats_len > UINT32_MAX - nval) return false;
	for (uint32_t i = 0; i < nval; i++)
		if (!display_finite(vals [i])) return false;
	if (!display_reserve_arr(( void ** ) &b->verbs, &b->verbs_cap, b->verbs_len + 1u, 1u)) return false;
	if (nval && !display_reserve_arr(( void ** ) &b->floats, &b->floats_cap, b->floats_len + nval, sizeof(float)))
		return false;
	XentDlPathSeg *seg = &b->paths [b->open_path];
	if (seg->verb_off + seg->verb_len != b->verbs_len || seg->float_off + seg->float_len != b->floats_len) return false;
	b->verbs [b->verbs_len++] = verb;
	seg->verb_len++;
	if (nval) {
		memcpy(b->floats + b->floats_len, vals, sizeof(float) * ( size_t ) nval);
		b->floats_len  += nval;
		seg->float_len += nval;
	}
	return true;
}

static uint32_t append_floats(XentDlBuilder *b, float const *vals, uint32_t count) {
	if (count == 0u) return 0u;
	if (!b || !vals || b->floats_len > UINT32_MAX - count) return UINT32_MAX;
	for (uint32_t i = 0; i < count; i++)
		if (!display_finite(vals [i])) return UINT32_MAX;
	if (!display_reserve_arr(( void ** ) &b->floats, &b->floats_cap, b->floats_len + count, sizeof(float)))
		return UINT32_MAX;
	uint32_t off = b->floats_len;
	memcpy(b->floats + off, vals, sizeof(float) * ( size_t ) count);
	b->floats_len += count;
	return off;
}

uint32_t xent_dl_pathbegin(XentDlBuilder *b) {
	if (!b || b->npath == UINT32_MAX) return UINT32_MAX;
	if (!display_reserve_arr(( void ** ) &b->paths, &b->path_cap, b->npath + 1u, sizeof(XentDlPathSeg)))
		return UINT32_MAX;
	uint32_t idx   = b->npath++;
	b->paths [idx] = (XentDlPathSeg) {b->verbs_len, 0u, b->floats_len, 0u};
	b->open_path   = idx;
	return idx;
}

bool xent_dl_pathmove(XentDlBuilder *b, float x, float y) {
	float v [2] = {x, y};
	return path_push_verb(b, XENT_PATH_MOVE, v, 2u);
}

bool xent_dl_pathline(XentDlBuilder *b, float x, float y) {
	float v [2] = {x, y};
	return path_push_verb(b, XENT_PATH_LINE, v, 2u);
}

bool xent_dl_pathquad(XentDlBuilder *b, float cx, float cy, float x, float y) {
	float v [4] = {cx, cy, x, y};
	return path_push_verb(b, XENT_PATH_QUAD, v, 4u);
}

bool xent_dl_pathcubic(XentDlBuilder *b, float c1x, float c1y, float c2x, float c2y, float x, float y) {
	float v [6] = {c1x, c1y, c2x, c2y, x, y};
	return path_push_verb(b, XENT_PATH_CUBIC, v, 6u);
}

bool xent_dl_patharc(
  XentDlBuilder *b, float rx, float ry, float rot_deg, bool large_arc, bool sweep_cw, float x, float y
) {
	if (rx < 0.0f || ry < 0.0f) return false;
	float v [7] = {rx, ry, rot_deg, large_arc ? 1.0f : 0.0f, sweep_cw ? 1.0f : 0.0f, x, y};
	return path_push_verb(b, XENT_PATH_ARC, v, 7u);
}

bool        xent_dl_pathclose(XentDlBuilder *b) { return path_push_verb(b, XENT_PATH_CLOSE, NULL, 0u); }

static bool grad_valid(XentLinearGrad const *g) {
	return g && display_linear_axis_ok(g->x0, g->y0, g->x1, g->y1) && display_finite(g->s0) && display_finite(g->s1);
}

static bool stroke_valid(XentStrokeStyle const *s) {
	return s
	    && display_finite(s->width)
	    && s->width >= 0.0f
	    && display_finite(s->miter_limit)
	    && (s->miter_limit == 0.0f || s->miter_limit >= 1.0f)
	    && display_finite(s->dash_offset)
	    && display_cap_ok(s->start_cap)
	    && display_cap_ok(s->end_cap)
	    && display_cap_ok(s->dash_cap)
	    && display_join_ok(s->join)
	    && (s->ndash == 0u || s->dashes != NULL);
}

bool xent_dl_fillpath(XentDlBuilder *b, uint32_t path_idx, XentFillRule rule, XentColor color) {
	if (!b || path_idx >= b->npath || !display_fill_ok(rule)) return false;
	XentDlCmd cmd        = {.op = XENT_DL_FILLPATH};
	cmd.u.path.path_idx  = path_idx;
	cmd.u.path.fill_rule = ( uint8_t ) rule;
	cmd.u.path.color     = color;
	return display_push(b, cmd);
}

bool xent_dl_fillpathgrad(XentDlBuilder *b, uint32_t path_idx, XentFillRule rule, XentLinearGrad const *grad) {
	if (!b || path_idx >= b->npath || !display_fill_ok(rule) || !grad_valid(grad)) return false;
	float    gv [6]   = {grad->x0, grad->y0, grad->x1, grad->y1, grad->s0, grad->s1};
	uint32_t grad_off = append_floats(b, gv, 6u);
	if (grad_off == UINT32_MAX) return false;
	XentDlCmd cmd        = {.op = XENT_DL_FILLPATH_GRAD};
	cmd.u.path.path_idx  = path_idx;
	cmd.u.path.grad_off  = grad_off;
	cmd.u.path.fill_rule = ( uint8_t ) rule;
	cmd.u.path.color     = grad->c0;
	cmd.u.path.color2    = grad->c1;
	return display_push(b, cmd);
}

static void fill_stroke_cmd(XentDlCmd *cmd, uint32_t path_idx, XentStrokeStyle const *s, uint32_t dash_off) {
	cmd->u.path.path_idx     = path_idx;
	cmd->u.path.dash_off     = dash_off;
	cmd->u.path.ndash        = s->ndash;
	cmd->u.path.stroke_width = s->width;
	cmd->u.path.miter_limit  = s->miter_limit >= 1.0f ? s->miter_limit : 10.0f;
	cmd->u.path.dash_offset  = s->dash_offset;
	cmd->u.path.start_cap    = ( uint8_t ) s->start_cap;
	cmd->u.path.end_cap      = ( uint8_t ) s->end_cap;
	cmd->u.path.dash_cap     = ( uint8_t ) s->dash_cap;
	cmd->u.path.join         = ( uint8_t ) s->join;
}

bool xent_dl_strokepath(XentDlBuilder *b, uint32_t path_idx, XentStrokeStyle const *stroke, XentColor color) {
	if (!b || path_idx >= b->npath || !stroke_valid(stroke)) return false;
	if (stroke->width == 0.0f) return true;
	uint32_t dash_off = append_floats(b, stroke->dashes, stroke->ndash);
	if (dash_off == UINT32_MAX) return false;
	XentDlCmd cmd = {.op = XENT_DL_STROKEPATH};
	fill_stroke_cmd(&cmd, path_idx, stroke, dash_off);
	cmd.u.path.color = color;
	return display_push(b, cmd);
}

bool xent_dl_strokepathgrad(
  XentDlBuilder *b, uint32_t path_idx, XentStrokeStyle const *stroke, XentLinearGrad const *grad
) {
	if (!b || path_idx >= b->npath || !stroke_valid(stroke) || !grad_valid(grad)) return false;
	if (stroke->width == 0.0f) return true;
	uint32_t dash_off = append_floats(b, stroke->dashes, stroke->ndash);
	if (dash_off == UINT32_MAX) return false;
	float    gv [6]   = {grad->x0, grad->y0, grad->x1, grad->y1, grad->s0, grad->s1};
	uint32_t grad_off = append_floats(b, gv, 6u);
	if (grad_off == UINT32_MAX) return false;
	XentDlCmd cmd = {.op = XENT_DL_STROKEPATH_GRAD};
	fill_stroke_cmd(&cmd, path_idx, stroke, dash_off);
	cmd.u.path.grad_off = grad_off;
	cmd.u.path.color    = grad->c0;
	cmd.u.path.color2   = grad->c1;
	return display_push(b, cmd);
}

XentDl *xent_dl_end(XentDlBuilder *b) {
	if (!b) return NULL;
	if (b->clip_depth || b->transform_depth || b->opacity_depth) {
		xent_dl_abort(b);
		return NULL;
	}
	XentDl *list = ( XentDl * ) calloc(1, sizeof(*list));
	if (!list) {
		xent_dl_abort(b);
		return NULL;
	}
	list->cmds        = b->cmds;
	list->count       = b->count;
	list->strings     = b->strings;
	list->strings_len = b->strings_len;
	list->paths       = b->paths;
	list->npath       = b->npath;
	list->verbs       = b->verbs;
	list->verbs_len   = b->verbs_len;
	list->floats      = b->floats;
	list->floats_len  = b->floats_len;
	b->cmds           = NULL;
	b->strings        = NULL;
	b->paths          = NULL;
	b->verbs          = NULL;
	b->floats         = NULL;
	free(b);
	return list;
}

static void *dup_buf(void const *src, size_t nbytes) {
	if (nbytes == 0u) return NULL;
	void *p = malloc(nbytes);
	if (p) memcpy(p, src, nbytes);
	return p;
}

XentDl *xent_dl_clone(XentDl const *list) {
	if (!list) return NULL;
	XentDl *copy = ( XentDl * ) calloc(1, sizeof(*copy));
	if (!copy) return NULL;
	copy->count       = list->count;
	copy->strings_len = list->strings_len;
	copy->npath       = list->npath;
	copy->verbs_len   = list->verbs_len;
	copy->floats_len  = list->floats_len;
	copy->cmds        = ( XentDlCmd * ) dup_buf(list->cmds, sizeof(XentDlCmd) * ( size_t ) list->count);
	copy->strings     = ( char * ) dup_buf(list->strings, ( size_t ) list->strings_len);
	copy->paths       = ( XentDlPathSeg * ) dup_buf(list->paths, sizeof(XentDlPathSeg) * ( size_t ) list->npath);
	copy->verbs       = ( uint8_t * ) dup_buf(list->verbs, ( size_t ) list->verbs_len);
	copy->floats      = ( float * ) dup_buf(list->floats, sizeof(float) * ( size_t ) list->floats_len);
	bool ok           = (!list->count || copy->cmds)
	                 && (!list->strings_len || copy->strings)
	                 && (!list->npath || copy->paths)
	                 && (!list->verbs_len || copy->verbs)
	                 && (!list->floats_len || copy->floats);
	if (ok) return copy;
	xent_dl_free(copy);
	return NULL;
}

void xent_dl_free(XentDl *list) {
	if (!list) return;
	free(list->cmds);
	free(list->strings);
	free(list->paths);
	free(list->verbs);
	free(list->floats);
	free(list);
}

uint32_t         xent_dl_ncmd(XentDl const *list) { return list ? list->count : 0u; }

XentDlCmd const *xent_dl_cmd(XentDl const *list, uint32_t index) {
	if (!list || index >= list->count) return NULL;
	return &list->cmds [index];
}

uint32_t xent_dl_npath(XentDl const *list) { return list ? list->npath : 0u; }

bool     xent_dl_pathdata(
  XentDl const *list, uint32_t path_idx, uint8_t const **out_verbs, uint32_t *out_nverb, float const **out_floats,
  uint32_t *out_nfloat
) {
	if (!list || path_idx >= list->npath) return false;
	XentDlPathSeg seg = list->paths [path_idx];
	if (out_verbs) *out_verbs = seg.verb_len ? list->verbs + seg.verb_off : NULL;
	if (out_nverb) *out_nverb = seg.verb_len;
	if (out_floats) *out_floats = seg.float_len ? list->floats + seg.float_off : NULL;
	if (out_nfloat) *out_nfloat = seg.float_len;
	return true;
}

float const *xent_dl_floats(XentDl const *list, uint32_t offset, uint32_t count) {
	if (!list || !count) return NULL;
	if (!list->floats || offset > list->floats_len || count > list->floats_len - offset) return NULL;
	return list->floats + offset;
}

char const *xent_dl_text(XentDl const *list, uint32_t offset, uint32_t len) {
	if (!list || !list->strings) return NULL;
	if (offset > list->strings_len || len > list->strings_len - offset) return NULL;
	return list->strings + offset;
}

static size_t wire_size(XentDlWireHeader const *h) {
	size_t sz = sizeof(*h);
	size_t c  = ( size_t ) h->ncmd * sizeof(XentDlCmd);
	size_t p  = ( size_t ) h->npath * sizeof(XentDlPathSeg);
	size_t f  = ( size_t ) h->floats_len * sizeof(float);
	if (( size_t ) h->ncmd > SIZE_MAX / sizeof(XentDlCmd) || ( size_t ) h->npath > SIZE_MAX / sizeof(XentDlPathSeg))
		return 0u;
	if (( size_t ) h->floats_len > SIZE_MAX / sizeof(float)) return 0u;
	if (c > SIZE_MAX - sz) return 0u;
	sz += c;
	if (p > SIZE_MAX - sz) return 0u;
	sz += p;
	if (h->strings_len > SIZE_MAX - sz) return 0u;
	sz += h->strings_len;
	if (h->verbs_len > SIZE_MAX - sz) return 0u;
	sz += h->verbs_len;
	if (f > SIZE_MAX - sz) return 0u;
	return sz + f;
}

size_t xent_dl_encode(XentDl const *list, void *out_buf, size_t buf_cap) {
	if (!list) return 0u;
	XentDlWireHeader h = {
	  .magic       = XENT_DL_WIRE_MAGIC,
	  .version     = XENT_DL_WIRE_VERSION,
	  .ncmd        = list->count,
	  .strings_len = list->strings_len,
	  .npath       = list->npath,
	  .verbs_len   = list->verbs_len,
	  .floats_len  = list->floats_len,
	};
	size_t need = wire_size(&h);
	if (!need || !out_buf || buf_cap < need) return need;
	uint8_t *w = ( uint8_t * ) out_buf;
	memcpy(w, &h, sizeof(h));
	w += sizeof(h);
	if (h.ncmd) {
		memcpy(w, list->cmds, sizeof(XentDlCmd) * h.ncmd);
		w += sizeof(XentDlCmd) * h.ncmd;
	}
	if (h.npath) {
		memcpy(w, list->paths, sizeof(XentDlPathSeg) * h.npath);
		w += sizeof(XentDlPathSeg) * h.npath;
	}
	if (h.strings_len) {
		memcpy(w, list->strings, h.strings_len);
		w += h.strings_len;
	}
	if (h.verbs_len) {
		memcpy(w, list->verbs, h.verbs_len);
		w += h.verbs_len;
	}
	if (h.floats_len) memcpy(w, list->floats, sizeof(float) * h.floats_len);
	return need;
}

static uint32_t verb_nfloat(uint8_t verb) {
	static uint8_t const n [] = {
	  [XENT_PATH_MOVE]  = 2u,
	  [XENT_PATH_LINE]  = 2u,
	  [XENT_PATH_QUAD]  = 4u,
	  [XENT_PATH_CUBIC] = 6u,
	  [XENT_PATH_ARC]   = 7u,
	  [XENT_PATH_CLOSE] = 0u,
	};
	return verb < sizeof(n) ? n [verb] : UINT32_MAX;
}

static bool valid_path_seg(XentDl const *dl, XentDlPathSeg s) {
	if (s.verb_off > dl->verbs_len || s.verb_len > dl->verbs_len - s.verb_off) return false;
	if (s.float_off > dl->floats_len || s.float_len > dl->floats_len - s.float_off) return false;
	uint32_t used = 0u;
	for (uint32_t j = 0; j < s.verb_len; j++) {
		uint32_t nf = verb_nfloat(dl->verbs [s.verb_off + j]);
		if (nf == UINT32_MAX || nf > s.float_len - used) return false;
		used += nf;
	}
	return used == s.float_len;
}

static bool valid_paths(XentDl const *dl) {
	for (uint32_t i = 0; i < dl->floats_len; i++)
		if (!display_finite(dl->floats [i])) return false;
	for (uint32_t p = 0; p < dl->npath; p++)
		if (!valid_path_seg(dl, dl->paths [p])) return false;
	return true;
}

static bool valid_str_ref(XentDl const *dl, uint32_t off, uint32_t len) {
	if (len == 0u) return true;
	if (off > dl->strings_len || len > dl->strings_len - off) return false;
	return dl->strings [off + len - 1u] == '\0' || (off + len < dl->strings_len && dl->strings [off + len] == '\0');
}

static bool valid_path_cmd(XentDl const *dl, XentDlCmd const *c) {
	if (c->u.path.path_idx >= dl->npath) return false;
	if (c->op == XENT_DL_FILLPATH || c->op == XENT_DL_FILLPATH_GRAD) {
		if (!display_fill_ok(( XentFillRule ) c->u.path.fill_rule)) return false;
		return c->op != XENT_DL_FILLPATH_GRAD
		    || (c->u.path.grad_off <= dl->floats_len && 6u <= dl->floats_len - c->u.path.grad_off);
	}
	if (!display_finite(c->u.path.stroke_width) || c->u.path.stroke_width < 0.0f) return false;
	if (!display_finite(c->u.path.miter_limit) || c->u.path.miter_limit < 1.0f) return false;
	if (!display_finite(c->u.path.dash_offset)) return false;
	if (!display_cap_ok(( XentStrokeCap ) c->u.path.start_cap)
	    || !display_cap_ok(( XentStrokeCap ) c->u.path.end_cap)
	    || !display_cap_ok(( XentStrokeCap ) c->u.path.dash_cap)
	    || !display_join_ok(( XentStrokeJoin ) c->u.path.join))
		return false;
	if (c->u.path.ndash
	    && (c->u.path.dash_off > dl->floats_len || c->u.path.ndash > dl->floats_len - c->u.path.dash_off))
		return false;
	return c->op != XENT_DL_STROKEPATH_GRAD
	    || (c->u.path.grad_off <= dl->floats_len && 6u <= dl->floats_len - c->u.path.grad_off);
}

static bool valid_stack_cmd(XentDlCmd const *c, int32_t *clip, int32_t *xf, int32_t *op, bool *handled) {
	*handled = true;
	switch (c->op) {
	case XENT_DL_PUSHCLIP_RECT    :
	case XENT_DL_PUSHCLIP_RRECT   :
	case XENT_DL_PUSHCLIP_ELLIPSE : (*clip)++; return true;
	case XENT_DL_POPCLIP          : return --(*clip) >= 0;
	case XENT_DL_PUSHTRANSFORM    : (*xf)++; return display_finite_affine(&c->u.transform.m);
	case XENT_DL_POPTRANSFORM     : return --(*xf) >= 0;
	case XENT_DL_PUSHOPACITY :
		(*op)++;
		return display_finite(c->u.opacity.opacity) && c->u.opacity.opacity >= 0.0f && c->u.opacity.opacity <= 1.0f;
	case XENT_DL_POPOPACITY : return --(*op) >= 0;
	default                 : *handled = false; return false;
	}
}

static bool valid_prim_cmd(XentDl const *dl, XentDlCmd const *c, bool *handled) {
	*handled = true;
	switch (c->op) {
	case XENT_DL_FILLRECT       :
	case XENT_DL_STROKERECT     :
	case XENT_DL_FILLRRECT      :
	case XENT_DL_STROKERRECT    :
	case XENT_DL_FILLRRECT_XY   :
	case XENT_DL_STROKERRECT_XY : return display_finite_rect(c->u.geom.rect);
	case XENT_DL_DRAWTEXT :
		return display_finite_rect(c->u.text.bounds)
		    && display_finite(c->u.text.font_size)
		    && c->u.text.font_size > 0.0f
		    && valid_str_ref(dl, c->u.text.text_offset, c->u.text.text_len)
		    && valid_str_ref(dl, c->u.text.font_offset, c->u.text.font_len)
		    && valid_str_ref(dl, c->u.text.locale_offset, c->u.text.locale_len)
		    && (c->u.text.style & 3u) <= ( unsigned ) XENT_FONT_SLANT_OBLIQUE
		    && (c->u.text.style & ~0x0fu) == 0u;
	case XENT_DL_DRAWIMG : return display_finite_rect(c->u.image.bounds);
	default              : *handled = false; return false;
	}
}

static bool valid_extra_cmd(XentDl const *dl, XentDlCmd const *c) {
	switch (c->op) {
	case XENT_DL_FILLTRI          : return display_finite(c->u.tri.x0) && display_finite(c->u.tri.y2);
	case XENT_DL_FILLRECT_GRAD    :
	case XENT_DL_STROKERRECT_GRAD : return display_finite_rect(c->u.linear.rect);
	case XENT_DL_FILLPATH         :
	case XENT_DL_FILLPATH_GRAD    :
	case XENT_DL_STROKEPATH       :
	case XENT_DL_STROKEPATH_GRAD  : return valid_path_cmd(dl, c);
	default                       : return false;
	}
}

static bool valid_cmd_entry(XentDl const *dl, XentDlCmd const *c, int32_t *clip, int32_t *xf, int32_t *op) {
	bool handled = false;
	bool ok      = valid_prim_cmd(dl, c, &handled);
	if (handled) return ok;
	ok = valid_stack_cmd(c, clip, xf, op, &handled);
	if (handled) return ok;
	switch (c->op) {
	case XENT_DL_FILLELLIPSE   :
	case XENT_DL_STROKEELLIPSE : return display_finite_rect(c->u.ellipse.bounds);
	case XENT_DL_STROKEARC     : return display_finite_rect(c->u.arc.bounds);
	case XENT_DL_STROKELINE    : return display_finite(c->u.line.x0) && display_finite(c->u.line.x1);
	case XENT_DL_FILLSHAPE     : return display_finite_rect(c->u.shape.bounds);
	default                    : return valid_extra_cmd(dl, c);
	}
}

static bool valid_cmds(XentDl const *dl) {
	int32_t clip = 0, xf = 0, op = 0;
	for (uint32_t i = 0; i < dl->count; i++)
		if (!valid_cmd_entry(dl, &dl->cmds [i], &clip, &xf, &op)) return false;
	return clip == 0 && xf == 0 && op == 0;
}

XentDl *xent_dl_decode(void const *data, size_t len) {
	XentDlWireHeader h;
	if (!data || len < sizeof(h)) return NULL;
	memcpy(&h, data, sizeof(h));
	if (h.magic != XENT_DL_WIRE_MAGIC || h.version != XENT_DL_WIRE_VERSION || wire_size(&h) != len) return NULL;
	XentDl *dl = ( XentDl * ) calloc(1, sizeof(*dl));
	if (!dl) return NULL;
	dl->count         = h.ncmd;
	dl->strings_len   = h.strings_len;
	dl->npath         = h.npath;
	dl->verbs_len     = h.verbs_len;
	dl->floats_len    = h.floats_len;
	uint8_t const *r  = ( uint8_t const * ) data + sizeof(h);
	dl->cmds          = ( XentDlCmd * ) dup_buf(r, sizeof(XentDlCmd) * h.ncmd);
	r                += sizeof(XentDlCmd) * h.ncmd;
	dl->paths         = ( XentDlPathSeg * ) dup_buf(r, sizeof(XentDlPathSeg) * h.npath);
	r                += sizeof(XentDlPathSeg) * h.npath;
	dl->strings       = ( char * ) dup_buf(r, h.strings_len);
	r                += h.strings_len;
	dl->verbs         = ( uint8_t * ) dup_buf(r, h.verbs_len);
	r                += h.verbs_len;
	dl->floats        = ( float * ) dup_buf(r, sizeof(float) * h.floats_len);
	bool ok           = (!h.ncmd || dl->cmds)
	                 && (!h.npath || dl->paths)
	                 && (!h.strings_len || dl->strings)
	                 && (!h.verbs_len || dl->verbs)
	                 && (!h.floats_len || dl->floats)
	                 && valid_paths(dl)
	                 && valid_cmds(dl);
	if (ok) return dl;
	xent_dl_free(dl);
	return NULL;
}

typedef void (*XentDlMirrorFn)(XentDlCmd *cmd, float width);

static void  mirror_rect(XentRect *r, float width) { r->x = width - r->x - r->w; }

static float mirror_x(float x, float width) { return width - x; }

static void  mirror_geom(XentDlCmd *cmd, float width) { mirror_rect(&cmd->u.geom.rect, width); }

static void  mirror_text(XentDlCmd *cmd, float width) {
	mirror_rect(&cmd->u.text.bounds, width);
	cmd->u.text.flags |= XENT_DL_TEXT_RTL;
	if (cmd->u.text.flags & XENT_DL_TEXT_MIRRORABLE) cmd->u.text.flags |= XENT_DL_TEXT_FLIP;
}

static void mirror_image(XentDlCmd *cmd, float width) { mirror_rect(&cmd->u.image.bounds, width); }

static void mirror_ellipse(XentDlCmd *cmd, float width) { mirror_rect(&cmd->u.ellipse.bounds, width); }

static void mirror_shape(XentDlCmd *cmd, float width) { mirror_rect(&cmd->u.shape.bounds, width); }

static void mirror_arc(XentDlCmd *cmd, float width) {
	mirror_rect(&cmd->u.arc.bounds, width);
	cmd->u.arc.start_deg = 180.0f - cmd->u.arc.start_deg;
	cmd->u.arc.sweep_deg = -cmd->u.arc.sweep_deg;
}

static void mirror_line(XentDlCmd *cmd, float width) {
	cmd->u.line.x0 = mirror_x(cmd->u.line.x0, width);
	cmd->u.line.x1 = mirror_x(cmd->u.line.x1, width);
}

static void mirror_tri(XentDlCmd *cmd, float width) {
	cmd->u.tri.x0 = mirror_x(cmd->u.tri.x0, width);
	cmd->u.tri.x1 = mirror_x(cmd->u.tri.x1, width);
	cmd->u.tri.x2 = mirror_x(cmd->u.tri.x2, width);
}

static void mirror_linear(XentDlCmd *cmd, float width) {
	mirror_rect(&cmd->u.linear.rect, width);
	cmd->u.linear.x0 = mirror_x(cmd->u.linear.x0, width);
	cmd->u.linear.x1 = mirror_x(cmd->u.linear.x1, width);
}

static void mirror_transform(XentDlCmd *cmd, float width) {
	XentAffine2 m = cmd->u.transform.m;
	cmd->u.transform.m
	  = (XentAffine2) {m.m00, -m.m01, width - m.m02 - width * m.m00, -m.m10, m.m11, m.m12 + width * m.m10};
}

static void mirror_path_grad(XentDl *list, XentDlCmd *cmd, float width) {
	if (cmd->op != XENT_DL_FILLPATH_GRAD && cmd->op != XENT_DL_STROKEPATH_GRAD) return;
	if (cmd->u.path.grad_off + 4u > list->floats_len) return;
	list->floats [cmd->u.path.grad_off + 0u] = mirror_x(list->floats [cmd->u.path.grad_off + 0u], width);
	list->floats [cmd->u.path.grad_off + 2u] = mirror_x(list->floats [cmd->u.path.grad_off + 2u], width);
}

static void mirror_one_path(XentDl *list, XentDlPathSeg seg, float width) {
	uint32_t f = seg.float_off;
	for (uint32_t i = 0; i < seg.verb_len; i++) {
		uint8_t verb = list->verbs [seg.verb_off + i];
		if (verb == XENT_PATH_MOVE || verb == XENT_PATH_LINE) {
			list->floats [f]  = mirror_x(list->floats [f], width);
			f                += 2u;
		}
		else if (verb == XENT_PATH_QUAD) {
			list->floats [f + 0u]  = mirror_x(list->floats [f + 0u], width);
			list->floats [f + 2u]  = mirror_x(list->floats [f + 2u], width);
			f                     += 4u;
		}
		else if (verb == XENT_PATH_CUBIC) {
			list->floats [f + 0u]  = mirror_x(list->floats [f + 0u], width);
			list->floats [f + 2u]  = mirror_x(list->floats [f + 2u], width);
			list->floats [f + 4u]  = mirror_x(list->floats [f + 4u], width);
			f                     += 6u;
		}
		else if (verb == XENT_PATH_ARC) {
			list->floats [f + 2u]  = -list->floats [f + 2u];
			list->floats [f + 4u]  = list->floats [f + 4u] == 0.0f ? 1.0f : 0.0f;
			list->floats [f + 5u]  = mirror_x(list->floats [f + 5u], width);
			f                     += 7u;
		}
	}
}

static XentDlMirrorFn const k_mirror [] = {
  [XENT_DL_FILLRECT]         = mirror_geom,
  [XENT_DL_STROKERECT]       = mirror_geom,
  [XENT_DL_FILLRRECT]        = mirror_geom,
  [XENT_DL_STROKERRECT]      = mirror_geom,
  [XENT_DL_FILLRRECT_XY]     = mirror_geom,
  [XENT_DL_STROKERRECT_XY]   = mirror_geom,
  [XENT_DL_DRAWTEXT]         = mirror_text,
  [XENT_DL_DRAWIMG]          = mirror_image,
  [XENT_DL_PUSHCLIP_RECT]    = mirror_geom,
  [XENT_DL_PUSHTRANSFORM]    = mirror_transform,
  [XENT_DL_FILLELLIPSE]      = mirror_ellipse,
  [XENT_DL_STROKEELLIPSE]    = mirror_ellipse,
  [XENT_DL_STROKEARC]        = mirror_arc,
  [XENT_DL_STROKELINE]       = mirror_line,
  [XENT_DL_PUSHCLIP_ELLIPSE] = mirror_ellipse,
  [XENT_DL_PUSHCLIP_RRECT]   = mirror_geom,
  [XENT_DL_FILLSHAPE]        = mirror_shape,
  [XENT_DL_FILLTRI]          = mirror_tri,
  [XENT_DL_STROKERRECT_GRAD] = mirror_linear,
  [XENT_DL_FILLRECT_GRAD]    = mirror_linear,
};

void xent_dl_mirror(XentDl *list, float width) {
	if (!list) return;
	for (uint32_t p = 0; p < list->npath; p++) mirror_one_path(list, list->paths [p], width);
	for (uint32_t i = 0; i < list->count; ++i) {
		uint16_t op = list->cmds [i].op;
		if (op < sizeof(k_mirror) / sizeof(k_mirror [0]) && k_mirror [op]) k_mirror [op](&list->cmds [i], width);
		mirror_path_grad(list, &list->cmds [i], width);
	}
}
