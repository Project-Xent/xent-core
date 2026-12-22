#ifndef XENT_DISPLAY_H
#define XENT_DISPLAY_H

#include <assert.h>

#include "xent_types.h"

typedef uint64_t XentResourceId;
#define XENT_RESOURCE_INVALID (( XentResourceId ) 0)

typedef struct XentColor {
	uint8_t r, g, b, a;
} XentColor;

static XentColor inline xent_color_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
	return ( XentColor ) {r, g, b, a};
}

typedef enum XentStrokeCap
{
	XENT_STROKE_CAP_FLAT = 0,
	XENT_STROKE_CAP_ROUND,
	XENT_STROKE_CAP_SQUARE,
	XENT_STROKE_CAP_TRIANGLE,
} XentStrokeCap;

typedef enum XentStrokeJoin
{
	XENT_STROKE_JOIN_MITER = 0,
	XENT_STROKE_JOIN_BEVEL,
	XENT_STROKE_JOIN_ROUND,
} XentStrokeJoin;

typedef enum XentFillRule
{
	XENT_FILL_EVENODD = 0,
	XENT_FILL_NONZERO,
} XentFillRule;

typedef enum XentPathVerb
{
	XENT_PATH_MOVE = 1,
	XENT_PATH_LINE,
	XENT_PATH_QUAD,
	XENT_PATH_CUBIC,
	XENT_PATH_ARC,
	XENT_PATH_CLOSE,
} XentPathVerb;

typedef struct XentStrokeStyle {
	float          width;
	float          miter_limit;
	float          dash_offset;
	XentStrokeCap  start_cap;
	XentStrokeCap  end_cap;
	XentStrokeCap  dash_cap;
	XentStrokeJoin join;
	float const   *dashes;
	uint32_t       ndash;
} XentStrokeStyle;

typedef struct XentAffine2 {
	float m00, m01, m02;
	float m10, m11, m12;
} XentAffine2;

static XentAffine2 inline xent_affine_identity(void) { return ( XentAffine2 ) {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f}; }

static XentAffine2 inline xent_affine_translate(float x, float y) {
	return ( XentAffine2 ) {1.0f, 0.0f, x, 0.0f, 1.0f, y};
}

static XentPoint inline xent_affine_map(XentAffine2 const *m, float x, float y) {
	return ( XentPoint ) {x * m->m00 + y * m->m01 + m->m02, x * m->m10 + y * m->m11 + m->m12};
}

typedef enum XentDlOp
{
	XENT_DL_FILLRECT = 1,
	XENT_DL_STROKERECT,
	XENT_DL_FILLRRECT,
	XENT_DL_STROKERRECT,
	XENT_DL_DRAWTEXT,
	XENT_DL_DRAWIMG,
	XENT_DL_PUSHCLIP_RECT,
	XENT_DL_POPCLIP,
	XENT_DL_PUSHTRANSFORM,
	XENT_DL_POPTRANSFORM,
	XENT_DL_PUSHOPACITY,
	XENT_DL_POPOPACITY,
	XENT_DL_FILLELLIPSE,
	XENT_DL_STROKEELLIPSE,
	XENT_DL_STROKEARC,
	XENT_DL_STROKELINE,
	XENT_DL_PUSHCLIP_ELLIPSE,
	XENT_DL_PUSHCLIP_RRECT,
	XENT_DL_FILLSHAPE,
	XENT_DL_FILLTRI,
	XENT_DL_STROKERRECT_GRAD,
	XENT_DL_FILLRECT_GRAD,
	XENT_DL_FILLRRECT_XY,
	XENT_DL_STROKERRECT_XY,
	XENT_DL_FILLPATH,
	XENT_DL_FILLPATH_GRAD,
	XENT_DL_STROKEPATH,
	XENT_DL_STROKEPATH_GRAD,
} XentDlOp;

#define XENT_DL_TEXT_WRAP        0x01u
#define XENT_DL_TEXT_ICON        0x02u
#define XENT_DL_TEXT_RTL         0x04u
#define XENT_DL_TEXT_MIRRORABLE  0x08u
#define XENT_DL_TEXT_FLIP        0x10u

#define XENT_TEXT_DECO_UNDERLINE 0x1u
#define XENT_TEXT_DECO_STRIKE    0x2u

typedef struct XentTextStyle {
	float         font_size;
	uint16_t      font_weight;
	uint8_t       h_align;
	uint8_t       v_align;
	uint8_t       flags;
	uint8_t       max_lines;
	XentTextTrim  trim;
	char const   *font_family;
	char const   *locale;
	XentFontSlant slant;
	uint8_t       decorations;
} XentTextStyle;

typedef enum XentImageFit
{
	XENT_IMAGE_FIT_FILL = 0,
	XENT_IMAGE_FIT_UNIFORM,
	XENT_IMAGE_FIT_UNIFORM_TO_FILL,
	XENT_IMAGE_FIT_NONE,
} XentImageFit;

