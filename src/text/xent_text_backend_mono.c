#include "../xent_internal.h"

typedef struct XentDecodedGlyph {
	uint32_t codepoint;
	uint32_t cluster;
	uint8_t  break_after;
} XentDecodedGlyph;

typedef struct XentMonoLines {
	uint32_t *starts;
	uint32_t *counts;
	uint32_t  count;
} XentMonoLines;

typedef struct XentMonoShape {
	XentTextBackend const      *backend;
	XentTextMeasureReq const   *request;
	XentMonoBackendState const *state;
	XentDecodedGlyph           *glyphs;
	uint32_t                    glyph_count;
	XentMonoLines               lines;
	float                       glyph_width;
	float                       line_height;
} XentMonoShape;

static uint32_t utf8_sequence_length(uint8_t first) {
	if ((first & 0x80u) == 0u) return 1u;
	if ((first & 0xe0u) == 0xc0u) return 2u;
	if ((first & 0xf0u) == 0xe0u) return 3u;
	if ((first & 0xf8u) == 0xf0u) return 4u;
	return 0u;
}

static uint32_t utf8_next(uint8_t const *bytes, size_t text_len, size_t *cursor) {
	uint32_t length = utf8_sequence_length(bytes [*cursor]);
	bool     valid  = length != 0u && *cursor + length <= text_len;
	uint32_t cp     = length == 1u ? bytes [*cursor] : bytes [*cursor] & (0x7fu >> length);
	for (uint32_t i = 1u; valid && i < length; ++i) {
		uint8_t byte = bytes [*cursor + i];
		valid        = (byte & 0xc0u) == 0x80u;
		cp           = (cp << 6u) | (byte & 0x3fu);
	}
	*cursor += valid ? length : 1u;
	return valid ? cp : 0xfffdu;
}

static bool is_break_opportunity(uint32_t codepoint) {
	static uint32_t const breakpoints [] = {
	  ( uint32_t ) ' ',
	  ( uint32_t ) '\t',
	  ( uint32_t ) '-',
	  ( uint32_t ) ',',
	  ( uint32_t ) '.',
	  ( uint32_t ) ';',
	  ( uint32_t ) ':',
	  ( uint32_t ) '/',
	  0x00b7u,
	  0x200bu,
	  0x3001u,
	  0x3002u,
	  0xff0cu,
	  0xff0eu,
	};
	for (uint32_t i = 0u; i < sizeof(breakpoints) / sizeof(breakpoints [0]); ++i)
		if (breakpoints [i] == codepoint) return true;
	return false;
}

static bool decode_glyphs(char const *text, XentDecodedGlyph **out_glyphs, uint32_t *out_count) {
	*out_glyphs           = NULL;
	*out_count            = 0u;
	size_t const text_len = strlen(text);
	if (text_len == 0u) return true;

	XentDecodedGlyph *glyphs = ( XentDecodedGlyph * ) xent_alloc_internal(XENT_ALLOC_TEXT, sizeof(*glyphs) * text_len);
	if (!glyphs) return false;
	uint32_t count = 0u;
	for (size_t cursor = 0u; cursor < text_len;) {
		uint32_t cluster = ( uint32_t ) cursor;
		uint32_t cp      = utf8_next(( uint8_t const * ) text, text_len, &cursor);
		glyphs [count++] = (XentDecodedGlyph) {cp, cluster, is_break_opportunity(cp) ? 1u : 0u};
	}
	*out_glyphs = glyphs;
	*out_count  = count;
	return true;
}

static bool measure_request_valid(XentTextMeasureReq const *request) {
	if (!request || !request->text) return false;
	XentLineBreakPolicy policy = request->line_break_policy;
	XentMeasureMode     mode   = request->width_mode;
	return (policy == XENT_LINEBREAK_NOWRAP || policy == XENT_LINEBREAK_WORDWRAP || policy == XENT_LINEBREAK_CHARWRAP)
	    && (mode == XENT_MEASURE_UNDEFINED || mode == XENT_MEASURE_AT_MOST || mode == XENT_MEASURE_EXACTLY || mode == XENT_MEASURE_MIN_CONTENT);
}

static void shape_destroy(XentMonoShape *shape) {
	free(shape->glyphs);
	free(shape->lines.starts);
	free(shape->lines.counts);
}

static bool break_lines(XentMonoShape *shape) {
	XentTextMeasureReq const *request = shape->request;
	XentMonoLines            *lines   = &shape->lines;
	uint32_t                  total   = shape->glyph_count;
	lines->count                      = 1u;
	if (total == 0u) return true;
	lines->starts = ( uint32_t * ) xent_alloc_internal(XENT_ALLOC_TEXT, sizeof(uint32_t) * ( size_t ) total);
	lines->counts = ( uint32_t * ) xent_alloc_internal(XENT_ALLOC_TEXT, sizeof(uint32_t) * ( size_t ) total);
	if (!lines->starts || !lines->counts) return false;

	bool     words       = request->line_break_policy == XENT_LINEBREAK_WORDWRAP;
	bool     chars       = request->line_break_policy == XENT_LINEBREAK_CHARWRAP;
	bool     min_content = request->width_mode == XENT_MEASURE_MIN_CONTENT;
	bool     bounded     = request->width_mode == XENT_MEASURE_AT_MOST || request->width_mode == XENT_MEASURE_EXACTLY;
	uint32_t limit       = UINT32_MAX;
	if (min_content && chars) limit = 1u;
	if (bounded && (words || chars) && isfinite(request->width_constraint) && request->width_constraint > 0.0f) {
		limit = ( uint32_t ) (request->width_constraint / shape->glyph_width);
		if (limit == 0u) limit = 1u;
	}

	lines->count = 0u;
	for (uint32_t start = 0u; start < total;) {
		uint32_t end         = start;
		uint32_t after_break = start;
		while (end < total && end - start < limit && !(min_content && after_break > start)) {
			bool breaks = words && shape->glyphs [end].break_after != 0u;
			end++;
			if (breaks) after_break = end;
		}
		if (end < total && after_break > start) end = after_break;
		lines->starts [lines->count]   = start;
		lines->counts [lines->count++] = end - start;
		start                          = end;
	}
	if (!min_content && request->max_lines != 0u && lines->count > request->max_lines)
		lines->count = request->max_lines;
	return true;
}