typedef struct XentLinearGrad {
	float     x0, y0, x1, y1;
	float     s0, s1;
	XentColor c0, c1;
} XentLinearGrad;

typedef struct XentDlCmd {
	uint16_t op;
	uint16_t reserved;

	union
	{
		struct {
			XentRect  rect;
			XentColor color;
			float     stroke_width;
			float     radius;
			float     radius_y;
		} geom;

		struct {
			XentRect  bounds;
			uint32_t  text_offset;
			uint32_t  text_len;
			uint32_t  font_offset;
			uint32_t  font_len;
			uint32_t  locale_offset;
			uint32_t  locale_len;
			float     font_size;
			uint16_t  font_weight;
			uint8_t   h_align;
			uint8_t   v_align;
			uint8_t   flags;
			uint8_t   max_lines;
			uint8_t   trim;
			uint8_t   style;
			XentColor color;
		} text;

		struct {
			XentRect       bounds;
			XentResourceId image;
			XentImageFit   stretch;
			uint32_t       frame;
			XentInsets     nine;
		} image;

		struct {
			XentAffine2 m;
		} transform;

		struct {
			float opacity;
		} opacity;

		struct {
			XentRect      bounds;
			XentColor     color;
			float         stroke_width;
			XentStrokeCap cap;
		} ellipse;

		struct {
			XentRect      bounds;
			float         start_deg;
			float         sweep_deg;
			float         stroke_width;
			XentStrokeCap cap;
			XentColor     color;
		} arc;

		struct {
			float         x0, y0, x1, y1;
			float         stroke_width;
			XentStrokeCap cap;
			XentColor     color;
		} line;

		struct {
			XentRect       bounds;
			XentResourceId shape;
			XentColor      color;
		} shape;

		struct {
			float     x0, y0, x1, y1, x2, y2;
			XentColor color;
		} tri;

		struct {
			XentRect  rect;
			float     radius;
			float     stroke_width;
			float     x0, y0, x1, y1;
			float     s0, s1;
			XentColor c0, c1;
		} linear;

		struct {
			uint32_t  path_idx;
			uint32_t  dash_off;
			uint32_t  ndash;
			uint32_t  grad_off;
			float     stroke_width;
			float     miter_limit;
			float     dash_offset;
			uint8_t   fill_rule;
			uint8_t   start_cap;
			uint8_t   end_cap;
			uint8_t   dash_cap;
			uint8_t   join;
			XentColor color;
			XentColor color2;
		} path;
	} u;
} XentDlCmd;

typedef struct XentDlBuilder  XentDlBuilder;
typedef struct XentDl         XentDl;

XENT_NODISCARD XentDlBuilder *xent_dl_begin(void);
void                          xent_dl_abort(XentDlBuilder *b);

bool                          xent_dl_fillrect(XentDlBuilder *b, XentRect rect, XentColor color);
bool                          xent_dl_strokerect(XentDlBuilder *b, XentRect rect, XentColor color, float width);
bool                          xent_dl_fillrrect(XentDlBuilder *b, XentRect rect, float radius, XentColor color);
bool xent_dl_strokerrect(XentDlBuilder *b, XentRect rect, float radius, XentColor color, float width);
/** Copies `utf8`. The caller may free it. */
bool xent_dl_drawtext(
  XentDlBuilder *b, XentRect bounds, char const *utf8, float font_size, uint16_t font_weight, XentColor color
);
/** Copies `utf8`. The caller may free it. */
bool xent_dl_drawtextstyle(
  XentDlBuilder *b, XentRect bounds, char const *utf8, XentTextStyle const *style, XentColor color
);
bool xent_dl_drawimg(XentDlBuilder *b, XentRect bounds, XentResourceId image, XentImageFit stretch);
bool xent_dl_drawframe(
  XentDlBuilder *b, XentRect bounds, XentResourceId image, XentImageFit stretch, uint32_t frame, XentInsets nine
);
bool xent_dl_pushcliprect(XentDlBuilder *b, XentRect rect);
bool xent_dl_pushcliprrect(XentDlBuilder *b, XentRect rect, float radius);
bool xent_dl_popclip(XentDlBuilder *b);
bool xent_dl_pushtransform(XentDlBuilder *b, XentAffine2 m);
bool xent_dl_poptransform(XentDlBuilder *b);
bool xent_dl_pushopacity(XentDlBuilder *b, float opacity);
bool xent_dl_popopacity(XentDlBuilder *b);

bool xent_dl_fillellipse(XentDlBuilder *b, XentRect bounds, XentColor color);
bool xent_dl_strokeellipse(XentDlBuilder *b, XentRect bounds, XentColor color, float width, XentStrokeCap cap);
bool xent_dl_strokearc(
  XentDlBuilder *b, XentRect bounds, float start_deg, float sweep_deg, XentColor color, float width, XentStrokeCap cap
);
bool xent_dl_strokeline(
  XentDlBuilder *b, float x0, float y0, float x1, float y1, XentColor color, float width, XentStrokeCap cap
);
bool xent_dl_pushclipellipse(XentDlBuilder *b, XentRect bounds);
bool xent_dl_fillshape(XentDlBuilder *b, XentResourceId shape, XentRect bounds, XentColor color);
bool xent_dl_filltri(XentDlBuilder *b, float x0, float y0, float x1, float y1, float x2, float y2, XentColor color);
bool xent_dl_strokerrectgrad(XentDlBuilder *b, XentRect rect, float radius, float width, XentLinearGrad const *grad);
bool xent_dl_fillrectgrad(XentDlBuilder *b, XentRect rect, XentLinearGrad const *grad);
bool xent_dl_fillrrectxy(XentDlBuilder *b, XentRect rect, float rx, float ry, XentColor color);
bool xent_dl_strokerrectxy(XentDlBuilder *b, XentRect rect, float rx, float ry, XentColor color, float width);

uint32_t xent_dl_pathbegin(XentDlBuilder *b);
bool     xent_dl_pathmove(XentDlBuilder *b, float x, float y);
bool     xent_dl_pathline(XentDlBuilder *b, float x, float y);
bool     xent_dl_pathquad(XentDlBuilder *b, float cx, float cy, float x, float y);
bool     xent_dl_pathcubic(XentDlBuilder *b, float c1x, float c1y, float c2x, float c2y, float x, float y);
bool     xent_dl_patharc(
  XentDlBuilder *b, float rx, float ry, float rot_deg, bool large_arc, bool sweep_cw, float x, float y
);
bool xent_dl_pathclose(XentDlBuilder *b);
bool xent_dl_fillpath(XentDlBuilder *b, uint32_t path_idx, XentFillRule rule, XentColor color);
bool xent_dl_fillpathgrad(XentDlBuilder *b, uint32_t path_idx, XentFillRule rule, XentLinearGrad const *grad);
bool xent_dl_strokepath(XentDlBuilder *b, uint32_t path_idx, XentStrokeStyle const *stroke, XentColor color);
bool xent_dl_strokepathgrad(
  XentDlBuilder *b, uint32_t path_idx, XentStrokeStyle const *stroke, XentLinearGrad const *grad
);

/** Consumes `b`, including when a clip, transform, or opacity push is still open. */
XENT_NODISCARD XentDl *xent_dl_end(XentDlBuilder *b);
XENT_NODISCARD XentDl *xent_dl_clone(XentDl const *list);
void                   xent_dl_free(XentDl *list);
/** Returns required byte size when `out_buf` is NULL or `buf_cap` is smaller than needed. */
size_t                 xent_dl_encode(XentDl const *list, void *out_buf, size_t buf_cap);
/** Validates wire format and stack pairing; returns NULL on malformed input. */
XENT_NODISCARD XentDl *xent_dl_decode(void const *data, size_t len);

uint32_t               xent_dl_ncmd(XentDl const *list);
XentDlCmd const       *xent_dl_cmd(XentDl const *list, uint32_t index);
uint32_t               xent_dl_npath(XentDl const *list);
bool                   xent_dl_pathdata(
  XentDl const *list, uint32_t path_idx, uint8_t const **out_verbs, uint32_t *out_nverb, float const **out_floats,
  uint32_t *out_nfloat
);
float const *xent_dl_floats(XentDl const *list, uint32_t offset, uint32_t count);
/** Points into `list` until `xent_dl_free`. */
char const  *xent_dl_text(XentDl const *list, uint32_t offset, uint32_t len);
/** Mirrors `list` inside [0, width]. Text, images and shapes move but keep their pixels; text gains `XENT_DL_TEXT_RTL`, and `XENT_DL_TEXT_MIRRORABLE` text gains `XENT_DL_TEXT_FLIP`, which draws its glyphs flipped about the bounds' centre. */
void         xent_dl_mirror(XentDl *list, float width);

static_assert(sizeof(XentStrokeCap) == 4, "XentStrokeCap crosses the ABI as int32");
static_assert(sizeof(XentStrokeJoin) == 4, "XentStrokeJoin crosses the ABI as int32");
static_assert(sizeof(XentFillRule) == 4, "XentFillRule crosses the ABI as int32");
static_assert(sizeof(XentPathVerb) == 4, "XentPathVerb crosses the ABI as int32");
static_assert(sizeof(XentDlOp) == 4, "XentDlOp crosses the ABI as int32");
static_assert(sizeof(XentImageFit) == 4, "XentImageFit crosses the ABI as int32");
static_assert(sizeof(XentDlCmd) == 64, "XentDlCmd wire size unchanged");

#endif