static bool trimming_active(XentTextMeasureReq const *request) {
	if (request->trim == XENT_TEXT_TRIM_NONE) return false;
	if (request->width_mode != XENT_MEASURE_AT_MOST && request->width_mode != XENT_MEASURE_EXACTLY) return false;
	return isfinite(request->width_constraint) && request->width_constraint >= 0.0f;
}

#define XENT_MONO_ASCENT_RATIO 0.8f
#define XENT_MONO_FONT_ID      (( XentFontId ) 1)

static float mono_baseline(XentMonoShape const *shape) { return shape->line_height * XENT_MONO_ASCENT_RATIO; }

static bool  mono_layout(XentMonoShape *shape, XentTextBackend const *backend, XentTextMeasureReq const *request) {
	if (!backend || !backend->userdata || !measure_request_valid(request)) return false;
	XentMonoBackendState const *state = ( XentMonoBackendState const * ) backend->userdata;
	*shape                            = (XentMonoShape) {
	  .backend     = backend,
	  .request     = request,
	  .state       = state,
	  .glyph_width = state->glyph_width,
	  .line_height = state->line_height,
	};
	return decode_glyphs(request->text, &shape->glyphs, &shape->glyph_count) && break_lines(shape);
}

static void mono_read_metrics(XentMonoShape const *shape, XentTextMetrics *out_metrics) {
	XentTextMeasureReq const *request = shape->request;
	float                     limit   = trimming_active(request) ? request->width_constraint : INFINITY;
	float                     width   = 0.0f;
	for (uint32_t i = 0u; shape->glyph_count != 0u && i < shape->lines.count; ++i)
		width = fmaxf(width, fminf(shape->glyph_width * ( float ) shape->lines.counts [i], limit));
	if (request->width_mode == XENT_MEASURE_EXACTLY
	    && isfinite(request->width_constraint)
	    && request->width_constraint >= 0.0f)
		width = request->width_constraint;
	out_metrics->width          = width;
	out_metrics->height         = shape->line_height * ( float ) shape->lines.count;
	out_metrics->line_count     = shape->lines.count;
	out_metrics->first_baseline = mono_baseline(shape);
}

static bool
measure_mono(XentTextBackend const *backend, XentTextMeasureReq const *request, XentTextMetrics *out_metrics) {
	XentMonoShape shape = {0};
	if (!out_metrics) return false;

	bool ok = mono_layout(&shape, backend, request);
	if (ok) mono_read_metrics(&shape, out_metrics);
	shape_destroy(&shape);
	return ok;
}

static bool emit_mono_line(XentMonoShape const *shape, XentShapeSink *sink, uint32_t line, XentGlyph *scratch) {
	uint32_t start = shape->lines.starts [line];
	uint32_t count = shape->lines.counts [line];
	for (uint32_t i = 0u; i < count; ++i)
		scratch [i] = (XentGlyph) {
		  shape->glyphs [start + i].codepoint, shape->glyphs [start + i].cluster, shape->glyph_width, 0.0f, 0.0f};

	XentGlyphRunDesc desc = {
	  XENT_MONO_FONT_ID, shape->request->font_size, 0.0f, ( float ) line * shape->line_height + mono_baseline(shape),
	  0u};
	return xent_shape_emit(sink, &desc, scratch, count);
}

static bool emit_mono_lines(XentMonoShape const *shape, XentShapeSink *sink) {
	if (shape->glyph_count == 0u) return true;

	XentGlyph *scratch
	  = ( XentGlyph * ) xent_alloc_internal(XENT_ALLOC_TEXT, sizeof(*scratch) * ( size_t ) shape->glyph_count);
	if (!scratch) return false;

	bool ok = true;
	for (uint32_t line = 0u; line < shape->lines.count && ok; ++line) ok = emit_mono_line(shape, sink, line, scratch);

	free(scratch);
	return ok;
}

static bool shape_mono(
  XentTextBackend const *backend, XentTextMeasureReq const *request, XentShapeSink *sink, XentTextMetrics *out_metrics
) {
	XentMonoShape shape = {0};
	if (!out_metrics || !sink) return false;

	bool ok = mono_layout(&shape, backend, request) && emit_mono_lines(&shape, sink);
	if (ok) mono_read_metrics(&shape, out_metrics);
	shape_destroy(&shape);
	return ok;
}

bool xent_textmono_init(XentCtx *ctx) {
	if (!ctx) return false;

	ctx->mono_state.glyph_width = ctx->config.mono_glyph_width;
	ctx->mono_state.line_height = ctx->config.mono_line_height;

	ctx->mono_backend.name      = "mono_fallback";
	ctx->mono_backend.measure   = measure_mono;
	ctx->mono_backend.shape     = shape_mono;
	ctx->mono_backend.userdata  = &ctx->mono_state;
	ctx->text_backend           = &ctx->mono_backend;
	return true;
}
